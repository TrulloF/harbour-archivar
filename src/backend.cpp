#include "backend.h"
#include <QCoreApplication>
#include "fileops.h"

#include <QCollator>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMutex>
#include <QtEndian>

#include <sys/stat.h>
#include <unistd.h>

namespace {
QMutex s_mutex;
std::shared_ptr<Backend> s_local = std::make_shared<LocalBackend>();
std::shared_ptr<Backend> s_backend;
}

std::shared_ptr<Backend> backend()
{
    QMutexLocker lock(&s_mutex);
    return s_backend ? s_backend : s_local;
}

void setBackend(std::shared_ptr<Backend> b)
{
    QMutexLocker lock(&s_mutex);
    s_backend = b;
}

bool LocalBackend::list(const QString& file, const QByteArray& pass, QVector<ArchiveIO::Entry>* out,
                        ArchiveIO::Info* info, QString* err, const ArchiveIO::Progress& progress)
{
    return ArchiveIO::list(file, pass, out, info, err, progress);
}

bool LocalBackend::readEntry(const QString& file, const QByteArray& pass, const QString& path, qint64 maxBytes,
                             QByteArray* data, bool* truncated, QString* err)
{
    return ArchiveIO::readEntry(file, pass, path, maxBytes, data, truncated, err);
}

bool LocalBackend::extract(const QString& file, const QByteArray& pass, const QStringList& paths, const QString& strip,
                           const QString& dest, bool overwrite, const ArchiveIO::Progress& progress,
                           ArchiveIO::ExtractResult* result, QString* err)
{
    return ArchiveIO::extract(file, pass, paths, strip, dest, overwrite, progress, result, err);
}

bool LocalBackend::rewrite(const QString& file, const QByteArray& pass, const ArchiveIO::Changes& changes,
                           const ArchiveIO::Progress& progress, QString* err)
{
    return ArchiveIO::rewrite(file, pass, changes, progress, err);
}

bool LocalBackend::create(const QString& dest, const QString& format, const QStringList& sources,
                          const QByteArray& zipPassword, const ArchiveIO::Progress& progress, QString* err)
{
    return ArchiveIO::create(dest, format, sources, zipPassword, progress, err);
}

QVariantList LocalBackend::dir(const QString& path, bool hidden, bool foldersOnly, bool* readable)
{
    QDir::Filters filters = QDir::NoDotAndDotDot | QDir::AllDirs;
    if (!foldersOnly)
        filters |= QDir::Files;
    if (hidden)
        filters |= QDir::Hidden | QDir::System;
    if (readable)
        *readable = QFileInfo(path).isReadable();
    QFileInfoList list = QDir(path).entryInfoList(filters, QDir::NoSort);
    QCollator coll;
    coll.setNumericMode(true);
    coll.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(list.begin(), list.end(), [&](const QFileInfo& a, const QFileInfo& b) {
        if (a.isDir() != b.isDir())
            return a.isDir();
        return coll.compare(a.fileName(), b.fileName()) < 0;
    });
    QVariantList out;
    for (const QFileInfo& fi : list) {
        QVariantMap m;
        m.insert(QStringLiteral("name"), fi.fileName());
        m.insert(QStringLiteral("isDir"), fi.isDir());
        m.insert(QStringLiteral("size"), fi.isDir() ? 0 : fi.size());
        m.insert(QStringLiteral("modified"), fi.lastModified().toMSecsSinceEpoch());
        out << m;
    }
    return out;
}

QVector<bool> LocalBackend::exists(const QStringList& paths)
{
    QVector<bool> out;
    out.reserve(paths.size());
    for (const QString& p : paths)
        out << QFileInfo::exists(p);
    return out;
}

bool LocalBackend::writable(const QString& path)
{
    return ::access(QFile::encodeName(path).constData(), W_OK) == 0;
}

QString LocalBackend::mkdir(const QString& path)
{
    const QFileInfo fi(path);
    if (fi.exists())
        return QCoreApplication::translate("Backend", "Diesen Namen gibt es hier schon");
    if (!QDir().mkdir(path))
        return QCoreApplication::translate("Backend", "Ordner kann hier nicht angelegt werden");
    // as root: give it the owner of the folder it is in
    if (::geteuid() == 0) {
        struct stat st;
        if (::stat(QFile::encodeName(fi.absolutePath()).constData(), &st) == 0) {
            if (::chown(QFile::encodeName(path).constData(), st.st_uid, st.st_gid) != 0) {
                // not fatal: the folder exists, it just belongs to root
            }
        }
    }
    return QString();
}

bool LocalBackend::transfer(const QString& src, const QString& destDir, bool move,
                            const ArchiveIO::Progress& progress, QString* target, QString* err)
{
    return FileOps::transfer(src, destDir, move, progress, target, err);
}

bool LocalBackend::removePath(const QString& path, const ArchiveIO::Progress& progress, QString* err)
{
    return FileOps::remove(path, progress, err);
}

// ------------------------------------------------------------------ wire

namespace Wire {

QVariantMap fromEntry(const ArchiveIO::Entry& e)
{
    QVariantMap m;
    m.insert(QStringLiteral("p"), e.path);
    m.insert(QStringLiteral("d"), e.dir);
    m.insert(QStringLiteral("i"), e.implicitDir);
    m.insert(QStringLiteral("l"), e.symlink);
    m.insert(QStringLiteral("e"), e.encrypted);
    m.insert(QStringLiteral("s"), e.size);
    m.insert(QStringLiteral("t"), e.mtime);
    m.insert(QStringLiteral("m"), e.mode);
    if (!e.link.isEmpty())
        m.insert(QStringLiteral("k"), e.link);
    return m;
}

ArchiveIO::Entry toEntry(const QVariantMap& m)
{
    ArchiveIO::Entry e;
    e.path = m.value(QStringLiteral("p")).toString();
    e.dir = m.value(QStringLiteral("d")).toBool();
    e.implicitDir = m.value(QStringLiteral("i")).toBool();
    e.symlink = m.value(QStringLiteral("l")).toBool();
    e.encrypted = m.value(QStringLiteral("e")).toBool();
    e.size = m.value(QStringLiteral("s")).toLongLong();
    e.mtime = m.value(QStringLiteral("t")).toLongLong();
    e.mode = m.value(QStringLiteral("m")).toInt();
    e.link = m.value(QStringLiteral("k")).toString();
    return e;
}

QVariantMap fromInfo(const ArchiveIO::Info& i)
{
    QVariantMap m;
    m.insert(QStringLiteral("format"), i.format);
    m.insert(QStringLiteral("formatCode"), i.formatCode);
    m.insert(QStringLiteral("filters"), i.filters);
    QVariantList codes;
    for (int c : i.filterCodes)
        codes << c;
    m.insert(QStringLiteral("filterCodes"), codes);
    m.insert(QStringLiteral("raw"), i.raw);
    m.insert(QStringLiteral("encrypted"), i.encrypted);
    return m;
}

ArchiveIO::Info toInfo(const QVariantMap& m)
{
    ArchiveIO::Info i;
    i.format = m.value(QStringLiteral("format")).toString();
    i.formatCode = m.value(QStringLiteral("formatCode")).toInt();
    i.filters = m.value(QStringLiteral("filters")).toStringList();
    for (const QVariant& v : m.value(QStringLiteral("filterCodes")).toList())
        i.filterCodes << v.toInt();
    i.raw = m.value(QStringLiteral("raw")).toBool();
    i.encrypted = m.value(QStringLiteral("encrypted")).toBool();
    return i;
}

QVariantMap fromChanges(const ArchiveIO::Changes& c)
{
    QVariantMap m;
    m.insert(QStringLiteral("remove"), c.remove);
    QVariantMap ren;
    for (auto it = c.rename.constBegin(); it != c.rename.constEnd(); ++it)
        ren.insert(it.key(), it.value());
    m.insert(QStringLiteral("rename"), ren);
    m.insert(QStringLiteral("newFolders"), c.newFolders);
    m.insert(QStringLiteral("addSources"), c.addSources);
    m.insert(QStringLiteral("addTarget"), c.addTarget);
    return m;
}

ArchiveIO::Changes toChanges(const QVariantMap& m)
{
    ArchiveIO::Changes c;
    c.remove = m.value(QStringLiteral("remove")).toStringList();
    const QVariantMap ren = m.value(QStringLiteral("rename")).toMap();
    for (auto it = ren.constBegin(); it != ren.constEnd(); ++it)
        c.rename.insert(it.key(), it.value().toString());
    c.newFolders = m.value(QStringLiteral("newFolders")).toStringList();
    c.addSources = m.value(QStringLiteral("addSources")).toStringList();
    c.addTarget = m.value(QStringLiteral("addTarget")).toString();
    return c;
}

QByteArray frame(const QVariantMap& m)
{
    QByteArray body;
    QDataStream ds(&body, QIODevice::WriteOnly);
    ds.setVersion(QDataStream::Qt_5_6);
    ds << m;
    QByteArray out(4, '\0');
    qToBigEndian<quint32>(quint32(body.size()), reinterpret_cast<uchar*>(out.data()));
    return out + body;
}

bool takeFrame(QByteArray* buf, QVariantMap* out)
{
    if (buf->size() < 4)
        return false;
    const quint32 len = qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(buf->constData()));
    if (quint32(buf->size() - 4) < len)
        return false;
    const QByteArray body = buf->mid(4, int(len));
    buf->remove(0, int(len) + 4);
    QDataStream ds(body);
    ds.setVersion(QDataStream::Qt_5_6);
    out->clear();
    ds >> *out;
    return true;
}

} // namespace Wire
