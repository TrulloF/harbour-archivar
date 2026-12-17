#ifndef ARCHIVEIMAGEPROVIDER_H
#define ARCHIVEIMAGEPROVIDER_H

// image://archivar/<revision>/<hex of the entry path>: decodes an image
// straight from the open archive, in a loader thread. SVG is rendered at the
// requested size, so it stays sharp when zoomed.

#include <QQuickImageProvider>

class ArchiveSession;

class ArchiveImageProvider : public QQuickImageProvider
{
public:
    explicit ArchiveImageProvider(ArchiveSession* session);
    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

private:
    ArchiveSession* m_session;
};

#endif
