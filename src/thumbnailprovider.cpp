#include "thumbnailprovider.h"
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QUrl>

namespace {

quint32 readBE32(const QByteArray &d, int off) {
    if (off + 4 > d.size()) return 0;
    return (quint8(d[off])   << 24) | (quint8(d[off+1]) << 16) |
           (quint8(d[off+2]) <<  8) |  quint8(d[off+3]);
}

quint32 readSyncsafe(const QByteArray &d, int off) {
    if (off + 4 > d.size()) return 0;
    return (quint8(d[off])   << 21) | (quint8(d[off+1]) << 14) |
           (quint8(d[off+2]) <<  7) |  quint8(d[off+3]);
}

} // anonymous namespace

ThumbnailProvider::ThumbnailProvider()
    : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage ThumbnailProvider::requestImage(const QString &id, QSize *size,
                                       const QSize &requestedSize)
{
    QString filePath = QUrl::fromPercentEncoding(id.toUtf8());
    if (!filePath.startsWith('/') && !filePath.contains(":/"))
        filePath.prepend('/');

    // cache check
    {
        QReadLocker lk(&m_lock);
        auto it = m_cache.find(filePath);
        if (it != m_cache.end()) {
            if (size) *size = it.value().size();
            return it.value();
        }
    }

    // extract
    QImage art = extractArt(filePath);

    int w = requestedSize.width()  > 0 ? requestedSize.width()  : 80;
    int h = requestedSize.height() > 0 ? requestedSize.height() : 80;

    QImage result;
    if (!art.isNull()) {
        result = art.scaled(w, h, Qt::KeepAspectRatioByExpanding,
                            Qt::SmoothTransformation);
        if (result.width() > w || result.height() > h) {
            int x = (result.width()  - w) / 2;
            int y = (result.height() - h) / 2;
            result = result.copy(x, y, w, h);
        }
    } else {
        result = QImage(1, 1, QImage::Format_ARGB32);
        result.fill(Qt::transparent);
    }

    // store in cache
    {
        QWriteLocker lk(&m_lock);
        m_cache.insert(filePath, result);
    }

    if (size) *size = result.size();
    return result;
}

QImage ThumbnailProvider::extractArt(const QString &filePath)
{
    QString ext = QFileInfo(filePath).suffix().toLower();
    QImage img;

    if (ext == "mp3")
        img = extractMP3(filePath);
    else if (ext == "flac")
        img = extractFLAC(filePath);
    else if (ext == "m4a" || ext == "mp4" || ext == "aac" || ext == "alac")
        img = extractM4A(filePath);

    if (img.isNull())
        img = findDirectoryArt(filePath);

    return img;
}

// MP3 ID3v2 APIC extraction
QImage ThumbnailProvider::extractMP3(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};

    QByteArray hdr = f.read(10);
    if (hdr.size() < 10 || hdr[0] != 'I' || hdr[1] != 'D' || hdr[2] != '3')
        return {};

    quint8 vmajor = quint8(hdr[3]);
    quint8 flags  = quint8(hdr[5]);
    quint32 tagSz = readSyncsafe(hdr, 6);
    if (tagSz > 20 * 1024 * 1024) return {};

    QByteArray tag = f.read(tagSz);
    if (tag.size() < int(tagSz)) return {};

    int pos = 0;

    // skip extended header if present
    if (flags & 0x40) {
        if (pos + 4 > tag.size()) return {};
        quint32 ext = (vmajor >= 4) ? readSyncsafe(tag, pos) : readBE32(tag, pos);
        pos += int(ext);
    }

    while (pos + 10 <= tag.size()) {
        if (tag[pos] == '\0') break;

        QByteArray fid = tag.mid(pos, 4);
        quint32 fsz = (vmajor >= 4) ? readSyncsafe(tag, pos + 4)
                                    : readBE32(tag, pos + 4);
        pos += 10;
        if (fsz == 0 || pos + int(fsz) > tag.size()) break;

        if (fid == "APIC") {
            int fp = pos, fe = pos + int(fsz);
            if (fp >= fe) { pos += fsz; continue; }

            quint8 enc = quint8(tag[fp++]);

            // MIME type (null-terminated ASCII)
            int me = tag.indexOf('\0', fp);
            if (me < 0 || me >= fe) { pos += fsz; continue; }
            fp = me + 1;

            if (fp >= fe) { pos += fsz; continue; }
            fp++; // picture type byte

            // description (encoding-dependent null terminator)
            if (enc == 1 || enc == 2) {
                while (fp + 1 < fe) {
                    if (tag[fp] == '\0' && tag[fp + 1] == '\0') { fp += 2; break; }
                    fp += 2;
                }
            } else {
                int de = tag.indexOf('\0', fp);
                if (de < 0 || de >= fe) { pos += fsz; continue; }
                fp = de + 1;
            }

            if (fp < fe) {
                QImage img;
                img.loadFromData(reinterpret_cast<const uchar*>(
                    tag.constData() + fp), fe - fp);
                if (!img.isNull()) return img;
            }
        }
        pos += int(fsz);
    }
    return {};
}

// FLAC METADATA_BLOCK_PICTURE extraction
QImage ThumbnailProvider::extractFLAC(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};

    if (f.read(4) != "fLaC") return {};

    while (!f.atEnd()) {
        QByteArray bh = f.read(4);
        if (bh.size() < 4) break;

        bool last   = quint8(bh[0]) & 0x80;
        int  btype  = quint8(bh[0]) & 0x7F;
        quint32 blen = (quint8(bh[1]) << 16) | (quint8(bh[2]) << 8) | quint8(bh[3]);

        if (btype == 6) { // PICTURE block
            QByteArray blk = f.read(blen);
            if (blk.size() < int(blen)) break;

            int p = 0;
            if (p + 4 > blk.size()) break;
            p += 4; // picture type

            if (p + 4 > blk.size()) break;
            quint32 ml = readBE32(blk, p); p += 4;
            if (p + int(ml) > blk.size()) break;
            p += int(ml); // MIME

            if (p + 4 > blk.size()) break;
            quint32 dl = readBE32(blk, p); p += 4;
            if (p + int(dl) > blk.size()) break;
            p += int(dl); // description

            if (p + 16 > blk.size()) break;
            p += 16; // width, height, depth, colors

            if (p + 4 > blk.size()) break;
            quint32 dLen = readBE32(blk, p); p += 4;

            if (p + int(dLen) <= blk.size() && dLen > 0) {
                QImage img;
                img.loadFromData(reinterpret_cast<const uchar*>(
                    blk.constData() + p), int(dLen));
                if (!img.isNull()) return img;
            }
        } else {
            f.skip(blen);
        }
        if (last) break;
    }
    return {};
}

// M4A/MP4 covr atom extraction
QImage ThumbnailProvider::extractM4A(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};

    qint64 fsize = f.size();

    std::function<QImage(qint64, qint64)> hunt =
        [&](qint64 start, qint64 end) -> QImage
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

            if (tp == "covr") {
                while (f.pos() + 8 <= aEnd) {
                    QByteArray dh = f.read(8);
                    if (dh.size() < 8) return {};
                    quint32 ds = readBE32(dh, 0);
                    if (ds < 16) return {};
                    qint64 dEnd = f.pos() - 8 + ds;
                    if (dEnd > aEnd) return {};

                    if (dh.mid(4, 4) == "data") {
                        f.skip(8); // type + locale
                        int isz = int(ds) - 16;
                        if (isz > 0 && isz < 50 * 1024 * 1024) {
                            QByteArray id = f.read(isz);
                            QImage img;
                            img.loadFromData(id);
                            if (!img.isNull()) return img;
                        }
                    }
                    f.seek(dEnd);
                }
                return {};
            }

            static const QSet<QByteArray> containers =
                {"moov", "udta", "ilst", "trak", "mdia", "minf", "stbl"};
            if (containers.contains(tp)) {
                QImage r = hunt(f.pos(), aEnd);
                if (!r.isNull()) return r;
            } else if (tp == "meta") {
                f.skip(4); // version + flags
                QImage r = hunt(f.pos(), aEnd);
                if (!r.isNull()) return r;
            }
            f.seek(aEnd);
        }
        return {};
    };
    return hunt(0, fsize);
}

// Directory fallback (cover.jpg, folder.jpg, etc.)
QImage ThumbnailProvider::findDirectoryArt(const QString &filePath)
{
    QDir dir = QFileInfo(filePath).absoluteDir();
    static const QStringList names =
        {"cover", "folder", "front", "album", "artwork", "art", "thumb"};
    static const QStringList exts =
        {"jpg", "jpeg", "png", "webp", "bmp"};

    const QFileInfoList entries = dir.entryInfoList(QDir::Files);
    for (const QFileInfo &fi : entries) {
        QString base = fi.baseName().toLower();
        QString ext  = fi.suffix().toLower();
        if (names.contains(base) && exts.contains(ext)) {
            QImage img(fi.absoluteFilePath());
            if (!img.isNull()) return img;
        }
    }
    return {};
}
