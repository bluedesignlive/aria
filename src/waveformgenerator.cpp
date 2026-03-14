#include "waveformgenerator.h"

#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QCryptographicHash>
#include <QtMath>
#include <algorithm>

/* ── lifecycle ─────────────────────────────────────────────── */

WaveformGenerator::WaveformGenerator(QObject *parent) : QObject(parent) {}
WaveformGenerator::~WaveformGenerator() { cleanup(); }

QUrl         WaveformGenerator::source()     const { return m_source;     }
QList<qreal> WaveformGenerator::samples()    const { return m_samples;    }
bool         WaveformGenerator::loading()    const { return m_loading;    }
bool         WaveformGenerator::ready()      const { return m_ready;      }
qreal        WaveformGenerator::durationMs() const { return m_durationMs; }

void WaveformGenerator::setSource(const QUrl &url)
{
    if (m_source == url) return;
    m_source = url;
    emit sourceChanged();
    startDecode();
}

void WaveformGenerator::cleanup()
{
    if (m_process) {
        m_process->disconnect();
        m_process->kill();
        m_process->waitForFinished(300);
        m_process->deleteLater();
        m_process = nullptr;
    }
    m_pcmBuffer.clear();
    m_pcmBuffer.squeeze();
    m_currentFilePath.clear();
}

void WaveformGenerator::setDuration(qreal ms)
{
    if (qFuzzyCompare(m_durationMs, ms)) return;
    m_durationMs = ms;
    emit durationMsChanged();
}

/* ── main entry ────────────────────────────────────────────── */

void WaveformGenerator::startDecode()
{
    cleanup();

    m_ready = false;
    setDuration(0);
    emit readyChanged();

    if (m_source.isEmpty()) {
        m_samples.clear();
        m_loading = false;
        emit samplesChanged();
        emit loadingChanged();
        return;
    }

    const QString filePath = m_source.toLocalFile();
    if (filePath.isEmpty()) { fail(); return; }

    /* 1. Cache → instant (includes accurate duration) */
    if (loadFromCache(filePath)) {
        m_loading = false;
        m_ready   = true;
        emit loadingChanged();
        emit readyChanged();
        emit samplesChanged();
        return;
    }

    /* 2. Byte scan → instant waveform + estimated duration */
    if (scanFileBytes(filePath)) {
        m_ready   = true;
        m_loading = false;
        emit readyChanged();
        emit loadingChanged();
        emit samplesChanged();
        startFfmpegRefinement(filePath);
    } else {
        m_loading = true;
        emit loadingChanged();
        startFfmpegRefinement(filePath);
    }
}

/* ── disk cache (stores duration + samples) ────────────────── */

QString WaveformGenerator::cacheDir()
{
    const QString dir =
        QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/waveforms");
    QDir().mkpath(dir);
    return dir;
}

QString WaveformGenerator::cacheKey(const QString &filePath) const
{
    QFileInfo fi(filePath);
    const QByteArray raw =
        (filePath + QChar('|')
         + QString::number(fi.size()) + QChar('|')
         + QString::number(fi.lastModified().toMSecsSinceEpoch())).toUtf8();
    return QString::fromLatin1(
        QCryptographicHash::hash(raw, QCryptographicHash::Md5).toHex());
}

bool WaveformGenerator::loadFromCache(const QString &filePath)
{
    QFile f(cacheDir() + QChar('/') + cacheKey(filePath));
    if (!f.open(QIODevice::ReadOnly)) return false;

    constexpr int expect = (1 + RESOLUTION) * int(sizeof(float));
    if (f.size() != expect) return false;

    const QByteArray data = f.readAll();
    if (data.size() != expect) return false;

    const auto *ptr = reinterpret_cast<const float *>(data.constData());
    setDuration(qreal(ptr[0]));

    m_samples.clear();
    m_samples.reserve(RESOLUTION);
    for (int i = 0; i < RESOLUTION; ++i)
        m_samples.append(qreal(ptr[1 + i]));
    return true;
}

void WaveformGenerator::saveToCache(const QString &filePath)
{
    QFile f(cacheDir() + QChar('/') + cacheKey(filePath));
    if (!f.open(QIODevice::WriteOnly)) return;

    QVector<float> buf(1 + RESOLUTION);
    buf[0] = float(m_durationMs);
    for (int i = 0; i < RESOLUTION; ++i)
        buf[1 + i] = float(m_samples[i]);

    f.write(reinterpret_cast<const char *>(buf.constData()),
            buf.size() * int(sizeof(float)));
}

/* ── instant byte scan + duration from file header ─────────── */

bool WaveformGenerator::scanFileBytes(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) return false;

    const qint64 fileSize = file.size();
    if (fileSize < 256) return false;

    const uchar *mapped = file.map(0, fileSize);
    QByteArray   fallback;
    const uchar *data;

    if (mapped) {
        data = mapped;
    } else {
        fallback = file.readAll();
        if (fallback.isEmpty()) return false;
        data = reinterpret_cast<const uchar *>(fallback.constData());
    }

    qint64 audioStart = 0;
    qint64 audioEnd   = fileSize;
    qreal  estDur     = 0;     // estimated duration in ms

    /* ── ID3v2 (MP3 — skips cover art) ── */
    if (fileSize >= 10
        && data[0] == 'I' && data[1] == 'D' && data[2] == '3') {
        qint64 tagSz = (qint64(data[6] & 0x7F) << 21)
                      | (qint64(data[7] & 0x7F) << 14)
                      | (qint64(data[8] & 0x7F) << 7)
                      |  qint64(data[9] & 0x7F);
        audioStart = qMin(tagSz + 10, fileSize);
    }

    /* ── ID3v1 tail ── */
    if (audioEnd == fileSize && fileSize >= 128
        && data[fileSize - 128] == 'T'
        && data[fileSize - 127] == 'A'
        && data[fileSize - 126] == 'G')
        audioEnd = fileSize - 128;

    /* ── MP3: parse first frame header for bitrate → duration ── */
    if (audioStart < audioEnd - 4) {
        static const int kV1L3[] =
            {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0};
        static const int kV2L3[] =
            {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0};

        const qint64 scanEnd = qMin(audioEnd - 4, audioStart + 16384);
        for (qint64 pos = audioStart; pos < scanEnd; ++pos) {
            if (data[pos] != 0xFF) continue;
            if ((data[pos + 1] & 0xE0) != 0xE0) continue;

            int ver   = (data[pos + 1] >> 3) & 3;   // 3=V1, 2=V2, 0=V2.5
            int layer = (data[pos + 1] >> 1) & 3;   // 1=III
            int brIdx = (data[pos + 2] >> 4) & 0xF;

            if (ver == 1 || layer != 1 || brIdx == 0 || brIdx == 15)
                continue;

            int bitrate = (ver == 3) ? kV1L3[brIdx] : kV2L3[brIdx];
            if (bitrate > 0) {
                // bitrate in kbps → duration_ms = bytes * 8 / kbps
                estDur = qreal(audioEnd - audioStart) * 8.0 / bitrate;
                break;
            }
        }
    }

    /* ── RIFF/WAV ── */
    if (fileSize >= 44
        && data[0] == 'R' && data[1] == 'I'
        && data[2] == 'F' && data[3] == 'F') {
        qint64 pos = 12;
        int sampleRate = 0, blockAlign = 0;

        while (pos + 8 <= fileSize) {
            quint32 ckSz = quint32(data[pos+4])
                         | (quint32(data[pos+5]) << 8)
                         | (quint32(data[pos+6]) << 16)
                         | (quint32(data[pos+7]) << 24);

            if (data[pos]=='f' && data[pos+1]=='m'
                && data[pos+2]=='t' && data[pos+3]==' '
                && ckSz >= 16 && pos + 22 <= fileSize) {
                sampleRate = int(data[pos+12]) | (int(data[pos+13])<<8)
                           | (int(data[pos+14])<<16) | (int(data[pos+15])<<24);
                blockAlign = int(data[pos+20]) | (int(data[pos+21])<<8);
            }

            if (data[pos]=='d' && data[pos+1]=='a'
                && data[pos+2]=='t' && data[pos+3]=='a') {
                audioStart = pos + 8;
                audioEnd   = qMin(audioStart + qint64(ckSz), fileSize);
                if (sampleRate > 0 && blockAlign > 0)
                    estDur = qreal(audioEnd - audioStart) * 1000.0
                             / (qreal(sampleRate) * blockAlign);
                break;
            }

            pos += 8 + ckSz;
            if (ckSz & 1) ++pos;
        }
    }

    /* ── FLAC: STREAMINFO → sample rate + total samples ── */
    if (fileSize >= 42
        && data[0] == 'f' && data[1] == 'L'
        && data[2] == 'a' && data[3] == 'C') {

        if ((data[4] & 0x7F) == 0 && 26 <= fileSize) {
            const qint64 si = 8;   // STREAMINFO data after 4-byte block header
            quint32 sr = (quint32(data[si+10]) << 12)
                       | (quint32(data[si+11]) << 4)
                       | (quint32(data[si+12]) >> 4);
            quint64 ts = (quint64(data[si+13] & 0x0F) << 32)
                       | (quint64(data[si+14]) << 24)
                       | (quint64(data[si+15]) << 16)
                       | (quint64(data[si+16]) << 8)
                       |  quint64(data[si+17]);
            if (sr > 0 && ts > 0)
                estDur = qreal(ts) * 1000.0 / sr;
        }

        qint64 pos = 4;
        while (pos + 4 <= fileSize) {
            bool last    = (data[pos] & 0x80) != 0;
            qint64 bkLen = (qint64(data[pos+1]) << 16)
                         | (qint64(data[pos+2]) << 8)
                         |  qint64(data[pos+3]);
            pos += 4 + bkLen;
            if (last) break;
        }
        audioStart = qMin(pos, fileSize);
    }

    /* ── OGG: skip header pages ── */
    if (fileSize >= 4
        && data[0] == 'O' && data[1] == 'g'
        && data[2] == 'g' && data[3] == 'S') {
        int pages = 0;
        qint64 pos = 0;
        while (pages < 3 && pos + 27 <= fileSize) {
            if (data[pos] != 'O' || data[pos+1] != 'g'
                || data[pos+2] != 'g' || data[pos+3] != 'S') break;
            int nSegs = data[pos + 26];
            if (pos + 27 + nSegs > fileSize) break;
            qint64 bodyLen = 0;
            for (int s = 0; s < nSegs; ++s) bodyLen += data[pos + 27 + s];
            pos += 27 + nSegs + bodyLen;
            ++pages;
        }
        audioStart = qMin(pos, fileSize);
    }

    /* ── fallback duration: assume 192 kbps ── */
    if (estDur <= 0)
        estDur = qreal(audioEnd - audioStart) * 8.0 / 192.0;

    const qint64 audioLen = audioEnd - audioStart;
    if (audioLen < RESOLUTION * 2) return false;

    /* ── strided byte-diff envelope ── */
    constexpr qint64 MAX_PAIRS = 256;
    m_samples.clear();
    m_samples.reserve(RESOLUTION);

    for (int i = 0; i < RESOLUTION; ++i) {
        const qint64 cS = audioStart + (qint64(i)     * audioLen) / RESOLUTION;
        const qint64 cE = audioStart + (qint64(i + 1) * audioLen) / RESOLUTION;
        const qint64 chunkLen = cE - cS;

        if (chunkLen <= 1) { m_samples.append(0.0); continue; }

        const qint64 stride = qMax(qint64(1), (chunkLen - 1) / MAX_PAIRS);
        quint64 sum   = 0;
        qint64  count = 0;

        for (qint64 j = cS; j < cE - 1; j += stride) {
            int d = int(data[j + 1]) - int(data[j]);
            sum += quint64(d < 0 ? -d : d);
            ++count;
        }
        m_samples.append(count > 0 ? double(sum) / double(count) : 0.0);
    }

    normalize();
    setDuration(estDur);
    return true;
}

/* ── background ffmpeg → accurate waveform + duration → cache ─ */

void WaveformGenerator::startFfmpegRefinement(const QString &filePath)
{
    m_currentFilePath = filePath;
    m_pcmBuffer.clear();

    QString ffmpeg =
        QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty()) ffmpeg = QStringLiteral("ffmpeg");

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);

    connect(m_process, &QProcess::readyReadStandardOutput,
            this, &WaveformGenerator::onProcessReadyRead);
    connect(m_process,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &WaveformGenerator::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError) {
                if (m_process) { m_process->deleteLater(); m_process = nullptr; }
                m_pcmBuffer.clear(); m_pcmBuffer.squeeze();
                if (!m_ready) fail();
            });

    const QStringList args {
        QStringLiteral("-nostdin"),
        QStringLiteral("-loglevel"), QStringLiteral("quiet"),
        QStringLiteral("-i"),  filePath,
        QStringLiteral("-vn"),
        QStringLiteral("-ac"), QStringLiteral("1"),
        QStringLiteral("-ar"), QStringLiteral("1000"),
        QStringLiteral("-f"),  QStringLiteral("f32le"),
        QStringLiteral("pipe:1")
    };

    m_process->start(ffmpeg, args);
}

void WaveformGenerator::onProcessReadyRead()
{
    if (m_process)
        m_pcmBuffer.append(m_process->readAllStandardOutput());
}

void WaveformGenerator::onProcessFinished(int exitCode,
                                           QProcess::ExitStatus status)
{
    Q_UNUSED(status)

    if (m_process) {
        m_pcmBuffer.append(m_process->readAllStandardOutput());
        m_process->deleteLater();
        m_process = nullptr;
    }

    if (m_currentFilePath.isEmpty()) {
        m_pcmBuffer.clear(); m_pcmBuffer.squeeze();
        return;
    }

    if (exitCode != 0 || m_pcmBuffer.isEmpty()) {
        m_pcmBuffer.clear(); m_pcmBuffer.squeeze();
        if (!m_ready) fail();
        return;
    }

    // At 1000 Hz mono: sample count == duration in ms
    qreal accurateDur = qreal(m_pcmBuffer.size()) / qreal(sizeof(float));

    buildEnvelopeFromPcm();
    setDuration(accurateDur);
    saveToCache(m_currentFilePath);
    m_currentFilePath.clear();

    if (!m_ready) {
        m_ready   = true;
        m_loading = false;
        emit readyChanged();
        emit loadingChanged();
    }
    emit samplesChanged();
}

/* ── envelope from PCM ─────────────────────────────────────── */

void WaveformGenerator::buildEnvelopeFromPcm()
{
    m_samples.clear();

    const int sampleCount = m_pcmBuffer.size() / int(sizeof(float));
    if (sampleCount == 0) {
        m_samples.fill(0.0, RESOLUTION);
        m_pcmBuffer.clear(); m_pcmBuffer.squeeze();
        return;
    }

    const auto *pcm =
        reinterpret_cast<const float *>(m_pcmBuffer.constData());
    m_samples.reserve(RESOLUTION);

    for (int i = 0; i < RESOLUTION; ++i) {
        int s0 = (i       * sampleCount) / RESOLUTION;
        int s1 = ((i + 1) * sampleCount) / RESOLUTION;
        s1 = qMax(s1, s0 + 1);

        float peak = 0.0f;
        for (int j = s0; j < qMin(s1, sampleCount); ++j)
            peak = qMax(peak, qAbs(pcm[j]));
        m_samples.append(qreal(peak));
    }

    m_pcmBuffer.clear(); m_pcmBuffer.squeeze();
    normalize();
}

void WaveformGenerator::normalize()
{
    if (m_samples.isEmpty()) return;
    const qreal mx = *std::max_element(m_samples.begin(), m_samples.end());
    if (mx > 0.001)
        for (auto &s : m_samples) s /= mx;
}

void WaveformGenerator::fail()
{
    m_loading = false;
    m_ready   = false;
    emit loadingChanged();
    emit readyChanged();
}
