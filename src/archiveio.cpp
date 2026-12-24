#include "archiveio.h"
#include <QCoreApplication>

#include <archive.h>
#include <archive_entry.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>
#include <cerrno>

namespace ArchiveIO {

namespace {

const int kBlock = 64 * 1024;

QString errorOf(archive* a)
{
    const char* s = archive_error_string(a);
    return s ? QString::fromUtf8(s) : QCoreApplication::translate("ArchiveIO", "unbekannter Fehler");
}

QString pathOf(archive_entry* e)
{
    const char* u = archive_entry_pathname_utf8(e);
    if (u)
        return QString::fromUtf8(u);
    const char* l = archive_entry_pathname(e);
    return l ? QString::fromLocal8Bit(l) : QString();
}

bool isDirEntry(archive_entry* e, const QString& rawPath)
{
    return archive_entry_filetype(e) == AE_IFDIR || rawPath.endsWith(QLatin1Char('/'));
}

archive* openReader(const QString& file, const QByteArray& pass, bool raw, QString* err)
{
    archive* a = archive_read_new();
    archive_read_support_filter_all(a);
    if (raw)
        archive_read_support_format_raw(a);
    else
        archive_read_support_format_all(a);
    if (!pass.isEmpty())
        archive_read_add_passphrase(a, pass.constData());
    if (archive_read_open_filename(a, QFile::encodeName(file).constData(), kBlock) != ARCHIVE_OK) {
        if (err)
            *err = errorOf(a);
        archive_read_free(a);
        return nullptr;
    }
    return a;
}

// name for the single entry of a raw compressed file: "notes.txt.gz" -> "notes.txt"
QString rawName(const QString& file)
{
    QString n = QFileInfo(file).fileName();
    const int dot = n.lastIndexOf(QLatin1Char('.'));
    if (dot > 0)
        n.truncate(dot);
    return n.isEmpty() ? QStringLiteral("data") : n;
}

void fillInfo(archive* a, Info* info, bool raw)
{
    if (!info)
        return;
    info->raw = raw;
    info->formatCode = archive_format(a);
    const char* fn = archive_format_name(a);
    info->format = fn ? QString::fromUtf8(fn) : QString();
    info->filters.clear();
    info->filterCodes.clear();
    const int n = archive_filter_count(a);
    for (int i = 0; i < n; ++i) {
        const int code = archive_filter_code(a, i);
        if (code == ARCHIVE_FILTER_NONE)
            continue;
        info->filterCodes << code;
        const char* name = archive_filter_name(a, i);
        info->filters << (name ? QString::fromUtf8(name) : QString::number(code));
    }
    if (archive_read_has_encrypted_entries(a) > 0)
        info->encrypted = true;
}

// Runs fn for every entry. fn gets the normalised path; it returns true to go
// on. A file that is no archive but a compressed single file is read with the
// raw format (one entry).
bool forEach(const QString& file, const QByteArray& pass, Info* info, QString* err,
             const std::function<bool(archive*, archive_entry*, const QString&, const QString&)>& fn,
             archive** keep = nullptr)
{
    for (int attempt = 0; attempt < 2; ++attempt) {
        const bool raw = attempt == 1;
        QString openErr;
        archive* a = openReader(file, pass, raw, &openErr);
        if (!a) {
            // libarchive picks the format while opening: a compressed single
            // file (.gz, .xz …) fails here and is read again as raw
            if (!raw && openErr.contains(QLatin1String("Unrecognized archive format")))
                continue;
            if (err)
                *err = openErr;
            return false;
        }
        bool first = true;
        bool ok = true;
        for (;;) {
            archive_entry* e = nullptr;
            const int r = archive_read_next_header(a, &e);
            if (r == ARCHIVE_EOF) {
                if (first)
                    fillInfo(a, info, raw);
                break;
            }
            if (r < ARCHIVE_WARN) {
                const QString msg = errorOf(a);
                if (first && !raw && msg.contains(QLatin1String("Unrecognized archive format"))) {
                    // maybe a single compressed file: try again as raw
                    ok = false;
                    break;
                }
                if (err)
                    *err = msg;
                if (info && first)
                    fillInfo(a, info, raw);
                archive_read_free(a);
                return false;
            }
            if (first) {
                fillInfo(a, info, raw);
                if (raw && archive_filter_count(a) <= 1) {
                    // not compressed either: really unknown
                    if (err)
                        *err = QCoreApplication::translate("ArchiveIO", "Unbekanntes Archivformat");
                    archive_read_free(a);
                    return false;
                }
            }
            first = false;
            if (info && archive_entry_is_encrypted(e))
                info->encrypted = true;
            const QString rawPath = raw ? rawName(file) : pathOf(e);
            const QString p = normalise(rawPath);
            if (!fn(a, e, p, rawPath))
                break;
        }
        if (!ok) {
            archive_read_free(a);
            continue;
        }
        if (keep)
            *keep = a;
        else
            archive_read_free(a);
        return true;
    }
    return false;
}

QString suffixFormat(const QString& f)
{
    return f.toLower();
}

// Sets format and filters of a new writer. Returns false with err when unknown.
bool setupWriter(archive* w, const QString& format, QString* err)
{
    const QString f = suffixFormat(format);
    int r = ARCHIVE_OK;
    if (f == QLatin1String("zip")) {
        r = archive_write_set_format_zip(w);
        archive_write_set_format_option(w, "zip", "hdrcharset", "UTF-8");
    } else if (f == QLatin1String("7z")) {
        r = archive_write_set_format_7zip(w);
    } else if (f.startsWith(QLatin1String("tar"))) {
        r = archive_write_set_format_pax_restricted(w);
        if (r >= ARCHIVE_WARN) {
            if (f == QLatin1String("tar.gz"))
                r = archive_write_add_filter_gzip(w);
            else if (f == QLatin1String("tar.xz"))
                r = archive_write_add_filter_xz(w);
            else if (f == QLatin1String("tar.bz2"))
                r = archive_write_add_filter_bzip2(w);
            else if (f == QLatin1String("tar.zst"))
                r = archive_write_add_filter_zstd(w);
            else if (f != QLatin1String("tar"))
                r = ARCHIVE_FATAL;
        }
    } else {
        r = ARCHIVE_FATAL;
    }
    if (r < ARCHIVE_WARN) {
        if (err)
            *err = QCoreApplication::translate("ArchiveIO", "Format %1 kann nicht geschrieben werden: %2").arg(format, errorOf(w));
        return false;
    }
    return true;
}

bool setupWriterLike(archive* w, const Info& info, QString* err)
{
    int r;
    const int base = info.formatCode & ARCHIVE_FORMAT_BASE_MASK;
    if (base == ARCHIVE_FORMAT_ZIP) {
        r = archive_write_set_format_zip(w);
        archive_write_set_format_option(w, "zip", "hdrcharset", "UTF-8");
    } else if (base == ARCHIVE_FORMAT_7ZIP) {
        r = archive_write_set_format_7zip(w);
    } else if (base == ARCHIVE_FORMAT_TAR) {
        r = info.formatCode == ARCHIVE_FORMAT_TAR_GNUTAR ? archive_write_set_format_gnutar(w)
                                                         : archive_write_set_format_pax_restricted(w);
    } else {
        r = ARCHIVE_FATAL;
    }
    // the reader lists filters from the format outwards, the writer chains
    // them in the order they are added, also from the format outwards
    for (int code : info.filterCodes) {
        if (r < ARCHIVE_WARN)
            break;
        r = archive_write_add_filter(w, code);
    }
    if (r < ARCHIVE_WARN) {
        if (err)
            *err = QCoreApplication::translate("ArchiveIO", "Dieses Format kann nicht geschrieben werden: %1").arg(errorOf(w));
        return false;
    }
    return true;
}

bool copyData(archive* in, archive* out, const std::function<bool()>& tick, QString* err)
{
    QByteArray buf(kBlock, Qt::Uninitialized);
    for (;;) {
        const la_ssize_t n = archive_read_data(in, buf.data(), size_t(buf.size()));
        if (n == 0)
            return true;
        if (n < 0) {
            if (err)
                *err = errorOf(in);
            return false;
        }
        if (archive_write_data(out, buf.constData(), size_t(n)) < 0) {
            if (err)
                *err = errorOf(out);
            return false;
        }
        if (tick && !tick()) {
            if (err)
                *err = QCoreApplication::translate("ArchiveIO", "Abgebrochen");
            return false;
        }
    }
}

// plain aggregate (C++11 allows brace init only without member initialisers)
struct DiskItem {
    QString disk;
    QString arc;
    bool dir;
    qint64 size;
    QString link; // target when it is a symbolic link
};

// What is left out, for the message after packing
struct Skipped {
    Skipped() : count(0) {}
    int count;
    QString first;
    QString text() const
    {
        if (count == 0)
            return QString();
        return count == 1 ? QCoreApplication::translate("ArchiveIO", "Ausgelassen (Socket, Pipe oder Gerät): %1").arg(first)
                          : QCoreApplication::translate("ArchiveIO", "%1 Einträge ausgelassen (Sockets, Pipes oder Geräte), z. B. %2").arg(count).arg(first);
    }
};

// Everything below a folder. Links are stored as links. An unreadable folder
// is an error: an archive that silently lacks files is dangerous when the
// originals are deleted afterwards.
bool collectFolder(const QString& disk, const QString& arc, QVector<DiskItem>* items, Skipped* skipped, QString* err)
{
    const QFileInfo self(disk);
    if (!self.isReadable() || !self.isExecutable()) {
        if (err)
            *err = QCoreApplication::translate("ArchiveIO", "Der Ordner %1 kann nicht gelesen werden. Es wurde nichts gepackt.").arg(disk);
        return false;
    }
    const QFileInfoList list = QDir(disk).entryInfoList(
        QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo& ci : list) {
        const QString p = disk + QLatin1Char('/') + ci.fileName();
        const QString a = arc + QLatin1Char('/') + ci.fileName();
        struct stat st;
        if (::lstat(QFile::encodeName(p).constData(), &st) != 0) {
            if (err)
                *err = QCoreApplication::translate("ArchiveIO", "Kann %1 nicht lesen: %2").arg(p, QString::fromLocal8Bit(strerror(errno)));
            return false;
        }
        if (S_ISLNK(st.st_mode)) {
            char buf[4096];
            const ssize_t n = ::readlink(QFile::encodeName(p).constData(), buf, sizeof(buf));
            if (n <= 0 || n >= ssize_t(sizeof(buf))) {
                if (err)
                    *err = QCoreApplication::translate("ArchiveIO", "Kann den Link %1 nicht lesen").arg(p);
                return false;
            }
            items->append({ p, a, false, 0, QFile::decodeName(QByteArray(buf, int(n))) });
        } else if (S_ISDIR(st.st_mode)) {
            items->append({ p, a, true, 0, QString() });
            if (!collectFolder(p, a, items, skipped, err))
                return false;
        } else if (S_ISREG(st.st_mode)) {
            items->append({ p, a, false, qint64(st.st_size), QString() });
        } else if (skipped->count++ == 0) {
            skipped->first = p;
        }
    }
    return true;
}

// Files and folders to add, with their paths in the archive. A chosen item
// that is a link itself is packed as what it points to.
bool collect(const QStringList& sources, const QString& target, QVector<DiskItem>* items, Skipped* skipped, QString* err)
{
    const QString prefix = target.isEmpty() ? QString() : target + QLatin1Char('/');
    for (const QString& src : sources) {
        const QFileInfo fi(src);
        if (!fi.exists()) {
            if (err)
                *err = QCoreApplication::translate("ArchiveIO", "Nicht gefunden: %1").arg(src);
            return false;
        }
        const QString base = prefix + fi.fileName();
        if (fi.isDir()) {
            items->append({ fi.absoluteFilePath(), base, true, 0, QString() });
            if (!collectFolder(fi.absoluteFilePath(), base, items, skipped, err))
                return false;
        } else if (fi.isFile()) {
            items->append({ fi.absoluteFilePath(), base, false, fi.size(), QString() });
        } else if (skipped->count++ == 0) {
            skipped->first = fi.absoluteFilePath();
        }
    }
    if (items->isEmpty()) {
        if (err)
            *err = skipped->count ? skipped->text() : QCoreApplication::translate("ArchiveIO", "Nichts zum Packen ausgewählt");
        return false;
    }
    return true;
}

int diskMode(const QString& path, bool dir)
{
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) == 0)
        return int(st.st_mode & 07777);
    return dir ? 0755 : 0644;
}

bool writeDiskItem(archive* w, const DiskItem& item, qint64* done, const Progress& progress, qint64 total, QString* err)
{
    archive_entry* e = archive_entry_new();
    const QFileInfo fi(item.disk);
    archive_entry_update_pathname_utf8(e, (item.arc + (item.dir ? QStringLiteral("/") : QString())).toUtf8().constData());
    if (!item.link.isEmpty()) {
        struct stat st;
        const bool have = ::lstat(QFile::encodeName(item.disk).constData(), &st) == 0;
        archive_entry_set_filetype(e, AE_IFLNK);
        archive_entry_update_symlink_utf8(e, item.link.toUtf8().constData());
        archive_entry_set_perm(e, 0777);
        archive_entry_set_mtime(e, have ? st.st_mtime : 0, 0);
    } else {
        archive_entry_set_filetype(e, item.dir ? AE_IFDIR : AE_IFREG);
        archive_entry_set_perm(e, mode_t(diskMode(item.disk, item.dir)));
        archive_entry_set_mtime(e, fi.lastModified().toMSecsSinceEpoch() / 1000, 0);
    }
    archive_entry_set_size(e, item.dir ? 0 : item.size);
    if (archive_write_header(w, e) < ARCHIVE_WARN) {
        if (err)
            *err = QStringLiteral("%1: %2").arg(item.arc, errorOf(w));
        archive_entry_free(e);
        return false;
    }
    archive_entry_free(e);
    if (item.dir || !item.link.isEmpty())
        return true;
    QFile f(item.disk);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err)
            *err = QCoreApplication::translate("ArchiveIO", "Kann %1 nicht lesen: %2").arg(item.disk, f.errorString());
        return false;
    }
    QByteArray buf(kBlock, Qt::Uninitialized);
    qint64 written = 0;
    while (written < item.size) {
        const qint64 n = f.read(buf.data(), qMin<qint64>(buf.size(), item.size - written));
        if (n <= 0) {
            if (err)
                *err = QCoreApplication::translate("ArchiveIO", "Kann %1 nicht lesen").arg(item.disk);
            return false;
        }
        if (archive_write_data(w, buf.constData(), size_t(n)) < 0) {
            if (err)
                *err = errorOf(w);
            return false;
        }
        written += n;
        *done += n;
        if (progress && !progress(*done, total)) {
            if (err)
                *err = QCoreApplication::translate("ArchiveIO", "Abgebrochen");
            return false;
        }
    }
    return true;
}

// Reads every entry completely (decompression and checksums run), counting them
bool verify(const QString& file, const QByteArray& pass, int* count, QString* err)
{
    int n = 0;
    QByteArray buf(kBlock, Qt::Uninitialized);
    QString readErr;
    const bool ok = forEach(file, pass, nullptr, err, [&](archive* a, archive_entry*, const QString&, const QString&) {
        ++n;
        for (;;) {
            const la_ssize_t r = archive_read_data(a, buf.data(), size_t(buf.size()));
            if (r == 0)
                return true;
            if (r < 0) {
                readErr = errorOf(a);
                return false;
            }
        }
    });
    if (!readErr.isEmpty()) {
        if (err)
            *err = readErr;
        return false;
    }
    *count = n;
    return ok;
}

// rename that never replaces; errno EEXIST when the name is taken
int renameNoReplace(const QByteArray& from, const QByteArray& to)
{
#ifdef SYS_renameat2
    if (::syscall(SYS_renameat2, AT_FDCWD, from.constData(), AT_FDCWD, to.constData(), 1u /* RENAME_NOREPLACE */) == 0)
        return 0;
    if (errno != EINVAL && errno != ENOSYS)
        return -1;
#endif
    struct stat st;
    if (::lstat(to.constData(), &st) == 0) {
        errno = EEXIST;
        return -1;
    }
    if (errno != ENOENT)
        return -1;
    return ::rename(from.constData(), to.constData());
}

// Pushes a file or folder to the storage, so that a power loss right after
// the rename cannot leave an empty file in place of the old one
bool flush(const QString& path, bool dir)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | (dir ? O_DIRECTORY : 0));
    if (fd < 0)
        return false;
    const bool ok = ::fsync(fd) == 0 || errno == EINVAL || errno == ENOSYS; // some FUSE file systems have no fsync
    ::close(fd);
    return ok;
}

// As root, files we create get an ordinary owner instead of root: a changed
// archive keeps its owner, a new one gets the owner of its folder.
void giveTo(const QString& path, const struct stat& owner)
{
    if (::geteuid() != 0 || owner.st_uid == 0)
        return;
    if (::lchown(QFile::encodeName(path).constData(), owner.st_uid, owner.st_gid) != 0) {
        // not fatal: the file is complete, it only stays root's
    }
}

bool statOf(const QString& path, struct stat* st)
{
    return ::stat(QFile::encodeName(path).constData(), st) == 0;
}

// The final step of rewrite/create: check the new file, then move it in place
bool commit(QTemporaryFile& tmp, const QString& dest, const QByteArray& pass, int expected, int keepModeOf,
            const struct stat* owner, bool replace, QString* err)
{
    int count = 0;
    QString verr;
    if (!verify(tmp.fileName(), pass, &count, &verr)) {
        if (err)
            *err = QCoreApplication::translate("ArchiveIO", "Die Prüfung der neuen Datei ist fehlgeschlagen, das Original bleibt unverändert: %1").arg(verr);
        return false;
    }
    if (count != expected) {
        if (err)
            *err = QCoreApplication::translate("ArchiveIO", "Die neue Datei enthält %1 statt %2 Einträge, das Original bleibt unverändert.").arg(count).arg(expected);
        return false;
    }
    if (keepModeOf >= 0)
        ::chmod(QFile::encodeName(tmp.fileName()).constData(), mode_t(keepModeOf));
    if (owner)
        giveTo(tmp.fileName(), *owner);
    if (!flush(tmp.fileName(), false)) {
        if (err)
            *err = QCoreApplication::translate("ArchiveIO", "Die neue Datei konnte nicht sicher gespeichert werden: %1").arg(QString::fromLocal8Bit(strerror(errno)));
        return false;
    }
    const QByteArray from = QFile::encodeName(tmp.fileName()), to = QFile::encodeName(dest);
    if ((replace ? ::rename(from.constData(), to.constData()) : renameNoReplace(from, to)) != 0) {
        if (err && errno == EEXIST)
            *err = QCoreApplication::translate("ArchiveIO", "Die Datei %1 gibt es inzwischen schon.").arg(dest);
        else if (err)
            *err = QCoreApplication::translate("ArchiveIO", "Kann die neue Datei nicht an ihren Platz bringen: %1").arg(QString::fromLocal8Bit(strerror(errno)));
        return false;
    }
    tmp.setAutoRemove(false); // it is the archive now
    flush(QFileInfo(dest).absolutePath(), true);
    return true;
}

bool openTemp(QTemporaryFile& tmp, const QString& nextTo, QString* err)
{
    const QFileInfo fi(nextTo);
    tmp.setFileTemplate(fi.absolutePath() + QStringLiteral("/.") + fi.fileName() + QStringLiteral(".archivar-XXXXXX"));
    if (!tmp.open()) {
        if (err)
            *err = QCoreApplication::translate("ArchiveIO", "Kann im Ordner %1 keine Datei anlegen: %2").arg(fi.absolutePath(), tmp.errorString());
        return false;
    }
    tmp.close(); // libarchive writes it by name
    return true;
}

} // namespace

QString normalise(const QString& in)
{
    QString p = in;
    while (p.startsWith(QLatin1String("./")))
        p.remove(0, 2);
    while (p.startsWith(QLatin1Char('/')))
        p.remove(0, 1);
    while (p.contains(QLatin1String("//")))
        p.replace(QLatin1String("//"), QLatin1String("/"));
    p.replace(QLatin1String("/./"), QLatin1String("/"));
    while (p.endsWith(QLatin1Char('/')))
        p.chop(1);
    if (p == QLatin1String("."))
        p.clear();
    return p;
}

bool isUnder(const QString& path, const QString& folder)
{
    if (folder.isEmpty())
        return true;
    return path == folder || (path.startsWith(folder) && path.at(folder.size()) == QLatin1Char('/'));
}

bool needsPassword(const QString& err)
{
    return err.contains(QLatin1String("assphrase"), Qt::CaseInsensitive);
}

bool list(const QString& file, const QByteArray& pass, QVector<Entry>* out, Info* info, QString* err,
          const Progress& progress)
{
    const qint64 total = QFileInfo(file).size();
    bool cancelled = false;
    QHash<QString, int> index;
    QVector<Entry> entries;
    const bool ok = forEach(file, pass, info, err, [&](archive* a, archive_entry* e, const QString& p, const QString& rawPath) {
        if (progress && !progress(archive_filter_bytes(a, -1), total)) {
            cancelled = true;
            return false;
        }
        if (p.isEmpty())
            return true;
        Entry en;
        en.path = p;
        en.dir = isDirEntry(e, rawPath);
        en.symlink = archive_entry_filetype(e) == AE_IFLNK;
        en.encrypted = archive_entry_is_encrypted(e);
        en.size = archive_entry_size_is_set(e) ? archive_entry_size(e) : 0;
        en.mtime = archive_entry_mtime_is_set(e) ? archive_entry_mtime(e) : 0;
        en.mode = int(archive_entry_perm(e));
        if (en.symlink) {
            const char* l = archive_entry_symlink_utf8(e);
            en.link = l ? QString::fromUtf8(l) : QString();
        }
        auto it = index.find(p);
        if (it != index.end())
            entries[it.value()] = en; // a later entry replaces an earlier one
        else {
            index.insert(p, entries.size());
            entries.append(en);
        }
        return true;
    });
    if (cancelled) {
        if (err)
            *err = QCoreApplication::translate("ArchiveIO", "Abgebrochen");
        return false;
    }
    if (!ok)
        return false;
    // folders that only exist as part of deeper paths
    const int n = entries.size();
    for (int i = 0; i < n; ++i) {
        QString p = entries.at(i).path;
        int slash;
        while ((slash = p.lastIndexOf(QLatin1Char('/'))) > 0) {
            p.truncate(slash);
            if (index.contains(p))
                break;
            Entry d;
            d.path = p;
            d.dir = true;
            d.implicitDir = true;
            index.insert(p, entries.size());
            entries.append(d);
        }
    }
    *out = entries;
    return true;
}

bool readEntry(const QString& file, const QByteArray& pass, const QString& path,
               qint64 maxBytes, QByteArray* data, bool* truncated, QString* err)
{
    bool found = false;
    QString readErr;
    const bool ok = forEach(file, pass, nullptr, err, [&](archive* a, archive_entry* e, const QString& p, const QString& rawPath) {
        if (p != path || isDirEntry(e, rawPath))
            return true;
        found = true;
        data->clear();
        if (truncated)
            *truncated = false;
        QByteArray buf(kBlock, Qt::Uninitialized);
        for (;;) {
            const la_ssize_t n = archive_read_data(a, buf.data(), size_t(buf.size()));
            if (n == 0)
                break;
            if (n < 0) {
                readErr = errorOf(a);
                break;
            }
            const qint64 room = maxBytes - data->size();
            if (n > room) {
                data->append(buf.constData(), int(room));
                if (truncated)
                    *truncated = true;
                break;
            }
            data->append(buf.constData(), int(n));
        }
        return false; // found it, stop
    });
    if (!readErr.isEmpty()) {
        if (err)
            *err = readErr;
        return false;
    }
    if (ok && !found && err)
        *err = QCoreApplication::translate("ArchiveIO", "Eintrag %1 nicht gefunden").arg(path);
    return ok && found;
}

bool extract(const QString& file, const QByteArray& pass, const QStringList& paths,
             const QString& stripPrefix, const QString& destDir, bool overwrite,
             const Progress& progress, ExtractResult* result, QString* err)
{
    archive* disk = archive_write_disk_new();
    int flags = ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_SECURE_SYMLINKS | ARCHIVE_EXTRACT_SECURE_NODOTDOT;
    if (!overwrite)
        flags |= ARCHIVE_EXTRACT_NO_OVERWRITE;
    archive_write_disk_set_options(disk, flags);
    archive_write_disk_set_standard_lookup(disk);

    const qint64 total = QFileInfo(file).size();
    QString base = QDir(destDir).absolutePath();
    ExtractResult res;
    // as root: everything we create gets the owner of the nearest folder that
    // already exists (otherwise files in a user's folder would belong to root)
    QSet<QString> created;
    struct stat owner;
    QString existing = base;
    while (!QFileInfo::exists(existing) && existing != QLatin1String("/")) {
        created.insert(existing);
        existing = QFileInfo(existing).absolutePath();
    }
    // The user may have chosen a folder behind a link. libarchive refuses to
    // extract through links, so resolve the part that exists.
    const QString real = QFileInfo(existing).canonicalFilePath();
    if (!real.isEmpty() && real != existing) {
        QSet<QString> moved;
        for (const QString& c : created)
            moved.insert(real + c.mid(existing.size()));
        created = moved;
        base = real + base.mid(existing.size());
        existing = real;
    }
    const bool chownCreated = ::geteuid() == 0 && statOf(existing, &owner) && owner.st_uid != 0;
    QString failure;

    auto selected = [&](const QString& p) {
        if (paths.isEmpty())
            return true;
        for (const QString& s : paths)
            if (isUnder(p, s))
                return true;
        return false;
    };
    auto relative = [&](const QString& p) {
        if (!stripPrefix.isEmpty() && isUnder(p, stripPrefix))
            return p.mid(stripPrefix.size() + 1);
        return p;
    };
    auto safe = [](const QString& rel) {
        if (rel.isEmpty())
            return false;
        for (const QString& part : rel.split(QLatin1Char('/')))
            if (part == QLatin1String(".."))
                return false;
        return true;
    };

    // A file is written under a temporary name and renamed when it is complete:
    // a damaged archive or a cancel neither leaves half a file under the real
    // name nor costs the file that was there before.
    QString part;
    int partCounter = 0;
    const QString partName = QStringLiteral(".archivar-%1-%2").arg(::getpid()).arg(QDateTime::currentMSecsSinceEpoch());
    qint64 sinceCheck = 0;

    const bool ok = forEach(file, pass, nullptr, err, [&](archive* a, archive_entry* e, const QString& p, const QString& rawPath) {
        if (p.isEmpty() || !selected(p))
            return true;
        const QString rel = relative(p);
        if (!safe(rel)) {
            failure = QCoreApplication::translate("ArchiveIO", "Unsicherer Pfad im Archiv abgelehnt: %1").arg(rawPath);
            return false;
        }
        const QString target = base + QLatin1Char('/') + rel;
        const bool dir = isDirEntry(e, rawPath);
        struct stat there;
        const bool taken = !dir && ::lstat(QFile::encodeName(target).constData(), &there) == 0;
        if (taken && !overwrite) {
            ++res.skipped;
            return true;
        }
        if (taken && S_ISDIR(there.st_mode)) {
            failure = QCoreApplication::translate("ArchiveIO", "%1: Hier gibt es schon einen Ordner mit diesem Namen").arg(rel);
            return false;
        }
        const bool viaPart = !dir && archive_entry_filetype(e) == AE_IFREG && !archive_entry_hardlink(e);
        if (viaPart)
            part = QFileInfo(target).path() + QLatin1Char('/') + partName + QLatin1Char('-') + QString::number(++partCounter);
        archive_entry_update_pathname_utf8(e, (viaPart ? part : target).toUtf8().constData());
        if (const char* hl = archive_entry_hardlink_utf8(e)) {
            const QString t = normalise(QString::fromUtf8(hl));
            if (!selected(t) || !safe(relative(t))) {
                failure = QCoreApplication::translate("ArchiveIO", "Harter Link zeigt aus der Auswahl heraus: %1").arg(rawPath);
                return false;
            }
            archive_entry_update_hardlink_utf8(e, (base + QLatin1Char('/') + relative(t)).toUtf8().constData());
        }
        if (archive_write_header(disk, e) < ARCHIVE_WARN) {
            failure = QStringLiteral("%1: %2").arg(rel, errorOf(disk));
            return false;
        }
        // single compressed files (.gz, .xz) do not know their size
        if (!dir && (!archive_entry_size_is_set(e) || archive_entry_size(e) > 0)) {
            for (;;) {
                const void* block;
                size_t size;
                la_int64_t offset;
                const int r = archive_read_data_block(a, &block, &size, &offset);
                if (r == ARCHIVE_EOF)
                    break;
                if (r < ARCHIVE_WARN) {
                    failure = errorOf(a);
                    return false;
                }
                if (archive_write_data_block(disk, block, size, offset) < ARCHIVE_WARN) {
                    failure = QStringLiteral("%1: %2").arg(rel, errorOf(disk));
                    return false;
                }
                // an archive can unpack to far more than its size: stop before
                // the storage is full, which would hurt the whole phone
                sinceCheck += qint64(size);
                if (sinceCheck >= 16 * 1024 * 1024) {
                    sinceCheck = 0;
                    struct statvfs fs;
                    if (::statvfs(QFile::encodeName(existing).constData(), &fs) == 0 && fs.f_blocks > 0
                        && quint64(fs.f_bavail) * fs.f_frsize < 200ull * 1024 * 1024) {
                        failure = QCoreApplication::translate("ArchiveIO", "Der Speicher ist fast voll (weniger als 200 MB frei). Das Entpacken wurde angehalten.");
                        return false;
                    }
                }
                if (progress && !progress(archive_filter_bytes(a, -1), total)) {
                    failure = QCoreApplication::translate("ArchiveIO", "Abgebrochen");
                    return false;
                }
            }
        }
        if (archive_write_finish_entry(disk) < ARCHIVE_WARN) {
            failure = QStringLiteral("%1: %2").arg(rel, errorOf(disk));
            return false;
        }
        if (viaPart) {
            const QByteArray from = QFile::encodeName(part), to = QFile::encodeName(target);
            if ((overwrite ? ::rename(from.constData(), to.constData()) : renameNoReplace(from, to)) != 0) {
                failure = QStringLiteral("%1: %2").arg(rel, QString::fromLocal8Bit(strerror(errno)));
                return false;
            }
            part.clear();
        }
        if (!dir)
            ++res.written;
        if (chownCreated) {
            QString p = target;
            while (p.startsWith(base) && p != base && !created.contains(p)) {
                created.insert(p);
                p = QFileInfo(p).absolutePath();
            }
        }
        return true;
    });
    archive_write_close(disk); // sets folder times, so owners after this
    archive_write_free(disk);
    if (!part.isEmpty())
        ::unlink(QFile::encodeName(part).constData()); // the unfinished file
    if (chownCreated)
        for (const QString& p : created)
            giveTo(p, owner);
    if (result)
        *result = res;
    if (!failure.isEmpty()) {
        if (err)
            *err = failure;
        return false;
    }
    return ok;
}

bool canWrite(const Info& info, QString* why)
{
    QString reason;
    const int base = info.formatCode & ARCHIVE_FORMAT_BASE_MASK;
    if (info.raw)
        reason = QCoreApplication::translate("ArchiveIO", "Eine einzelne komprimierte Datei ist kein Archiv, das man ändern kann.");
    else if (info.encrypted)
        reason = QCoreApplication::translate("ArchiveIO", "Verschlüsselte Archive können nur gelesen werden.");
    else if (base != ARCHIVE_FORMAT_ZIP && base != ARCHIVE_FORMAT_7ZIP && base != ARCHIVE_FORMAT_TAR)
        reason = QCoreApplication::translate("ArchiveIO", "Das Format %1 kann nur gelesen werden.").arg(info.format);
    if (why)
        *why = reason;
    return reason.isEmpty();
}

bool rewrite(const QString& path, const QByteArray& pass, const Changes& changes,
             const Progress& progress, QString* err)
{
    // opened through a link: change the archive itself, do not replace the link
    const QString real = QFileInfo(path).canonicalFilePath();
    const QString file = real.isEmpty() ? path : real;
    QVector<Entry> entries;
    Info info;
    if (!list(file, pass, &entries, &info, err))
        return false;
    QString why;
    if (!canWrite(info, &why)) {
        if (err)
            *err = why;
        return false;
    }
    QVector<DiskItem> added;
    Skipped skipped;
    if (!changes.addSources.isEmpty() && !collect(changes.addSources, changes.addTarget, &added, &skipped, err))
        return false;
    QSet<QString> addedFiles, addedDirs;
    qint64 addedBytes = 0;
    for (const DiskItem& d : added) {
        (d.dir ? addedDirs : addedFiles).insert(d.arc);
        addedBytes += d.size;
    }

    QTemporaryFile tmp;
    if (!openTemp(tmp, file, err))
        return false;
    archive* w = archive_write_new();
    if (!setupWriterLike(w, info, err)) {
        archive_write_free(w);
        return false;
    }
    if (archive_write_open_filename(w, QFile::encodeName(tmp.fileName()).constData()) != ARCHIVE_OK) {
        if (err)
            *err = errorOf(w);
        archive_write_free(w);
        return false;
    }

    const qint64 total = QFileInfo(file).size() + addedBytes;
    qint64 done = 0;
    int written = 0;
    QString failure;
    QSet<QString> existingDirs;

    auto removed = [&](const QString& p) {
        for (const QString& r : changes.remove)
            if (isUnder(p, r))
                return true;
        return false;
    };
    auto renamed = [&](const QString& p) {
        for (auto it = changes.rename.constBegin(); it != changes.rename.constEnd(); ++it)
            if (isUnder(p, it.key()))
                return it.value() + p.mid(it.key().size());
        return p;
    };

    const bool ok = forEach(file, pass, nullptr, err, [&](archive* a, archive_entry* e, const QString& p, const QString& rawPath) {
        if (p.isEmpty() || removed(p))
            return true;
        const bool dir = isDirEntry(e, rawPath);
        if (!dir && addedFiles.contains(p))
            return true; // replaced by a file of the same name
        const QString np = renamed(p);
        if (dir) {
            if (existingDirs.contains(np))
                return true;
            existingDirs.insert(np);
        }
        if (np != p || rawPath != p + (dir ? QStringLiteral("/") : QString()))
            archive_entry_update_pathname_utf8(e, (np + (dir ? QStringLiteral("/") : QString())).toUtf8().constData());
        if (const char* hl = archive_entry_hardlink_utf8(e)) {
            const QString t = normalise(QString::fromUtf8(hl));
            if (removed(t)) {
                failure = QCoreApplication::translate("ArchiveIO", "%1 ist ein harter Link auf eine gelöschte Datei").arg(p);
                return false;
            }
            const QString nt = renamed(t);
            if (nt != t)
                archive_entry_update_hardlink_utf8(e, nt.toUtf8().constData());
        }
        if (archive_write_header(w, e) < ARCHIVE_WARN) {
            failure = QStringLiteral("%1: %2").arg(p, errorOf(w));
            return false;
        }
        if (!dir && !copyData(a, w, [&]() { return !progress || progress(archive_filter_bytes(a, -1), total); }, &failure))
            return false;
        ++written;
        return true;
    });

    if (ok && failure.isEmpty()) {
        for (const QString& f : changes.newFolders) {
            const QString p = normalise(f);
            if (p.isEmpty() || existingDirs.contains(p))
                continue;
            archive_entry* e = archive_entry_new();
            archive_entry_update_pathname_utf8(e, (p + QStringLiteral("/")).toUtf8().constData());
            archive_entry_set_filetype(e, AE_IFDIR);
            archive_entry_set_perm(e, 0755);
            archive_entry_set_mtime(e, QDateTime::currentMSecsSinceEpoch() / 1000, 0);
            archive_entry_set_size(e, 0);
            const int r = archive_write_header(w, e);
            archive_entry_free(e);
            if (r < ARCHIVE_WARN) {
                failure = QStringLiteral("%1: %2").arg(p, errorOf(w));
                break;
            }
            existingDirs.insert(p);
            ++written;
        }
    }
    if (ok && failure.isEmpty()) {
        done = QFileInfo(file).size();
        for (const DiskItem& d : added) {
            if (d.dir && existingDirs.contains(d.arc))
                continue;
            if (!writeDiskItem(w, d, &done, progress, total, &failure))
                break;
            if (d.dir)
                existingDirs.insert(d.arc);
            ++written;
        }
    }
    const int closed = archive_write_close(w);
    if (closed < ARCHIVE_WARN && failure.isEmpty())
        failure = errorOf(w);
    archive_write_free(w);
    if (!ok)
        return false;
    if (!failure.isEmpty()) {
        if (err)
            *err = failure;
        return false;
    }
    struct stat st;
    const bool haveStat = statOf(file, &st);
    if (!commit(tmp, file, pass, written, haveStat ? int(st.st_mode & 07777) : -1, haveStat ? &st : nullptr, true, err))
        return false;
    if (err)
        *err = skipped.text(); // a note, not an error
    return true;
}

bool create(const QString& dest, const QString& format, const QStringList& sources,
            const QByteArray& zipPassword, const Progress& progress, QString* err)
{
    QVector<DiskItem> items;
    Skipped skipped;
    if (!collect(sources, QString(), &items, &skipped, err))
        return false;
    qint64 total = 0;
    for (const DiskItem& d : items)
        total += d.size;

    QTemporaryFile tmp;
    if (!openTemp(tmp, dest, err))
        return false;
    archive* w = archive_write_new();
    if (!setupWriter(w, format, err)) {
        archive_write_free(w);
        return false;
    }
    if (!zipPassword.isEmpty()) {
        if (format != QLatin1String("zip")
            || archive_write_set_options(w, "zip:encryption=aes256") < ARCHIVE_WARN
            || archive_write_set_passphrase(w, zipPassword.constData()) < ARCHIVE_WARN) {
            if (err)
                *err = QCoreApplication::translate("ArchiveIO", "Verschlüsselung wird hier nicht unterstützt: %1").arg(errorOf(w));
            archive_write_free(w);
            return false;
        }
    }
    if (archive_write_open_filename(w, QFile::encodeName(tmp.fileName()).constData()) != ARCHIVE_OK) {
        if (err)
            *err = errorOf(w);
        archive_write_free(w);
        return false;
    }
    qint64 done = 0;
    QString failure;
    for (const DiskItem& d : items) {
        if (!writeDiskItem(w, d, &done, progress, total, &failure))
            break;
    }
    const int closed = archive_write_close(w);
    if (closed < ARCHIVE_WARN && failure.isEmpty())
        failure = errorOf(w);
    archive_write_free(w);
    if (!failure.isEmpty()) {
        if (err)
            *err = failure;
        return false;
    }
    struct stat folder;
    const bool haveFolder = statOf(QFileInfo(dest).absolutePath(), &folder);
    if (!commit(tmp, dest, zipPassword, items.size(), 0644, haveFolder ? &folder : nullptr, false, err))
        return false;
    if (err)
        *err = skipped.text(); // a note, not an error
    return true;
}

} // namespace ArchiveIO
