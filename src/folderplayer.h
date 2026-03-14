#ifndef FOLDERPLAYER_H
#define FOLDERPLAYER_H

#include <QObject>
#include <QUrl>
#include <QStringList>
#include <QVariantList>

class FolderPlayer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QUrl        folder          READ folder          NOTIFY folderChanged)
    Q_PROPERTY(QUrl        currentFile     READ currentFile     NOTIFY currentFileChanged)
    Q_PROPERTY(QString     currentFileName READ currentFileName NOTIFY currentFileChanged)
    Q_PROPERTY(int         currentIndex    READ currentIndex    WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(int         count           READ count           NOTIFY countChanged)
    Q_PROPERTY(bool        hasNext         READ hasNext         NOTIFY currentIndexChanged)
    Q_PROPERTY(bool        hasPrevious     READ hasPrevious     NOTIFY currentIndexChanged)
    Q_PROPERTY(QStringList files           READ files           NOTIFY filesChanged)
    Q_PROPERTY(int         playMode        READ playMode        WRITE setPlayMode NOTIFY playModeChanged)
    Q_PROPERTY(QVariantList recentFiles    READ recentFiles     NOTIFY recentFilesChanged)

public:
    enum PlayMode { RepeatAll = 0, RepeatOne = 1, Shuffle = 2, PlayOnce = 3 };
    Q_ENUM(PlayMode)

    explicit FolderPlayer(QObject *parent = nullptr);

    QUrl folder() const;
    QUrl currentFile() const;
    QString currentFileName() const;
    int  currentIndex() const;
    void setCurrentIndex(int index);
    int  count() const;
    bool hasNext() const;
    bool hasPrevious() const;
    QStringList files() const;
    int  playMode() const;
    void setPlayMode(int mode);
    QVariantList recentFiles() const;

    Q_INVOKABLE void loadFile(const QUrl &file);
    Q_INVOKABLE void loadFolder(const QUrl &folder);
    Q_INVOKABLE void loadUrls(const QList<QUrl> &urls);
    Q_INVOKABLE void loadFilePath(const QString &path);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void clear();
    Q_INVOKABLE int  advance();
    Q_INVOKABLE void clearRecentFiles();

signals:
    void folderChanged();
    void currentFileChanged();
    void currentIndexChanged();
    void countChanged();
    void filesChanged();
    void playModeChanged();
    void recentFilesChanged();

private:
    void scanFolder(const QString &path);
    void sortFiles();
    bool isAudioFile(const QString &path) const;
    void addToRecent(const QString &filePath);
    void loadRecentFromSettings();
    void saveRecentToSettings();
    QString extractArtist(const QString &filePath);

    QUrl         m_folder;
    QStringList  m_files;
    int          m_currentIndex = -1;
    int          m_playMode = 0;
    QStringList  m_audioExtensions;
    QVariantList m_recentFiles;
};

#endif // FOLDERPLAYER_H
