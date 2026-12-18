#include "archiveimageprovider.h"
#include "archiveio.h"
#include "backend.h"
#include "archivesession.h"

#include <QBuffer>
#include <QImageReader>

ArchiveImageProvider::ArchiveImageProvider(ArchiveSession* session)
    : QQuickImageProvider(QQuickImageProvider::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading)
    , m_session(session)
{
}

QImage ArchiveImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
    const int slash = id.indexOf(QLatin1Char('/'));
    if (slash < 0)
        return QImage();
    const QString path = QString::fromUtf8(QByteArray::fromHex(id.mid(slash + 1).toLatin1()));

    QString file;
    QByteArray pass;
    m_session->snapshot(&file, &pass);
    if (file.isEmpty())
        return QImage();

    QByteArray data;
    bool truncated = false;
    QString err;
    if (!backend()->readEntry(file, pass, path, 96 * 1024 * 1024, &data, &truncated, &err) || truncated)
        return QImage();

    const QString lower = path.toLower();
    const int dot = lower.lastIndexOf(QLatin1Char('.'));
    QByteArray format = dot >= 0 ? lower.mid(dot + 1).toLatin1() : QByteArray();
    if (format == "jpeg")
        format = "jpg";
    if (format == "tif")
        format = "tiff";
    const bool vector = format == "svg" || format == "svgz";

    QBuffer buf(&data);
    buf.open(QIODevice::ReadOnly);
    QImageReader reader(&buf, format);
    if (!reader.canRead()) {
        // wrong or missing extension: let Qt look at the content
        buf.seek(0);
        reader.setFormat(QByteArray());
        reader.setAutoDetectImageFormat(true);
    }
    // ICO files hold several sizes: take the largest
    if (format == "ico" || format == "cur") {
        int best = 0;
        QSize bestSize;
        for (int i = 0; i < reader.imageCount(); ++i) {
            reader.jumpToImage(i);
            const QSize s = reader.size();
            if (s.width() * s.height() > bestSize.width() * bestSize.height()) {
                bestSize = s;
                best = i;
            }
        }
        reader.jumpToImage(best);
    }

    const QSize orig = reader.size();
    // a tiny file can claim a huge picture; only JPEG and SVG are decoded
    // straight to the smaller size, the others need all pixels in memory
    const bool jpeg = reader.format() == "jpeg" || reader.format() == "jpg";
    if (!vector && qint64(orig.width()) * orig.height() > Q_INT64_C(1000000) * (jpeg ? 400 : 120))
        return QImage();
    if (orig.isValid() && (requestedSize.width() > 0 || requestedSize.height() > 0)) {
        QSize box(requestedSize.width() > 0 ? requestedSize.width() : INT_MAX / 4,
                  requestedSize.height() > 0 ? requestedSize.height() : INT_MAX / 4);
        const QSize target = orig.scaled(box, Qt::KeepAspectRatio);
        if (vector || target.width() < orig.width())
            reader.setScaledSize(target);
    } else if (vector && orig.isValid() && orig.width() < 512) {
        // small SVG without a requested size: render it larger than its nominal size
        reader.setScaledSize(orig.scaled(QSize(1024, 1024), Qt::KeepAspectRatio));
    }

    const QImage img = reader.read();
    if (size)
        *size = img.size();
    return img;
}
