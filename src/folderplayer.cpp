#include "folderplayer.h"
#include <QDir>
#include <QFileInfo>
#include <QCollator>
#include <QRandomGenerator>
#include <QSettings>
#include <QDateTime>
#include <algorithm>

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
        return (m_currentIndex + 1 < m_files.size())
                   ? m_currentIndex + 1 : 0;
    case RepeatOne:
        return -2;
    case Shuffle:
        if (m_files.size() <= 1) return -2;
        {
            int next;
            do { next = QRandomGenerator::global()->bounded(m_files.size()); }
            while (next == m_currentIndex);
            return next;
        }
    case PlayOnce:
    default:
        return -1;
    }
}

void FolderPlayer::next() {
    if (m_files.size() <= 1) return;

    if (m_playMode == Shuffle) {
        int n;
        do { n = QRandomGenerator::global()->bounded(m_files.size()); }
        while (n == m_currentIndex);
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
        int n;
        do { n = QRandomGenerator::global()->bounded(m_files.size()); }
        while (n == m_currentIndex);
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
        emit filesChanged();
        emit countChanged();
        emit folderChanged();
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
    emit filesChanged();
    emit countChanged();
    if (!m_files.isEmpty()) setCurrentIndex(0);
}

void FolderPlayer::clear() {
    m_files.clear();
    m_currentIndex = -1;
    m_folder = QUrl();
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
    entry["timestamp"] = QString::number(QDateTime::currentMSecsSinceEpoch());
    m_recentFiles.prepend(entry);

    while (m_recentFiles.size() > 12)
        m_recentFiles.removeLast();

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
