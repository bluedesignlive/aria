#include "folderplayer.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QCollator>
#include <QRandomGenerator>
#include <QSettings>
#include <QDateTime>
#include <QSet>
#include <algorithm>
#include <functional>

namespace {

quint32 readBE32(const QByteArray &d, int off) {
    if (off + 4 > d.size()) return 0;
    return (quint8(d[off]) << 24) | (quint8(d[off+1]) << 16) |
           (quint8(d[off+2]) << 8) | quint8(d[off+3]);
}

quint32 readSyncsafe(const QByteArray &d, int off) {
    if (off + 4 > d.size()) return 0;
    return (quint8(d[off]) << 21) | (quint8(d[off+1]) << 14) |
           (quint8(d[off+2]) << 7) | quint8(d[off+3]);
}

quint32 readLE32(const QByteArray &d, int off) {
    if (off + 4 > d.size()) return 0;
    return quint8(d[off]) | (quint8(d[off+1]) << 8) |
           (quint8(d[off+2]) << 16) | (quint8(d[off+3]) << 24);
}

QString decodeID3Text(quint8 enc, const QByteArray &data) {
    if (data.isEmpty()) return {};
    QString result;
    switch (enc) {
    case 0:
        result = QString::fromLatin1(data.constData(), data.size());
        break;
    case 3:
        result = QString::fromUtf8(data.constData(), data.size());
        break;
    case 1: {
        if (data.size() < 2) return {};
        const uchar *raw = reinterpret_cast<const uchar*>(data.constData());
        int start = 0;
        bool bigEndian = false;
        if (raw[0] == 0xFE && raw[1] == 0xFF) { start = 2; bigEndian = true; }
        else if (raw[0] == 0xFF && raw[1] == 0xFE) { start = 2; bigEndian = false; }
        QByteArray body = data.mid(start);
        if (bigEndian) {
            for (int i = 0; i + 1 < body.size(); i += 2)
                std::swap(body[i], body[i + 1]);
        }
        result = QString::fromUtf16(
            reinterpret_cast<const char16_t*>(body.constData()), body.size() / 2);
        break;
    }
    case 2: {
        QByteArray body = data;
        for (int i = 0; i + 1 < body.size(); i += 2)
            std::swap(body[i], body[i + 1]);
        result = QString::fromUtf16(
            reinterpret_cast<const char16_t*>(body.constData()), body.size() / 2);
        break;
    }
    default:
        result = QString::fromUtf8(data.constData(), data.size());
        break;
    }
    result.remove(QChar('\0'));
    return result.trimmed();
}

} // namespace

FolderPlayer::FolderPlayer(QObject *parent)
    : QObject(parent)
{
    m_audioExtensions << "mp3" << "wav" << "flac" << "ogg" << "m4a"
                      << "aac" << "wma" << "opus" << "aiff" << "ape";
    loadRecentFromSettings();
}

QUrl FolderPlayer::folder() const { return m_folder; }

QUrl FolderPlayer::currentFile() const {
    if (m_currentIndex >= 0 && m_currentIndex < m_files.size())
        return QUrl::fromLocalFile(m_files.at(m_currentIndex));
    return QUrl();
}

QString FolderPlayer::currentFileName() const {
    if (m_currentIndex >= 0 && m_currentIndex < m_files.size())
        return QFileInfo(m_files.at(m_currentIndex)).fileName();
    return QString();
}

int  FolderPlayer::currentIndex() const { return m_currentIndex; }
int  FolderPlayer::count()        const { return m_files.size(); }

bool FolderPlayer::hasNext() const {
    if (m_playMode == RepeatAll || m_playMode == Shuffle)
        return m_files.size() > 1;
    return m_currentIndex < m_files.size() - 1;
}

bool FolderPlayer::hasPrevious() const {
    if (m_playMode == RepeatAll || m_playMode == Shuffle)
        return m_files.size() > 1;
    return m_currentIndex > 0;
}

QStringList FolderPlayer::files() const { return m_files; }
int FolderPlayer::playMode() const { return m_playMode; }

void FolderPlayer::setPlayMode(int mode) {
    if (mode >= 0 && mode <= 3 && m_playMode != mode) {
        m_playMode = mode;
        emit playModeChanged();
        emit currentIndexChanged();
    }
}

QVariantList FolderPlayer::recentFiles() const { return m_recentFiles; }

void FolderPlayer::setCurrentIndex(int index) {
    if (index >= -1 && index < m_files.size() && m_currentIndex != index) {
        m_currentIndex = index;
        emit currentIndexChanged();
        emit currentFileChanged();
        if (m_currentIndex >= 0 && m_currentIndex < m_files.size())
            addToRecent(m_files.at(m_currentIndex));
    }
}

int FolderPlayer::advance() {
    if (m_files.isEmpty()) return -1;
    switch (m_playMode) {
    case RepeatAll:
        return (m_currentIndex + 1 < m_files.size()) ? m_currentIndex + 1 : 0;
    case RepeatOne:
        return -2;
    case Shuffle:
        if (m_files.size() <= 1) return -2;
        { int n; do { n = QRandomGenerator::global()->bounded(m_files.size()); } while (n == m_currentIndex); return n; }
    case PlayOnce:
    default:
        return -1;
    }
}

void FolderPlayer::next() {
    if (m_files.size() <= 1) return;
    if (m_playMode == Shuffle) {
        int n; do { n = QRandomGenerator::global()->bounded(m_files.size()); } while (n == m_currentIndex);
        setCurrentIndex(n);
    } else if (m_currentIndex + 1 < m_files.size()) {
        setCurrentIndex(m_currentIndex + 1);
    } else if (m_playMode == RepeatAll) {
        setCurrentIndex(0);
    }
}

void FolderPlayer::previous() {
    if (m_files.size() <= 1) return;
    if (m_playMode == Shuffle) {
        int n; do { n = QRandomGenerator::global()->bounded(m_files.size()); } while (n == m_currentIndex);
        setCurrentIndex(n);
    } else if (m_currentIndex > 0) {
        setCurrentIndex(m_currentIndex - 1);
    } else if (m_playMode == RepeatAll) {
        setCurrentIndex(m_files.size() - 1);
    }
}

void FolderPlayer::loadFile(const QUrl &file) {
    QString path = file.toLocalFile();
    QFileInfo info(path);
    if (info.isDir()) { loadFolder(file); return; }
    if (!isAudioFile(path)) return;
    if (m_playMode == PlayOnce) {
        m_files.clear();
        m_files.append(info.absoluteFilePath());
        m_folder = QUrl::fromLocalFile(info.absolutePath());
        m_currentIndex = -1;
        emit filesChanged(); emit countChanged(); emit folderChanged();
        setCurrentIndex(0);
    } else {
        QString dirPath = info.absolutePath();
        m_folder = QUrl::fromLocalFile(dirPath);
        scanFolder(dirPath);
        int idx = m_files.indexOf(info.absoluteFilePath());
        if (idx >= 0) setCurrentIndex(idx);
        emit folderChanged();
    }
}

void FolderPlayer::loadFilePath(const QString &path) {
    loadFile(QUrl::fromLocalFile(path));
}

void FolderPlayer::loadFolder(const QUrl &folder) {
    m_folder = folder;
    scanFolder(folder.toLocalFile());
    if (!m_files.isEmpty()) setCurrentIndex(0);
    emit folderChanged();
}

void FolderPlayer::loadUrls(const QList<QUrl> &urls) {
    if (urls.isEmpty()) return;
    if (urls.size() == 1) { loadFile(urls.first()); return; }
    m_files.clear();
    for (const QUrl &url : urls) {
        QString path = url.toLocalFile();
        QFileInfo info(path);
        if (info.isDir()) {
            for (const QFileInfo &fi : QDir(path).entryInfoList(QDir::Files))
                if (isAudioFile(fi.absoluteFilePath()))
                    m_files.append(fi.absoluteFilePath());
        } else if (isAudioFile(path)) {
            m_files.append(info.absoluteFilePath());
        }
    }
    sortFiles();
    emit filesChanged(); emit countChanged();
    if (!m_files.isEmpty()) setCurrentIndex(0);
}

void FolderPlayer::clear() {
    m_files.clear(); m_currentIndex = -1; m_folder = QUrl();
    emit filesChanged(); emit countChanged();
    emit currentIndexChanged(); emit currentFileChanged(); emit folderChanged();
}

// ── Recent files ────────────────────────────────────────

void FolderPlayer::addToRecent(const QString &filePath) {
    for (int i = m_recentFiles.size() - 1; i >= 0; --i) {
        if (m_recentFiles[i].toMap().value("path").toString() == filePath) {
            m_recentFiles.removeAt(i);
            break;
        }
    }
    QVariantMap entry;
    entry["path"] = filePath;
    entry["name"] = QFileInfo(filePath).completeBaseName();
    entry["artist"] = extractArtist(filePath);
    entry["timestamp"] = QString::number(QDateTime::currentMSecsSinceEpoch());
    m_recentFiles.prepend(entry);
    while (m_recentFiles.size() > 12) m_recentFiles.removeLast();
    saveRecentToSettings();
    emit recentFilesChanged();
}

void FolderPlayer::loadRecentFromSettings() {
    QSettings settings;
    int count = settings.beginReadArray("recentFiles");
    m_recentFiles.clear();
    for (int i = 0; i < count && i < 12; ++i) {
        settings.setArrayIndex(i);
        QString path = settings.value("path").toString();
        if (QFileInfo::exists(path)) {
            QVariantMap entry;
            entry["path"] = path;
            entry["name"] = QFileInfo(path).completeBaseName();
            entry["artist"] = settings.value("artist").toString();
            entry["timestamp"] = settings.value("timestamp").toString();
            m_recentFiles.append(entry);
        }
    }
    settings.endArray();
}

void FolderPlayer::saveRecentToSettings() {
    QSettings settings;
    settings.beginWriteArray("recentFiles", m_recentFiles.size());
    for (int i = 0; i < m_recentFiles.size(); ++i) {
        settings.setArrayIndex(i);
        QVariantMap entry = m_recentFiles[i].toMap();
        settings.setValue("path", entry.value("path"));
        settings.setValue("artist", entry.value("artist"));
        settings.setValue("timestamp", entry.value("timestamp"));
    }
    settings.endArray();
}

void FolderPlayer::clearRecentFiles() {
    m_recentFiles.clear();
    QSettings settings;
    settings.remove("recentFiles");
    emit recentFilesChanged();
}

// ── Artist extraction ───────────────────────────────────

QString FolderPlayer::extractArtist(const QString &filePath)
{
    QString ext = QFileInfo(filePath).suffix().toLower();

    // ── MP3: ID3v2 TPE1 ────────────────────────────────
    if (ext == "mp3") {
        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly)) return {};

        QByteArray hdr = f.read(10);
        if (hdr.size() < 10 || hdr[0] != 'I' || hdr[1] != 'D' || hdr[2] != '3')
            return {};

        quint8 vmajor = quint8(hdr[3]);
        quint8 flags  = quint8(hdr[5]);
        quint32 tagSz = readSyncsafe(hdr, 6);
        if (tagSz == 0 || tagSz > 20 * 1024 * 1024) return {};

        QByteArray tag = f.read(tagSz);
        if (quint32(tag.size()) < tagSz) return {};

        int pos = 0;

        // skip extended header if present
        if (flags & 0x40) {
            if (pos + 4 > tag.size()) return {};
            quint32 extSz = (vmajor >= 4) ? readSyncsafe(tag, pos) : readBE32(tag, pos);
            if (vmajor >= 4)
                pos += int(extSz);      // v2.4: size includes itself
            else
                pos += 4 + int(extSz);  // v2.3: size excludes itself
            if (pos >= tag.size()) return {};
        }

        QString artist, albumArtist;
        while (pos + 10 <= tag.size()) {
            quint8 ch = quint8(tag[pos]);
            if (ch == 0x00 || ch < 0x20) break;  // padding or invalid

            QByteArray fid = tag.mid(pos, 4);
            quint32 fsz = (vmajor >= 4) ? readSyncsafe(tag, pos + 4)
                                        : readBE32(tag, pos + 4);
            // skip 2 flag bytes
            pos += 10;
            if (fsz == 0 || pos + int(fsz) > tag.size()) break;

            if ((fid == "TPE1" || fid == "TPE2") && fsz > 1) {
                quint8 enc = quint8(tag[pos]);
                QByteArray textData = tag.mid(pos + 1, int(fsz) - 1);
                QString val = decodeID3Text(enc, textData);
                if (!val.isEmpty()) {
                    if (fid == "TPE1") artist = val;
                    else if (albumArtist.isEmpty()) albumArtist = val;
                }
            }
            pos += int(fsz);
        }
        return artist.isEmpty() ? albumArtist : artist;
    }

    // ── FLAC: Vorbis comment ARTIST ─────────────────────
    if (ext == "flac") {
        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly)) return {};
        if (f.read(4) != "fLaC") return {};

        while (!f.atEnd()) {
            QByteArray bh = f.read(4);
            if (bh.size() < 4) break;
            bool last  = quint8(bh[0]) & 0x80;
            int btype  = quint8(bh[0]) & 0x7F;
            quint32 blen = (quint8(bh[1]) << 16) | (quint8(bh[2]) << 8) | quint8(bh[3]);

            if (btype == 4) {
                QByteArray blk = f.read(blen);
                if (quint32(blk.size()) < blen) break;
                int p = 0;
                if (p + 4 > blk.size()) break;
                quint32 vendorLen = readLE32(blk, p); p += 4;
                if (p + int(vendorLen) > blk.size()) break;
                p += int(vendorLen);
                if (p + 4 > blk.size()) break;
                quint32 count = readLE32(blk, p); p += 4;
                for (quint32 i = 0; i < count && p + 4 <= blk.size(); ++i) {
                    quint32 cLen = readLE32(blk, p); p += 4;
                    if (p + int(cLen) > blk.size()) break;
                    QString comment = QString::fromUtf8(blk.mid(p, int(cLen)));
                    if (comment.startsWith("ARTIST=", Qt::CaseInsensitive))
                        return comment.mid(7).trimmed();
                    if (comment.startsWith("artist=", Qt::CaseInsensitive))
                        return comment.mid(7).trimmed();
                    p += int(cLen);
                }
            } else {
                f.skip(blen);
            }
            if (last) break;
        }
        return {};
    }

    // ── M4A/MP4: ©ART atom ──────────────────────────────
    if (ext == "m4a" || ext == "mp4" || ext == "aac" || ext == "alac") {
        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly)) return {};
        qint64 fsize = f.size();
        static const QByteArray artTag("\xa9" "ART", 4);

        std::function<QString(qint64, qint64)> hunt =
            [&](qint64 start, qint64 end) -> QString
        {
            f.seek(start);
            while (f.pos() + 8 <= end) {
                QByteArray ah = f.read(8);
                if (ah.size() < 8) return {};
                quint32 sz = readBE32(ah, 0);
                QByteArray tp = ah.mid(4, 4);
                if (sz == 1) { f.skip(8); continue; }
                if (sz == 0) sz = quint32(end - (f.pos() - 8));
                if (sz < 8) return {};
                qint64 aEnd = f.pos() - 8 + sz;
                if (aEnd > end) return {};

                if (tp == artTag) {
                    while (f.pos() + 8 <= aEnd) {
                        QByteArray dh = f.read(8);
                        if (dh.size() < 8) return {};
                        quint32 ds = readBE32(dh, 0);
                        if (ds < 16) return {};
                        qint64 dEnd = f.pos() - 8 + ds;
                        if (dEnd > aEnd) return {};
                        if (dh.mid(4, 4) == "data") {
                            f.skip(8);
                            int textLen = int(ds) - 16;
                            if (textLen > 0 && textLen < 10000) {
                                QByteArray text = f.read(textLen);
                                return QString::fromUtf8(text).trimmed();
                            }
                        }
                        f.seek(dEnd);
                    }
                    return {};
                }
                static const QSet<QByteArray> containers =
                    {"moov", "udta", "ilst", "trak", "mdia", "minf", "stbl"};
                if (containers.contains(tp)) {
                    QString r = hunt(f.pos(), aEnd);
                    if (!r.isEmpty()) return r;
                } else if (tp == "meta") {
                    f.skip(4);
                    QString r = hunt(f.pos(), aEnd);
                    if (!r.isEmpty()) return r;
                }
                f.seek(aEnd);
            }
            return {};
        };
        return hunt(0, fsize);
    }
    return {};
}

// ── Internal ────────────────────────────────────────────

void FolderPlayer::scanFolder(const QString &path) {
    m_files.clear();
    QDir dir(path);
    if (!dir.exists()) return;
    for (const QFileInfo &fi : dir.entryInfoList(QDir::Files))
        if (isAudioFile(fi.absoluteFilePath()))
            m_files.append(fi.absoluteFilePath());
    sortFiles();
    m_currentIndex = -1;
    emit filesChanged(); emit countChanged();
    emit currentIndexChanged(); emit currentFileChanged();
}

void FolderPlayer::sortFiles() {
    QCollator c;
    c.setNumericMode(true);
    c.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(m_files.begin(), m_files.end(), [&c](const QString &a, const QString &b) {
        return c.compare(QFileInfo(a).fileName(), QFileInfo(b).fileName()) < 0;
    });
}

bool FolderPlayer::isAudioFile(const QString &path) const {
    return m_audioExtensions.contains(QFileInfo(path).suffix().toLower());
}
