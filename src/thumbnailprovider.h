#ifndef THUMBNAILPROVIDER_H
#define THUMBNAILPROVIDER_H

#include <QQuickImageProvider>
#include <QImage>
#include <QReadWriteLock>
#include <QHash>

class ThumbnailProvider : public QQuickImageProvider
{
public:
    ThumbnailProvider();
    QImage requestImage(const QString &id, QSize *size,
                        const QSize &requestedSize) override;

private:
    QImage extractArt(const QString &filePath);
    QImage extractMP3(const QString &path);
    QImage extractFLAC(const QString &path);
    QImage extractM4A(const QString &path);
    QImage findDirectoryArt(const QString &filePath);

    QReadWriteLock m_lock;
    QHash<QString, QImage> m_cache;
};

#endif // THUMBNAILPROVIDER_H
