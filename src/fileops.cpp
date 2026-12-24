#include "fileops.h"
#include <QCoreApplication>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QPair>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {

using ArchiveIO::Progress;

struct Item {
    QByteArray rel; // "" = the file or folder itself, else "/sub/name"
    struct stat st;
};
using Known = QHash<QPair<quint64, quint64>, struct stat>; // device, inode

struct Fd {
    int fd;
    explicit Fd(int f) : fd(f) {}
    ~Fd() { if (fd >= 0) ::close(fd); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
};

QString sysErr() { return QString::fromLocal8Bit(strerror(errno)); }
QString show(const QByteArray& p) { return QFile::decodeName(p); }

bool fail(QString* err, const QString& msg)
{
    if (err)
        *err = msg;
    return false;
}

bool isDots(const char* n) { return !strcmp(n, ".") || !strcmp(n, ".."); }

// Absolute path with a resolved folder part; the last part may itself be a link
QString resolved(const QString& path)
{
    const QFileInfo fi(QDir::cleanPath(path));
    const QString folder = QFileInfo(fi.absolutePath()).canonicalFilePath();
    if (folder.isEmpty() || fi.fileName().isEmpty())
        return QString();
    return folder == QLatin1String("/") ? folder + fi.fileName() : folder + QLatin1Char('/') + fi.fileName();
}

// Everything at and below root, folders before their contents. A folder that
// cannot be read is an error, so nothing is left out silently.
bool scan(const QByteArray& root, const QByteArray& rel, QVector<Item>* out, const Progress& progress, QString* err)
{
    if (progress && !progress(-1, -1))
        return fail(err, QCoreApplication::translate("FileOps", "Abgebrochen"));
    Item it;
    it.rel = rel;
    const QByteArray p = root + rel;
    if (::lstat(p.constData(), &it.st) != 0)
        return fail(err, QStringLiteral("%1: %2").arg(show(p), sysErr()));
    out->append(it);
    if (!S_ISDIR(it.st.st_mode))
        return true;
    DIR* d = ::opendir(p.constData());
    if (!d)
        return fail(err, QCoreApplication::translate("FileOps", "Ordner %1 kann nicht gelesen werden: %2").arg(show(p), sysErr()));
    QVector<QByteArray> names;
    errno = 0;
    while (dirent* e = ::readdir(d)) {
        if (!isDots(e->d_name))
            names << QByteArray(e->d_name);
        errno = 0;
    }
    const int readErr = errno;
    ::closedir(d);
    if (readErr != 0) {
        errno = readErr;
        return fail(err, QCoreApplication::translate("FileOps", "Ordner %1 kann nicht gelesen werden: %2").arg(show(p), sysErr()));
    }
    for (const QByteArray& n : names)
        if (!scan(root, rel + '/' + n, out, progress, err))
            return false;
    return true;
}

bool sameFile(const struct stat& a, const struct stat& b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_mode == b.st_mode
           && (S_ISDIR(a.st_mode) || (a.st_size == b.st_size && a.st_mtim.tv_sec == b.st_mtim.tv_sec
                                      && a.st_mtim.tv_nsec == b.st_mtim.tv_nsec));
}

// Deletes name in the folder parentFd. Works on open folders without following
// links, so nobody can redirect it by swapping a folder for a link. With known,
// only what is in there and unchanged is deleted. Returns false at the first
// problem; *removed counts what is gone.
bool removeAt(int parentFd, const QByteArray& name, const QByteArray& shown, dev_t dev, const Known* known,
              qint64* removed, qint64 total, const Progress& progress, QString* err)
{
    struct stat st;
    if (::fstatat(parentFd, name.constData(), &st, AT_SYMLINK_NOFOLLOW) != 0)
        return fail(err, QStringLiteral("%1: %2").arg(show(shown), sysErr()));
    if (known) {
        const auto it = known->constFind(qMakePair(quint64(st.st_dev), quint64(st.st_ino)));
        if (it == known->constEnd() || !sameFile(it.value(), st))
            return fail(err, QCoreApplication::translate("FileOps", "%1 wurde inzwischen geändert").arg(show(shown)));
    }
    if (S_ISDIR(st.st_mode)) {
        if (st.st_dev != dev)
            return fail(err, QCoreApplication::translate("FileOps", "%1 ist ein eingehängtes Laufwerk").arg(show(shown)));
        const int fd = ::openat(parentFd, name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        struct stat opened;
        if (fd < 0)
            return fail(err, QStringLiteral("%1: %2").arg(show(shown), sysErr()));
        if (::fstat(fd, &opened) != 0 || opened.st_ino != st.st_ino || opened.st_dev != st.st_dev) {
            ::close(fd);
            return fail(err, QCoreApplication::translate("FileOps", "%1 wurde inzwischen geändert").arg(show(shown)));
        }
        DIR* d = ::fdopendir(fd);
        if (!d) {
            ::close(fd);
            return fail(err, QStringLiteral("%1: %2").arg(show(shown), sysErr()));
        }
        QVector<QByteArray> names;
        while (dirent* e = ::readdir(d))
            if (!isDots(e->d_name))
                names << QByteArray(e->d_name);
        bool ok = true;
        for (const QByteArray& n : names) {
            ok = removeAt(::dirfd(d), n, shown + '/' + n, dev, known, removed, total, progress, err);
            if (!ok)
                break;
        }
        ::closedir(d);
        if (!ok)
            return false;
    }
    if (progress && !progress(*removed, total))
        return fail(err, QCoreApplication::translate("FileOps", "Abgebrochen"));
    if (::unlinkat(parentFd, name.constData(), S_ISDIR(st.st_mode) ? AT_REMOVEDIR : 0) != 0)
        return fail(err, QStringLiteral("%1: %2").arg(show(shown), sysErr()));
    ++*removed;
    return true;
}

bool removeTree(const QByteArray& path, const Known* known, qint64* removed, qint64 total,
                const Progress& progress, QString* err)
{
    const int slash = path.lastIndexOf('/');
    const QByteArray parent = slash > 0 ? path.left(slash) : QByteArray("/");
    const QByteArray name = path.mid(slash + 1);
    const Fd dir(::open(parent.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    struct stat st;
    if (dir.fd < 0 || ::fstatat(dir.fd, name.constData(), &st, AT_SYMLINK_NOFOLLOW) != 0)
        return fail(err, QStringLiteral("%1: %2").arg(show(path), sysErr()));
    return removeAt(dir.fd, name, path, st.st_dev, known, removed, total, progress, err);
}

bool writeAll(int fd, const char* p, ssize_t n)
{
    while (n > 0) {
        const ssize_t w = ::write(fd, p, size_t(n));
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        p += w;
        n -= w;
    }
    return true;
}

ssize_t readFull(int fd, char* p, size_t want)
{
    size_t got = 0;
    while (got < want) {
        const ssize_t n = ::read(fd, p + got, want - got);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            break;
        got += size_t(n);
    }
    return ssize_t(got);
}

const size_t kBlock = 1 << 20;

struct Counter {
    const Progress& progress;
    qint64 done;
    qint64 total;
    bool add(qint64 n)
    {
        done += n;
        return !progress || progress(done, total);
    }
};

bool syncFd(int fd) // some file systems have no fsync
{
    return ::fsync(fd) == 0 || errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP;
}

bool copyFile(const QByteArray& from, const QByteArray& to, const struct stat& st, bool sync, Counter& c, QString* err)
{
    const Fd in(::open(from.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    struct stat before;
    if (in.fd < 0 || ::fstat(in.fd, &before) != 0)
        return fail(err, QCoreApplication::translate("FileOps", "%1 kann nicht gelesen werden: %2").arg(show(from), sysErr()));
    if (!sameFile(st, before))
        return fail(err, QCoreApplication::translate("FileOps", "%1 wurde während des Kopierens geändert").arg(show(from)));
    Fd out(::open(to.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (out.fd < 0)
        return fail(err, QCoreApplication::translate("FileOps", "%1 kann nicht geschrieben werden: %2").arg(show(to), sysErr()));
    QByteArray buf(int(kBlock), Qt::Uninitialized);
    qint64 copied = 0;
    for (;;) {
        const ssize_t n = readFull(in.fd, buf.data(), kBlock);
        if (n < 0)
            return fail(err, QCoreApplication::translate("FileOps", "%1 kann nicht gelesen werden: %2").arg(show(from), sysErr()));
        if (n == 0)
            break;
        if (!writeAll(out.fd, buf.constData(), n))
            return fail(err, QCoreApplication::translate("FileOps", "Schreiben fehlgeschlagen: %1").arg(sysErr()));
        copied += n;
        if (!c.add(n))
            return fail(err, QCoreApplication::translate("FileOps", "Abgebrochen"));
    }
    struct stat after;
    if (::fstat(in.fd, &after) != 0 || !sameFile(before, after) || copied != qint64(st.st_size))
        return fail(err, QCoreApplication::translate("FileOps", "%1 wurde während des Kopierens geändert").arg(show(from)));
    if (sync && !syncFd(out.fd))
        return fail(err, QCoreApplication::translate("FileOps", "Schreiben fehlgeschlagen: %1").arg(sysErr()));
    const int fd = out.fd;
    out.fd = -1;
    if (::close(fd) != 0) // network file systems report write errors here
        return fail(err, QCoreApplication::translate("FileOps", "Schreiben fehlgeschlagen: %1").arg(sysErr()));
    return true;
}

QByteArray linkTarget(const QByteArray& p)
{
    QByteArray buf(4096, '\0');
    const ssize_t n = ::readlink(p.constData(), buf.data(), size_t(buf.size()));
    return n < 0 || n >= buf.size() ? QByteArray() : buf.left(int(n));
}

// Owner, permissions and times. Not every file system has them, so problems
// are not errors. Set-uid bits only survive a move that kept the owner.
void applyMeta(const QByteArray& p, const struct stat& st, bool move, const struct stat& destDir)
{
    bool ownerKept = st.st_uid == ::geteuid();
    if (::geteuid() == 0) {
        const uid_t uid = move ? st.st_uid : destDir.st_uid;
        const gid_t gid = move ? st.st_gid : destDir.st_gid;
        ownerKept = ::lchown(p.constData(), uid, gid) == 0 && move;
    }
    if (!S_ISLNK(st.st_mode)) {
        const mode_t mode = st.st_mode & (move && ownerKept ? 07777 : 0777);
        if (::chmod(p.constData(), mode) != 0) {
            // e.g. a FAT card
        }
    }
    const struct timespec t[2] = { st.st_atim, st.st_mtim };
    if (::utimensat(AT_FDCWD, p.constData(), t, AT_SYMLINK_NOFOLLOW) != 0) {
        // the copy just gets today's date
    }
}

bool sameContent(const QByteArray& a, const QByteArray& b, Counter& c, QString* err)
{
    const Fd fa(::open(a.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    const Fd fb(::open(b.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    if (fa.fd < 0 || fb.fd < 0)
        return fail(err, QCoreApplication::translate("FileOps", "Die Kopie kann nicht geprüft werden: %1").arg(sysErr()));
    // read the copy from the storage, not from memory
    ::posix_fadvise(fb.fd, 0, 0, POSIX_FADV_DONTNEED);
    QByteArray ba(int(kBlock), Qt::Uninitialized), bb(int(kBlock), Qt::Uninitialized);
    for (;;) {
        const ssize_t na = readFull(fa.fd, ba.data(), kBlock);
        const ssize_t nb = readFull(fb.fd, bb.data(), kBlock);
        if (na < 0 || nb < 0)
            return fail(err, QCoreApplication::translate("FileOps", "Die Kopie kann nicht geprüft werden: %1").arg(sysErr()));
        if (na != nb || memcmp(ba.constData(), bb.constData(), size_t(na)) != 0)
            return fail(err, QCoreApplication::translate("FileOps", "Die Kopie von %1 stimmt nicht mit dem Original überein").arg(show(a)));
        if (na == 0)
            return true;
        if (!c.add(na))
            return fail(err, QCoreApplication::translate("FileOps", "Abgebrochen"));
    }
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
    // file systems without it (some FUSE ones)
    struct stat st;
    if (::lstat(to.constData(), &st) == 0) {
        errno = EEXIST;
        return -1;
    }
    if (errno != ENOENT)
        return -1;
    return ::rename(from.constData(), to.constData());
}

// "a.tar.gz", 2 -> "a (2).tar.gz"
QString numbered(const QString& name, int n, bool dir)
{
    if (n < 2)
        return name;
    int dot = dir ? -1 : name.lastIndexOf(QLatin1Char('.'));
    if (dot > 4 && name.mid(dot - 4, 4).compare(QLatin1String(".tar"), Qt::CaseInsensitive) == 0)
        dot -= 4;
    const QString num = QStringLiteral(" (%1)").arg(n);
    return dot > 0 ? name.left(dot) + num + name.mid(dot) : name + num;
}

// Renames from to the first free name in destDir
bool place(const QByteArray& from, const QString& destDir, const QString& name, bool dir, QString* target, int* error)
{
    const QString base = destDir.endsWith(QLatin1Char('/')) ? destDir : destDir + QLatin1Char('/');
    for (int n = 1; n < 10000; ++n) {
        const QString to = base + numbered(name, n, dir);
        if (renameNoReplace(from, QFile::encodeName(to)) == 0) {
            *target = to;
            return true;
        }
        *error = errno;
        if (errno != EEXIST)
            return false;
    }
    return false;
}

} // namespace

namespace FileOps {

QString blocked(const QString& path)
{
    const QString p = resolved(path);
    if (p.isEmpty() || p.count(QLatin1Char('/')) < 2)
        return QCoreApplication::translate("FileOps", "Systemordner können nicht verschoben oder gelöscht werden.");
    if (p.startsWith(QLatin1String("/home/")) && p.count(QLatin1Char('/')) == 2)
        return QCoreApplication::translate("FileOps", "Der persönliche Ordner kann nicht verschoben oder gelöscht werden.");
    QFile f(QStringLiteral("/proc/self/mountinfo"));
    if (!f.open(QIODevice::ReadOnly))
        return QCoreApplication::translate("FileOps", "Die eingehängten Laufwerke können nicht geprüft werden.");
    const QByteArray own = QFile::encodeName(p);
    for (const QByteArray& line : f.readAll().split('\n')) {
        const QByteArray raw = line.split(' ').value(4);
        QByteArray mount; // blanks and the like are written as \040
        for (int i = 0; i < raw.size(); ++i) {
            if (raw.at(i) == '\\' && i + 3 < raw.size()) {
                mount += char(raw.mid(i + 1, 3).toInt(nullptr, 8));
                i += 3;
            } else {
                mount += raw.at(i);
            }
        }
        if (mount == own || mount.startsWith(own + '/'))
            return QCoreApplication::translate("FileOps", "Hier ist ein Laufwerk eingehängt (%1). Es muss zuerst getrennt werden.").arg(show(mount));
    }
    return QString();
}

bool transfer(const QString& src, const QString& destDir, bool move, const Progress& progress, QString* target, QString* err)
{
    const QString from = resolved(src);
    const QString to = QFileInfo(destDir).canonicalFilePath();
    const QByteArray root = QFile::encodeName(from);
    const QByteArray toBytes = QFile::encodeName(to);
    struct stat st, destSt;
    if (from.isEmpty() || ::lstat(root.constData(), &st) != 0)
        return fail(err, QCoreApplication::translate("FileOps", "%1 gibt es nicht mehr.").arg(src));
    if (to.isEmpty() || ::stat(toBytes.constData(), &destSt) != 0 || !S_ISDIR(destSt.st_mode))
        return fail(err, QCoreApplication::translate("FileOps", "Den Zielordner %1 gibt es nicht.").arg(destDir));
    const bool dir = S_ISDIR(st.st_mode);
    const QString name = QFileInfo(from).fileName();
    QString placed;
    if (dir && (to == from || to.startsWith(from + QLatin1Char('/'))))
        return fail(err, QCoreApplication::translate("FileOps", "Ein Ordner kann nicht in sich selbst kopiert oder verschoben werden."));
    if (move) {
        if (QFileInfo(from).absolutePath() == to)
            return fail(err, QCoreApplication::translate("FileOps", "„%1“ liegt schon in diesem Ordner.").arg(name));
        const QString why = blocked(from);
        if (!why.isEmpty())
            return fail(err, why);
        // on the same storage: one atomic step
        int error = 0;
        if (place(root, to, name, dir, &placed, &error)) {
            if (target)
                *target = placed;
            return true;
        }
        if (error != EXDEV) {
            errno = error;
            return fail(err, QCoreApplication::translate("FileOps", "„%1“ kann nicht verschoben werden: %2").arg(name, sysErr()));
        }
        if (::access(QFile::encodeName(QFileInfo(from).absolutePath()).constData(), W_OK) != 0)
            return fail(err, QCoreApplication::translate("FileOps", "„%1“ kann nicht verschoben werden, weil das Original nicht gelöscht werden darf.").arg(name));
    }

    QVector<Item> items;
    if (!scan(root, QByteArray(), &items, progress, err))
        return false;
    qint64 bytes = 0;
    for (const Item& it : items) {
        if (S_ISREG(it.st.st_mode))
            bytes += it.st.st_size;
        else if (!S_ISDIR(it.st.st_mode) && !S_ISLNK(it.st.st_mode))
            return fail(err, QCoreApplication::translate("FileOps", "%1 ist keine gewöhnliche Datei und kann nicht kopiert werden.").arg(show(root + it.rel)));
    }
    struct statvfs vfs;
    if (::statvfs(toBytes.constData(), &vfs) == 0 && vfs.f_blocks > 0
        && quint64(bytes) > quint64(vfs.f_bavail) * quint64(vfs.f_frsize))
        return fail(err, QCoreApplication::translate("FileOps", "Am Ziel ist nicht genug Platz."));

    // everything goes into a temporary folder in the destination first
    QByteArray tmp = (toBytes == "/" ? QByteArray() : toBytes) + "/.archivar-XXXXXX";
    if (!::mkdtemp(tmp.data()))
        return fail(err, QCoreApplication::translate("FileOps", "In den Ordner %1 kann nicht geschrieben werden: %2").arg(to, sysErr()));
    const QByteArray copy = tmp + "/copy";
    Counter c { progress, 0, qMax<qint64>(1, move ? 2 * bytes : bytes) };
    auto work = [&]() -> bool {
        for (const Item& it : items) {
            const QByteArray a = root + it.rel, b = copy + it.rel;
            if (S_ISDIR(it.st.st_mode)) {
                if (::mkdir(b.constData(), 0700) != 0)
                    return fail(err, QCoreApplication::translate("FileOps", "Ordner kann nicht angelegt werden: %1").arg(sysErr()));
            } else if (S_ISLNK(it.st.st_mode)) {
                const QByteArray l = linkTarget(a);
                if (l.isEmpty() || ::symlink(l.constData(), b.constData()) != 0)
                    return fail(err, QCoreApplication::translate("FileOps", "Die Verknüpfung %1 kann am Ziel nicht angelegt werden: %2").arg(show(a), sysErr()));
            } else if (!copyFile(a, b, it.st, move, c, err)) {
                return false;
            }
        }
        if (move) {
            for (const Item& it : items) {
                const QByteArray a = root + it.rel, b = copy + it.rel;
                if (S_ISREG(it.st.st_mode) && !sameContent(a, b, c, err))
                    return false;
                if (S_ISLNK(it.st.st_mode) && linkTarget(a) != linkTarget(b))
                    return fail(err, QCoreApplication::translate("FileOps", "Die Kopie von %1 stimmt nicht mit dem Original überein").arg(show(a)));
            }
        }
        // contents first: a folder may become read-only, and its date changes
        // with them. The top folder follows last, read-only it could not be renamed.
        for (int i = items.size() - 1; i >= (dir ? 1 : 0); --i)
            applyMeta(copy + items.at(i).rel, items.at(i).st, move, destSt);
        const Fd d(::open(toBytes.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        if (d.fd < 0 || (::syncfs(d.fd) != 0 && errno != EINVAL && errno != ENOSYS && errno != EOPNOTSUPP))
            return fail(err, QCoreApplication::translate("FileOps", "Schreiben fehlgeschlagen: %1").arg(sysErr()));
        int error = 0;
        if (!place(copy, to, name, dir, &placed, &error)) {
            errno = error;
            return fail(err, QCoreApplication::translate("FileOps", "Die Kopie kann nicht an ihren Platz gebracht werden: %1").arg(sysErr()));
        }
        if (dir)
            applyMeta(QFile::encodeName(placed), st, move, destSt);
        if (target)
            *target = placed;
        return true;
    };
    const bool ok = work();
    if (!ok) {
        // read-only folders in an unfinished copy must not stop the clean-up
        for (const Item& it : items)
            if (S_ISDIR(it.st.st_mode) && ::chmod((copy + it.rel).constData(), 0700) != 0)
                break; // not copied yet, nor is anything after it
    }
    qint64 n = 0;
    removeTree(tmp, nullptr, &n, 1, nullptr, nullptr);
    if (!ok || !move)
        return ok;

    // the checked copy is in place: now the original, but only what was copied
    {
        const Fd d(::open(toBytes.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        if (d.fd < 0 || !syncFd(d.fd))
            return fail(err, QCoreApplication::translate("FileOps", "„%1“ wurde kopiert, aber das Ziel meldet einen Fehler. Das Original bleibt erhalten.").arg(name));
    }
    Known known;
    for (const Item& it : items)
        known.insert(qMakePair(quint64(it.st.st_dev), quint64(it.st.st_ino)), it.st);
    QString why;
    n = 0;
    if (!removeTree(root, &known, &n, items.size(), nullptr, &why))
        return fail(err, QCoreApplication::translate("FileOps", "„%1“ wurde vollständig kopiert, aber das Original konnte nicht ganz gelöscht werden: %2").arg(name, why));
    return true;
}

bool remove(const QString& path, const Progress& progress, QString* err)
{
    const QString why = blocked(path);
    if (!why.isEmpty())
        return fail(err, why);
    const QByteArray root = QFile::encodeName(resolved(path));
    // finds unreadable folders before anything is deleted
    QVector<Item> items;
    if (!scan(root, QByteArray(), &items, progress, err))
        return false;
    qint64 removed = 0;
    QString e;
    if (removeTree(root, nullptr, &removed, items.size(), progress, &e))
        return true;
    if (removed > 0)
        e += QCoreApplication::translate("FileOps", " (%1 von %2 Einträgen sind schon gelöscht)").arg(removed).arg(items.size());
    return fail(err, e);
}

} // namespace FileOps
