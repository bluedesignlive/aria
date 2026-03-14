#ifndef WAVEFORMGENERATOR_H
#define WAVEFORMGENERATOR_H

#include <QObject>
#include <QUrl>
#include <QByteArray>
#include <QProcess>

class WaveformGenerator : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QUrl source           READ source      WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QList<qreal> samples  READ samples     NOTIFY samplesChanged)
    Q_PROPERTY(bool loading          READ loading      NOTIFY loadingChanged)
    Q_PROPERTY(bool ready            READ ready        NOTIFY readyChanged)
    Q_PROPERTY(qreal durationMs      READ durationMs   NOTIFY durationMsChanged)

public:
    static constexpr int RESOLUTION = 512;

    explicit WaveformGenerator(QObject *parent = nullptr);
    ~WaveformGenerator() override;

    QUrl source() const;
    void setSource(const QUrl &url);
    QList<qreal> samples() const;
    bool loading() const;
    bool ready() const;
    qreal durationMs() const;

signals:
    void sourceChanged();
    void samplesChanged();
    void loadingChanged();
    void readyChanged();
    void durationMsChanged();

private:
    void startDecode();
    void cleanup();

    static QString cacheDir();
    QString cacheKey(const QString &filePath) const;
    bool loadFromCache(const QString &filePath);
    void saveToCache(const QString &filePath);

    bool scanFileBytes(const QString &filePath);

    void startFfmpegRefinement(const QString &filePath);
    void onProcessReadyRead();
    void onProcessFinished(int exitCode, QProcess::ExitStatus status);

    void buildEnvelopeFromPcm();
    void normalize();
    void setDuration(qreal ms);
    void fail();

    QUrl         m_source;
    QList<qreal> m_samples;
    bool         m_loading    = false;
    bool         m_ready      = false;
    qreal        m_durationMs = 0;

    QProcess    *m_process = nullptr;
    QByteArray   m_pcmBuffer;
    QString      m_currentFilePath;
};

#endif // WAVEFORMGENERATOR_H
