#ifndef BACKEND_H
#define BACKEND_H

// Where file work happens: in this process (normal) or in the root helper
// (root mode). Every method may be called from any thread.

#include "archiveio.h"

#include <QVariant>
#include <memory>

class Backend
{
public:
    virtual ~Backend() {}
    virtual bool isRoot() const = 0;

    virtual bool list(const QString& file, const QByteArray& pass, QVector<ArchiveIO::Entry>* out,
                      ArchiveIO::Info* info, QString* err, const ArchiveIO::Progress& progress = nullptr) = 0;
    virtual bool readEntry(const QString& file, const QByteArray& pass, const QString& path, qint64 maxBytes,
                           QByteArray* data, bool* truncated, QString* err) = 0;
    virtual bool extract(const QString& file, const QByteArray& pass, const QStringList& paths, const QString& strip,
                         const QString& dest, bool overwrite, const ArchiveIO::Progress& progress,
                         ArchiveIO::ExtractResult* result, QString* err) = 0;
    virtual bool rewrite(const QString& file, const QByteArray& pass, const ArchiveIO::Changes& changes,
                         const ArchiveIO::Progress& progress, QString* err) = 0;
    virtual bool create(const QString& dest, const QString& format, const QStringList& sources,
                        const QByteArray& zipPassword, const ArchiveIO::Progress& progress, QString* err) = 0;

    // file system, for the browser and the dialogs
    // entries: name, isDir, size, modified (msecs)
    virtual QVariantList dir(const QString& path, bool hidden, bool foldersOnly, bool* readable) = 0;
    virtual QVector<bool> exists(const QStringList& paths) = 0;
    virtual bool writable(const QString& path) = 0;
    virtual QString mkdir(const QString& path) = 0; // "" on success
    // see fileops.h
    virtual bool transfer(const QString& src, const QString& destDir, bool move,
                          const ArchiveIO::Progress& progress, QString* target, QString* err) = 0;
    virtual bool removePath(const QString& path, const ArchiveIO::Progress& progress, QString* err) = 0;
};

// the backend in use; the local one unless root mode is on. Holders keep it
// alive, so a job that runs while root mode ends finishes safely.
std::shared_ptr<Backend> backend();
void setBackend(std::shared_ptr<Backend> b); // nullptr = back to local

// the shared implementation (also used by the root helper)
class LocalBackend : public Backend
{
public:
    bool isRoot() const override { return false; }
    bool list(const QString& file, const QByteArray& pass, QVector<ArchiveIO::Entry>* out,
              ArchiveIO::Info* info, QString* err, const ArchiveIO::Progress& progress = nullptr) override;
    bool readEntry(const QString& file, const QByteArray& pass, const QString& path, qint64 maxBytes,
                   QByteArray* data, bool* truncated, QString* err) override;
    bool extract(const QString& file, const QByteArray& pass, const QStringList& paths, const QString& strip,
                 const QString& dest, bool overwrite, const ArchiveIO::Progress& progress,
                 ArchiveIO::ExtractResult* result, QString* err) override;
    bool rewrite(const QString& file, const QByteArray& pass, const ArchiveIO::Changes& changes,
                 const ArchiveIO::Progress& progress, QString* err) override;
    bool create(const QString& dest, const QString& format, const QStringList& sources,
                const QByteArray& zipPassword, const ArchiveIO::Progress& progress, QString* err) override;
    QVariantList dir(const QString& path, bool hidden, bool foldersOnly, bool* readable) override;
    QVector<bool> exists(const QStringList& paths) override;
    bool writable(const QString& path) override;
    QString mkdir(const QString& path) override;
    bool transfer(const QString& src, const QString& destDir, bool move,
                  const ArchiveIO::Progress& progress, QString* target, QString* err) override;
    bool removePath(const QString& path, const ArchiveIO::Progress& progress, QString* err) override;
};

// conversions for the wire between app and helper
namespace Wire {
QVariantMap fromEntry(const ArchiveIO::Entry& e);
ArchiveIO::Entry toEntry(const QVariantMap& m);
QVariantMap fromInfo(const ArchiveIO::Info& i);
ArchiveIO::Info toInfo(const QVariantMap& m);
QVariantMap fromChanges(const ArchiveIO::Changes& c);
ArchiveIO::Changes toChanges(const QVariantMap& m);
QByteArray frame(const QVariantMap& m);
// takes complete frames off the front of buf
bool takeFrame(QByteArray* buf, QVariantMap* out);
}

#endif
