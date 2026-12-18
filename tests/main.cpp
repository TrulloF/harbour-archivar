// Runs the archive functions on real files: archivar-test <workdir>
#include "../src/archiveio.h"
#include "../src/locale.h"
#include "../src/backend.h"
#include "../src/fileops.h"
#include <QDateTime>
#include <sys/stat.h>
#include "../src/rootmode.h"
#include <QThread>
#include <pty.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <csignal>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QCryptographicHash>
#include <QDirIterator>
#include <cstdio>
#include <clocale>
#include <cstring>
#include <langinfo.h>
#include <archive.h>
#include <archive_entry.h>

using namespace ArchiveIO;
static int failures = 0;
static void check(bool ok, const QString& what, const QString& err = QString())
{
    printf("%s %s%s\n", ok ? "OK  " : "FAIL", qPrintable(what), err.isEmpty() ? "" : qPrintable(" (" + err + ")"));
    if (!ok) ++failures;
}
static void write(const QString& p, const QByteArray& d) { QDir().mkpath(QFileInfo(p).absolutePath()); QFile f(p); f.open(QIODevice::WriteOnly); f.write(d); }
static QByteArray read(const QString& p) { QFile f(p); f.open(QIODevice::ReadOnly); return f.readAll(); }
static QStringList paths(const QVector<Entry>& es, bool withImplicit = true) { QStringList l; for (auto& e : es) if (withImplicit || !e.implicitDir) l << e.path + (e.dir ? "/" : ""); l.sort(); return l; }

static void runSuite(Backend* B, const QString& w, const QByteArray& big)
{
    const QStringList formats = { "zip", "7z", "tar.gz", "tar.xz", "tar.bz2", "tar.zst", "tar" };
    for (const QString& fmt : formats) {
        printf("== %s\n", qPrintable(fmt));
        const QString a = w + "/test." + fmt;
        QString err;
        bool ok = B->create(a, fmt, { w + "/src/Ordner A", w + "/src/big.bin", w + "/src/leer" }, QByteArray(), nullptr, &err);
        check(ok, "create", err);
        QVector<Entry> es; Info info;
        ok = B->list(a, QByteArray(), &es, &info, &err);
        check(ok && es.size() == 6, QString("list %1 entries, format %2 %3").arg(es.size()).arg(info.format, info.filters.join(",")), err);
        check(canWrite(info, &err), "writable", err);
        QByteArray d; bool tr;
        ok = B->readEntry(a, QByteArray(), "Ordner A/Text äöü.txt", 1 << 20, &d, &tr, &err);
        check(ok && d == "Grüße aus dem Archiv\n", "readEntry umlaut", err);
        ok = B->readEntry(a, QByteArray(), "big.bin", 1 << 30, &d, &tr, &err);
        check(ok && d == big, "readEntry big.bin identical", err);
        // rewrite: remove, rename, new folder, add with replacement
        Changes c;
        c.remove << "leer";
        c.rename.insert("Ordner A/Unter", "Ordner A/Umbenannt");
        c.newFolders << "Neu leer";
        c.addSources << w + "/add/neu.txt" << w + "/add/Ordner A";
        ok = B->rewrite(a, QByteArray(), c, nullptr, &err);
        check(ok, "rewrite", err);
        ok = B->list(a, QByteArray(), &es, &info, &err);
        const QStringList got = paths(es, false);
        const QStringList want = QStringList{ "Neu leer/", "Ordner A/", "Ordner A/Text äöü.txt", "Ordner A/Umbenannt/", "Ordner A/Umbenannt/tief.md", "big.bin", "neu.txt" };
        check(ok && got == want, "contents after rewrite", got.join(" | "));
        ok = B->readEntry(a, QByteArray(), "Ordner A/Text äöü.txt", 1 << 20, &d, &tr, &err);
        check(ok && d == "ersetzt\n", "replaced file content", err);
        ok = B->readEntry(a, QByteArray(), "big.bin", 1 << 30, &d, &tr, &err);
        check(ok && d == big, "big.bin still identical after rewrite", err);
        // extract all and a subfolder
        ExtractResult r;
        ok = B->extract(a, QByteArray(), {}, QString(), w + "/out-" + fmt, false, nullptr, &r, &err);
        check(ok && read(w + "/out-" + fmt + "/big.bin") == big && QFileInfo(w + "/out-" + fmt + "/Neu leer").isDir(), QString("extract all (%1 files)").arg(r.written), err);
        ok = B->extract(a, QByteArray(), {}, QString(), w + "/out-" + fmt, false, nullptr, &r, &err);
        check(ok && r.written == 0 && r.skipped == 4, QString("extract again keeps existing (skipped %1)").arg(r.skipped), err);
        ok = B->extract(a, QByteArray(), { "Ordner A/Umbenannt" }, "Ordner A", w + "/sub-" + fmt, false, nullptr, &r, &err);
        check(ok && read(w + "/sub-" + fmt + "/Umbenannt/tief.md") == "# tief\n", "extract subfolder with strip", err);
    }

    printf("== zip with password\n");
    QString err;
    const QString z = w + "/secret.zip";
    check(B->create(z, "zip", { w + "/src/Ordner A" }, "geheim", nullptr, &err), "create encrypted zip", err);
    QVector<Entry> es; Info info;
    check(B->list(z, QByteArray(), &es, &info, &err) && info.encrypted, "list without password, marked encrypted", err);
    QByteArray d; bool tr;
    bool ok = B->readEntry(z, QByteArray(), "Ordner A/Unter/tief.md", 100, &d, &tr, &err);
    check(!ok && needsPassword(err), "read without password asks for one", err);
    ok = B->readEntry(z, "falsch", "Ordner A/Unter/tief.md", 100, &d, &tr, &err);
    check(!ok && needsPassword(err), "wrong password refused", err);
    ok = B->readEntry(z, "geheim", "Ordner A/Unter/tief.md", 100, &d, &tr, &err);
    check(ok && d == "# tief\n", "right password reads", err);
    check(!canWrite(info, &err), "encrypted is read only", err);

    printf("== safety\n");
    // a failing rewrite must leave the original untouched
    const QString t = w + "/test.zip";
    const QByteArray before = read(t);
    Changes c; c.addSources << w + "/gibt-es-nicht";
    ok = B->rewrite(t, QByteArray(), c, nullptr, &err);
    check(!ok && read(t) == before, "failed rewrite leaves original", err);
    // cancel half way
    c = Changes(); c.remove << "neu.txt";
    ok = B->rewrite(t, QByteArray(), c, [](qint64 done, qint64) { return done < 1000; }, &err);
    // (through the helper a short job may finish before the cancel arrives)
    check(ok ? dynamic_cast<LocalBackend*>(B) == nullptr : read(t) == before, "cancelled rewrite leaves original", err);
    QStringList leftovers = QDir(w).entryList(QStringList() << ".*archivar-*", QDir::Files | QDir::Hidden);
    check(leftovers.isEmpty(), "no temporary files left", leftovers.join(","));
    // path traversal: a tar with "../evil.txt", written with libarchive directly
    {
        archive* t = archive_write_new();
        archive_write_set_format_pax_restricted(t);
        archive_write_open_filename(t, qPrintable(w + "/trav.tar"));
        archive_entry* e = archive_entry_new();
        archive_entry_set_pathname(e, "../evil.txt");
        archive_entry_set_filetype(e, AE_IFREG);
        archive_entry_set_perm(e, 0644);
        archive_entry_set_size(e, 4);
        archive_write_header(t, e);
        archive_write_data(t, "evil", 4);
        archive_entry_free(e);
        archive_write_close(t);
        archive_write_free(t);
        ExtractResult r;
        err.clear();
        ok = B->extract(w + "/trav.tar", QByteArray(), {}, QString(), w + "/travout/x", false, nullptr, &r, &err);
        check(!ok && !QFileInfo::exists(w + "/travout/evil.txt"), "../ path refused", err);
    }
    // raw gzip file
    write(w + "/note.txt", "nur eine Datei\n");
    system(qPrintable("gzip -kf '" + w + "/note.txt'"));
    ok = B->list(w + "/note.txt.gz", QByteArray(), &es, &info, &err);
    check(ok && es.size() == 1 && es[0].path == "note.txt" && info.raw, "single .gz file", err);
    ok = B->readEntry(w + "/note.txt.gz", QByteArray(), "note.txt", 100, &d, &tr, &err);
    check(ok && d == "nur eine Datei\n", "read .gz content", err);
}

static QStringList tree(const QString& root)
{
    QStringList l;
    QDirIterator it(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo fi(it.next());
        l << fi.filePath().mid(root.size()) + (fi.isSymLink() ? "@" : fi.isDir() ? "/" : "");
    }
    l.sort();
    return l;
}

static void link(const QString& target, const QString& at)
{
    check(symlink(QFile::encodeName(target).constData(), QFile::encodeName(at).constData()) == 0, "link created");
}

// copy, move, delete; other is a folder on a different file system
static void runFileOps(Backend* B, const QString& w, const QString& other, const QByteArray& big)
{
    printf("== file operations\n");
    const QString s = w + "/fo", d = w + "/fo-ziel";
    QDir().mkpath(d);
    QDir(other).removeRecursively();
    QDir().mkpath(other);
    auto fill = [&]() {
        QDir(s).removeRecursively();
        write(s + "/Ordner ä/big.bin", big);
        write(s + "/Ordner ä/Unter/.versteckt", "x\n");
        QDir().mkpath(s + "/Ordner ä/leer");
        link("/nirgendwo", s + "/Ordner ä/link");
        write(s + "/a.tar.gz", "archiv\n");
        chmod(QFile::encodeName(s + "/a.tar.gz").constData(), 0640);
        write(s + "/bleibt.txt", "bleibt\n");
        link(s + "/bleibt.txt", s + "/Ordner ä/ziel-link");
    };
    fill();
    const QStringList want = tree(s + "/Ordner ä");
    check(want == QStringList({ "/Unter/", "/Unter/.versteckt", "/big.bin", "/leer/", "/link@", "/ziel-link@" }), "sample tree", want.join(" | "));
    const QDateTime when = QFileInfo(s + "/a.tar.gz").lastModified();
    QString t, err;
    bool ok = B->transfer(s + "/a.tar.gz", d, false, nullptr, &t, &err);
    check(ok && t == d + "/a.tar.gz" && read(t) == "archiv\n" && QFile::exists(s + "/a.tar.gz"), "copy file", err);
    check(QFileInfo(t).permissions() == QFileInfo(s + "/a.tar.gz").permissions()
          && QFileInfo(t).lastModified() == when, "copy keeps permissions and date");
    write(d + "/a.tar.gz", "anderes\n");
    ok = B->transfer(s + "/a.tar.gz", d, false, nullptr, &t, &err);
    check(ok && t == d + "/a (2).tar.gz" && read(d + "/a.tar.gz") == "anderes\n" && read(t) == "archiv\n", "taken name gets a number, nothing overwritten", t + " " + err);
    ok = B->transfer(s + "/a.tar.gz", s, false, nullptr, &t, &err);
    check(ok && t == s + "/a (2).tar.gz", "copy in the same folder", t + " " + err);
    QFile::remove(s + "/a (2).tar.gz");
    ok = B->transfer(s + "/Ordner ä", d, false, nullptr, &t, &err);
    check(ok && tree(t) == want && read(t + "/big.bin") == big && tree(s + "/Ordner ä") == want, "copy folder", err);
    ok = B->transfer(s + "/Ordner ä", s + "/Ordner ä/Unter", false, nullptr, &t, &err);
    check(!ok && tree(s + "/Ordner ä") == want, "copy into itself refused", err);
    ok = B->transfer(s + "/Ordner ä", s + "/Ordner ä/Unter", true, nullptr, &t, &err);
    check(!ok && tree(s + "/Ordner ä") == want, "move into itself refused", err);
    ok = B->transfer(s + "/a.tar.gz", s, true, nullptr, &t, &err);
    check(!ok && QFile::exists(s + "/a.tar.gz"), "move to the same folder refused", err);
    ok = B->transfer(s + "/a.tar.gz", d, true, nullptr, &t, &err);
    check(ok && t == d + "/a (3).tar.gz" && read(t) == "archiv\n" && !QFile::exists(s + "/a.tar.gz"), "move on the same storage", t + " " + err);
    // a read-only folder can be copied and cleaned up
    const QByteArray ro = QFile::encodeName(s + "/Ordner ä/Unter");
    chmod(ro.constData(), 0555);
    ok = B->transfer(s + "/Ordner ä/Unter", d, false, nullptr, &t, &err);
    check(ok && read(d + "/Unter/.versteckt") == "x\n" && !(QFileInfo(d + "/Unter").permissions() & QFile::WriteOwner), "copy read-only folder", err);
    chmod(ro.constData(), 0755);
    chmod(QFile::encodeName(d + "/Unter").constData(), 0755);

    // to another storage
    fill();
    struct stat sa, sb;
    check(::stat(QFile::encodeName(s).constData(), &sa) == 0 && ::stat(QFile::encodeName(other).constData(), &sb) == 0
          && sa.st_dev != sb.st_dev, "test folder is on another storage");
    const QStringList all = tree(s);
    if (!B->isRoot()) { // through the helper the small file would be done before the cancel arrives
        ok = B->transfer(s + "/Ordner ä", other, true, [](qint64 done, qint64) { return done < 1; }, &t, &err);
        check(!ok && tree(s) == all && read(s + "/Ordner ä/big.bin") == big && tree(other).isEmpty(), "cancelled move keeps the original, leaves nothing", err);
    }
    ok = B->transfer(s + "/Ordner ä", other, true, nullptr, &t, &err);
    check(ok && tree(t) == want && read(t + "/big.bin") == big && !QFileInfo::exists(s + "/Ordner ä"), "move folder to another storage", err);
    check(read(s + "/bleibt.txt") == "bleibt\n", "link target outside the folder untouched");
    const QString there = t;
    ok = B->transfer(there, s, true, nullptr, &t, &err);
    check(ok && tree(t) == want && read(t + "/big.bin") == big && tree(other).isEmpty(), "and back", err);
    ok = B->transfer(s + "/bleibt.txt", "/usr/bin", false, nullptr, &t, &err);
    check(!ok, "copy to a folder without rights refused", err);

    // an unreadable folder stops everything before it starts
    const QByteArray locked = QFile::encodeName(s + "/Ordner ä/leer");
    chmod(locked.constData(), 0);
    ok = B->removePath(s + "/Ordner ä", nullptr, &err);
    check(!ok && QFile::exists(s + "/Ordner ä/big.bin") && QFile::exists(s + "/Ordner ä/Unter/.versteckt"), "delete with an unreadable folder deletes nothing", err);
    ok = B->transfer(s + "/Ordner ä", d, false, nullptr, &t, &err);
    check(!ok, "copy with an unreadable folder fails instead of leaving it out", err);
    chmod(locked.constData(), 0755);

    ok = B->removePath(s + "/Ordner ä/ziel-link", nullptr, &err);
    check(ok && read(s + "/bleibt.txt") == "bleibt\n", "deleting a link keeps its target", err);
    ok = B->removePath(s + "/Ordner ä", nullptr, &err);
    check(ok && tree(s) == QStringList({ "/a.tar.gz", "/bleibt.txt" }), "delete folder", err + tree(s).join(" | "));
    ok = B->removePath(s + "/a.tar.gz", nullptr, &err);
    check(ok && !QFile::exists(s + "/a.tar.gz"), "delete file", err);
    ok = B->removePath(s + "/a.tar.gz", nullptr, &err);
    check(!ok, "delete a missing file reports it", err);
    const QStringList left = tree(d).filter(".archivar-") + tree(s).filter(".archivar-") + tree(other).filter(".archivar-");
    check(left.isEmpty(), "no temporary files left", left.join(" | "));
    QDir(other).removeRecursively();
}

int main(int argc, char** argv)
{
    setlocale(LC_ALL, "");
    ensureUtf8Locale();
    if (argc == 3 && qstrcmp(argv[1], "--root-helper") == 0)
        return runRootHelper(atoi(argv[2]));
    setvbuf(stdout, nullptr, _IONBF, 0);
    QCoreApplication app(argc, argv);
    printf("start, locale %s, LC_CTYPE=%s\n", nl_langinfo(CODESET), getenv("LC_CTYPE"));
    const QString w = argv[1];
    QByteArray big; for (unsigned i = 0; i < 3u * 1024 * 1024; ++i) big.append(char((i * 7919u) % 251u));
    for (const QString& dir : { w, w + "-helper" }) {
        QDir(dir).removeRecursively();
        // sample tree with umlauts, an empty folder and a bigger binary file
        write(dir + "/src/Ordner A/Text äöü.txt", "Grüße aus dem Archiv\n");
        write(dir + "/src/Ordner A/Unter/tief.md", "# tief\n");
        write(dir + "/src/big.bin", big);
        QDir().mkpath(dir + "/src/leer");
        write(dir + "/add/neu.txt", "neu\n");
        write(dir + "/add/Ordner A/Text äöü.txt", "ersetzt\n");
    }

    printf("tree done\n");
    LocalBackend local;
    printf("######## local\n");
    runSuite(&local, w, big);
    const QString other = QString("/tmp/archivar-test-%1").arg(getpid());
    runFileOps(&local, w, other, big);
    // only the check, nothing is deleted here
    for (const char* p : { "/", "/usr", "/home", "/home/defaultuser", "/home/defaultuser/../defaultuser/", "/run/user", "/run/user/100000" })
        check(!FileOps::blocked(p).isEmpty(), QString("protected: %1").arg(p), FileOps::blocked(p));
    check(FileOps::blocked(w + "/src").isEmpty(), "ordinary folder not protected", FileOps::blocked(w + "/src"));

    // the same through the helper process (started as this user, without devel-su)
    printf("######## helper\n");
    {
        int sv[2];
        socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv);
        int master = -1;
        pid_t pid = forkpty(&master, nullptr, nullptr, nullptr);
        if (pid == 0) {
            dup2(sv[1], 3);
            execl(argv[0], argv[0], "--root-helper", "3", (char*)nullptr);
            _exit(127);
        }
        close(sv[1]);
        RootLaunch l;
        l.ok = true; l.sock = sv[0]; l.pty = master; l.pid = pid;
        {
            // the helper says hello first; RemoteBackend ignores it (no id)
            RemoteBackend remote(l);
            QThread::msleep(300);
            runSuite(&remote, w + "-helper", big);
            runFileOps(&remote, w + "-helper", other, big);
            bool readable = false;
            const QVariantList items = remote.dir(w + "-helper", false, false, &readable);
            check(readable && items.size() > 5, QString("dir through helper (%1 items)").arg(items.size()));
            check(remote.mkdir(w + "-helper/neuer Ordner").isEmpty() && QFileInfo(w + "-helper/neuer Ordner").isDir(), "mkdir through helper");
            const QVector<bool> ex = remote.exists({ w + "-helper/test.zip", w + "-helper/nope" });
            check(ex.size() == 2 && ex[0] && !ex[1], "exists through helper");
            // cancel through the helper
            QString err;
            ArchiveIO::Changes c; c.remove << "neu.txt";
            const QByteArray before = read(w + "-helper/test.tar");
            bool ok = remote.rewrite(w + "-helper/test.tar", QByteArray(), c, [](qint64 done, qint64) { return done < 0; }, &err);
            check(!ok && read(w + "-helper/test.tar") == before, "cancel through helper keeps original", err);
        }
        check(kill(pid, 0) != 0, "helper ended after the app closed its end");
    }
    printf("locale %s\n", nl_langinfo(CODESET));
    printf("\n%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
