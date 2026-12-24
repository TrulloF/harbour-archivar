#include "rootmode.h"
#include "translation.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSocketNotifier>
#include <QThreadPool>
#include <QtConcurrent>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

const char* const kSelf = "/usr/bin/harbour-archivar";
const char* const kDevelSu = "/usr/bin/devel-su";

QString str(const QVariantMap& m, const char* key) { return m.value(QLatin1String(key)).toString(); }

ArchiveIO::Progress throttled(const std::function<void(qint64, qint64)>& emitFn, std::shared_ptr<std::atomic<bool>> cancel)
{
    auto timer = std::make_shared<QElapsedTimer>(); // first call reports at once
    return [emitFn, cancel, timer](qint64 done, qint64 total) {
        if (!timer->isValid() || timer->elapsed() >= 150) {
            timer->restart();
            emitFn(done, total);
        }
        return !cancel->load();
    };
}

// Waits for the child for at most ms. Once devel-su runs as root we may not
// signal it, so an endless waitpid could hang the app.
bool reap(pid_t pid, int ms)
{
    for (int waited = 0;; waited += 50) {
        if (::waitpid(pid, nullptr, WNOHANG) != 0)
            return true;
        if (waited >= ms)
            return false;
        QThread::msleep(50);
    }
}

void endChild(pid_t pid)
{
    if (reap(pid, 1000))
        return;
    ::kill(pid, SIGTERM);
    if (reap(pid, 500))
        return;
    ::kill(pid, SIGKILL);
    reap(pid, 500);
}

} // namespace

// ================================================================ helper side

RootHelper::RootHelper(int fd, QObject* parent)
    : QObject(parent)
{
    connect(this, &RootHelper::post, this, &RootHelper::send, Qt::QueuedConnection);
    connect(&m_sock, &QLocalSocket::readyRead, this, &RootHelper::onRead);
    connect(&m_sock, &QLocalSocket::disconnected, qApp, &QCoreApplication::quit);
    if (!m_sock.setSocketDescriptor(fd)) {
        QMetaObject::invokeMethod(qApp, "quit", Qt::QueuedConnection);
        return;
    }
    QVariantMap hello;
    hello.insert(QStringLiteral("op"), QStringLiteral("hello"));
    hello.insert(QStringLiteral("uid"), int(::geteuid()));
    send(hello);
}

void RootHelper::cancelAll()
{
    QMutexLocker lock(&m_mutex);
    m_closing = true;
    for (const auto& c : m_cancel)
        *c = true;
}

void RootHelper::send(const QVariantMap& m)
{
    m_sock.write(Wire::frame(m));
}

void RootHelper::onRead()
{
    m_buf += m_sock.readAll();
    QVariantMap req;
    while (Wire::takeFrame(&m_buf, &req)) {
        const int id = req.value(QStringLiteral("id")).toInt();
        if (str(req, "op") == QLatin1String("cancel")) {
            QMutexLocker lock(&m_mutex);
            if (auto c = m_cancel.value(req.value(QStringLiteral("target")).toInt()))
                *c = true;
            continue;
        }
        auto cancel = std::make_shared<std::atomic<bool>>(false);
        {
            QMutexLocker lock(&m_mutex);
            if (m_closing)
                return;
            m_cancel.insert(id, cancel);
        }
        QtConcurrent::run([this, req, cancel]() { handle(req, cancel); });
    }
}

void RootHelper::handle(const QVariantMap& req, std::shared_ptr<std::atomic<bool>> cancel)
{
    LocalBackend local;
    const int id = req.value(QStringLiteral("id")).toInt();
    const QString op = str(req, "op");
    const QString file = str(req, "file");
    const QByteArray pass = req.value(QStringLiteral("pass")).toByteArray();
    QVariantMap res;
    res.insert(QStringLiteral("id"), id);
    QString err;
    bool ok = false;
    auto progress = throttled([this, id](qint64 done, qint64 total) {
        QVariantMap p;
        p.insert(QStringLiteral("id"), id);
        p.insert(QStringLiteral("progress"), true);
        p.insert(QStringLiteral("done"), done);
        p.insert(QStringLiteral("total"), total);
        emit post(p);
    }, cancel);

    if (op == QLatin1String("list")) {
        QVector<ArchiveIO::Entry> entries;
        ArchiveIO::Info info;
        ok = local.list(file, pass, &entries, &info, &err, progress);
        QVariantList l;
        for (const ArchiveIO::Entry& e : entries)
            l << Wire::fromEntry(e);
        res.insert(QStringLiteral("entries"), l);
        res.insert(QStringLiteral("info"), Wire::fromInfo(info));
    } else if (op == QLatin1String("read")) {
        QByteArray data;
        bool truncated = false;
        ok = local.readEntry(file, pass, str(req, "path"), req.value(QStringLiteral("max")).toLongLong(), &data, &truncated, &err);
        res.insert(QStringLiteral("data"), data);
        res.insert(QStringLiteral("truncated"), truncated);
    } else if (op == QLatin1String("extract")) {
        ArchiveIO::ExtractResult r;
        ok = local.extract(file, pass, req.value(QStringLiteral("paths")).toStringList(), str(req, "strip"),
                           str(req, "dest"), req.value(QStringLiteral("overwrite")).toBool(), progress, &r, &err);
        res.insert(QStringLiteral("written"), r.written);
        res.insert(QStringLiteral("skipped"), r.skipped);
    } else if (op == QLatin1String("rewrite")) {
        ok = local.rewrite(file, pass, Wire::toChanges(req.value(QStringLiteral("changes")).toMap()), progress, &err);
    } else if (op == QLatin1String("create")) {
        ok = local.create(str(req, "dest"), str(req, "format"), req.value(QStringLiteral("sources")).toStringList(),
                          pass, progress, &err);
    } else if (op == QLatin1String("dir")) {
        bool readable = false;
        res.insert(QStringLiteral("items"), local.dir(str(req, "path"), req.value(QStringLiteral("hidden")).toBool(),
                                                      req.value(QStringLiteral("foldersOnly")).toBool(), &readable));
        res.insert(QStringLiteral("readable"), readable);
        ok = true;
    } else if (op == QLatin1String("exists")) {
        QVariantList l;
        for (bool b : local.exists(req.value(QStringLiteral("paths")).toStringList()))
            l << b;
        res.insert(QStringLiteral("result"), l);
        ok = true;
    } else if (op == QLatin1String("writable")) {
        res.insert(QStringLiteral("result"), local.writable(str(req, "path")));
        ok = true;
    } else if (op == QLatin1String("mkdir")) {
        err = local.mkdir(str(req, "path"));
        ok = err.isEmpty();
    } else if (op == QLatin1String("transfer")) {
        QString target;
        ok = local.transfer(str(req, "path"), str(req, "dest"), req.value(QStringLiteral("move")).toBool(),
                            progress, &target, &err);
        res.insert(QStringLiteral("target"), target);
    } else if (op == QLatin1String("removePath")) {
        ok = local.removePath(str(req, "path"), progress, &err);
    } else {
        err = QStringLiteral("Unbekannte Anfrage %1").arg(op);
    }
    res.insert(QStringLiteral("ok"), ok);
    res.insert(QStringLiteral("err"), err);
    {
        QMutexLocker lock(&m_mutex);
        m_cancel.remove(id);
    }
    emit post(res);
}

int runRootHelper(int fd, const QString& locale)
{
    int argc = 1;
    char name[] = "harbour-archivar-root";
    char* argv[] = { name, nullptr };
    QCoreApplication app(argc, argv);
    installTranslation(&app, locale);
    // the app's end of the socket is our only input: no terminal signals
    ::signal(SIGHUP, SIG_IGN);
    ::signal(SIGINT, SIG_IGN);
    RootHelper helper(fd);
    const int code = app.exec();
    // the worker threads use helper: let them end before it is destroyed
    helper.cancelAll();
    QThreadPool::globalInstance()->waitForDone();
    return code;
}

// ================================================================ app side

RootLaunch launchRootHelper(QByteArray password)
{
    // the password is never stored: it is written once into devel-su's prompt,
    // then the copies here are overwritten
    struct Wipe {
        QByteArray& b;
        ~Wipe() { b.fill('\0'); }
    } wipe { password };
    RootLaunch r;
    int sv[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) {
        r.error = QStringLiteral("socketpair: %1").arg(QString::fromLocal8Bit(strerror(errno)));
        return r;
    }
    int master = -1;
    const QByteArray lang = QLocale::system().name().toLatin1();
    const pid_t pid = ::forkpty(&master, nullptr, nullptr, nullptr);
    if (pid < 0) {
        r.error = QStringLiteral("forkpty: %1").arg(QString::fromLocal8Bit(strerror(errno)));
        ::close(sv[0]);
        ::close(sv[1]);
        return r;
    }
    if (pid == 0) {
        // child: our socket end becomes fd 3 (dup2 drops CLOEXEC)
        if (sv[1] == 3) {
            ::fcntl(3, F_SETFD, 0);
        } else {
            ::dup2(sv[1], 3);
        }
        ::execl(kDevelSu, "devel-su", kSelf, "--root-helper", "3", lang.constData(), static_cast<char*>(nullptr));
        ::_exit(127);
    }
    ::close(sv[1]);
    ::fcntl(master, F_SETFD, FD_CLOEXEC);

    QByteArray term; // what devel-su printed
    bool sentPassword = false;
    QByteArray sockBuf;
    QElapsedTimer timer;
    timer.start();
    auto fail = [&](const QString& msg) {
        r.error = msg;
        // both ends closed: the helper quits by itself, also when it is root
        ::close(master);
        ::close(sv[0]);
        endChild(pid);
        return r;
    };

    while (timer.elapsed() < 30000) {
        struct pollfd fds[2] = { { master, POLLIN, 0 }, { sv[0], POLLIN, 0 } };
        const int n = ::poll(fds, 2, 200);
        if (n < 0 && errno != EINTR)
            return fail(QStringLiteral("poll: %1").arg(QString::fromLocal8Bit(strerror(errno))));
        if (fds[0].revents & POLLIN) {
            char buf[512];
            const ssize_t got = ::read(master, buf, sizeof(buf));
            if (got > 0)
                term.append(buf, int(got));
        }
        if (!sentPassword && term.toLower().contains("password")) {
            QByteArray line = password + '\n';
            const bool written = ::write(master, line.constData(), size_t(line.size())) == line.size();
            line.fill('\0');
            if (!written)
                return fail(QCoreApplication::translate("RootMode", "Das Passwort konnte nicht übergeben werden."));
            sentPassword = true;
            term.clear();
        }
        if (fds[1].revents & POLLIN) {
            char buf[4096];
            const ssize_t got = ::read(sv[0], buf, sizeof(buf));
            if (got > 0)
                sockBuf.append(buf, int(got));
            QVariantMap hello;
            if (Wire::takeFrame(&sockBuf, &hello)) {
                if (hello.value(QStringLiteral("op")).toString() != QLatin1String("hello")
                    || hello.value(QStringLiteral("uid")).toInt() != 0)
                    return fail(QCoreApplication::translate("RootMode", "Der Hilfsprozess läuft nicht als root."));
                r.ok = true;
                r.sock = sv[0];
                r.pty = master;
                r.pid = pid;
                return r;
            }
        }
        if (fds[1].revents & (POLLHUP | POLLERR) || (fds[0].revents & (POLLHUP | POLLERR) && !(fds[0].revents & POLLIN))) {
            int status = 0;
            ::waitpid(pid, &status, WNOHANG);
            const QString said = QString::fromLocal8Bit(term).trimmed();
            if (said.contains(QLatin1String("Auth"), Qt::CaseInsensitive) || said.contains(QLatin1String("Authentication")))
                return fail(QCoreApplication::translate("RootMode", "Falsches Passwort"));
            return fail(said.isEmpty() ? QCoreApplication::translate("RootMode", "devel-su wurde beendet.") : QStringLiteral("devel-su: %1").arg(said));
        }
    }
    const QString said = QString::fromLocal8Bit(term).trimmed();
    return fail(sentPassword ? QCoreApplication::translate("RootMode", "Der Hilfsprozess meldet sich nicht. %1").arg(said)
                             : QCoreApplication::translate("RootMode", "devel-su fragt nicht nach dem Passwort. %1").arg(said));
}

RootConnection::RootConnection(int sock, int pty)
    : m_sockFd(sock)
    , m_ptyFd(pty)
{
}

RootConnection::~RootConnection()
{
    delete m_sock;
    if (m_ptyFd >= 0)
        ::close(m_ptyFd);
}

void RootConnection::start()
{
    m_sock = new QLocalSocket(this);
    connect(m_sock, &QLocalSocket::readyRead, this, [this]() {
        m_buf += m_sock->readAll();
        QVariantMap m;
        while (Wire::takeFrame(&m_buf, &m))
            emit received(m);
    });
    connect(m_sock, &QLocalSocket::disconnected, this, &RootConnection::closed);
    m_sock->setSocketDescriptor(m_sockFd);
    // the helper's terminal output must be read, or it blocks once the pty is full
    auto* n = new QSocketNotifier(m_ptyFd, QSocketNotifier::Read, this);
    connect(n, &QSocketNotifier::activated, this, [this, n]() {
        char buf[1024];
        const ssize_t got = ::read(m_ptyFd, buf, sizeof(buf));
        if (got <= 0)
            n->setEnabled(false);
    });
}

void RootConnection::send(const QVariantMap& m)
{
    if (m_sock && m_sock->state() == QLocalSocket::ConnectedState)
        m_sock->write(Wire::frame(m));
}

void RootConnection::close()
{
    if (m_sock)
        m_sock->abort();
}

RemoteBackend::RemoteBackend(const RootLaunch& launch)
    : m_conn(new RootConnection(launch.sock, launch.pty))
    , m_pid(launch.pid)
{
    m_conn->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_conn, &QObject::deleteLater);
    connect(m_conn, &RootConnection::received, m_conn, [this](const QVariantMap& m) { onReceived(m); }, Qt::DirectConnection);
    connect(m_conn, &RootConnection::closed, m_conn, [this]() { onClosed(); }, Qt::DirectConnection);
    m_thread.start();
    QMetaObject::invokeMethod(m_conn, "start", Qt::QueuedConnection);
}

RemoteBackend::~RemoteBackend()
{
    QMetaObject::invokeMethod(m_conn, "close", Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait(3000);
    // the helper ends when its socket closes; make sure, and reap it
    endChild(m_pid);
}

bool RemoteBackend::alive() const
{
    QMutexLocker lock(&m_mutex);
    return !m_dead;
}

void RemoteBackend::onReceived(const QVariantMap& m)
{
    QMutexLocker lock(&m_mutex);
    const int id = m.value(QStringLiteral("id")).toInt();
    if (m.value(QStringLiteral("progress")).toBool())
        m_progress.insert(id, qMakePair(m.value(QStringLiteral("done")).toLongLong(), m.value(QStringLiteral("total")).toLongLong()));
    else
        m_results.insert(id, m);
    m_cond.wakeAll();
}

void RemoteBackend::onClosed()
{
    {
        QMutexLocker lock(&m_mutex);
        m_dead = true;
        m_cond.wakeAll();
    }
    emit died();
}

QVariantMap RemoteBackend::call(QVariantMap req, const ArchiveIO::Progress& progress)
{
    int id;
    {
        QMutexLocker lock(&m_mutex);
        if (m_dead) {
            QVariantMap r;
            r.insert(QStringLiteral("err"), QCoreApplication::translate("RootMode", "Der Root-Modus ist beendet."));
            return r;
        }
        id = ++m_nextId;
    }
    req.insert(QStringLiteral("id"), id);
    QMetaObject::invokeMethod(m_conn, "send", Qt::QueuedConnection, Q_ARG(QVariantMap, req));
    bool cancelSent = false;
    QMutexLocker lock(&m_mutex);
    for (;;) {
        if (m_results.contains(id)) {
            m_progress.remove(id);
            return m_results.take(id);
        }
        if (m_dead) {
            QVariantMap r;
            r.insert(QStringLiteral("err"), QCoreApplication::translate("RootMode", "Der Root-Hilfsprozess wurde beendet."));
            return r;
        }
        if (m_progress.contains(id) && progress) {
            const auto p = m_progress.take(id);
            lock.unlock();
            const bool goOn = progress(p.first, p.second);
            lock.relock();
            if (!goOn && !cancelSent) {
                QVariantMap c;
                c.insert(QStringLiteral("op"), QStringLiteral("cancel"));
                c.insert(QStringLiteral("target"), id);
                QMetaObject::invokeMethod(m_conn, "send", Qt::QueuedConnection, Q_ARG(QVariantMap, c));
                cancelSent = true;
            }
            continue;
        }
        m_cond.wait(&m_mutex, 200);
        if (progress && !cancelSent) {
            // cancel also while no progress arrives
            lock.unlock();
            const bool goOn = progress(-1, -1);
            lock.relock();
            if (!goOn) {
                QVariantMap c;
                c.insert(QStringLiteral("op"), QStringLiteral("cancel"));
                c.insert(QStringLiteral("target"), id);
                QMetaObject::invokeMethod(m_conn, "send", Qt::QueuedConnection, Q_ARG(QVariantMap, c));
                cancelSent = true;
            }
        }
    }
}

static QVariantMap request(const char* op)
{
    QVariantMap m;
    m.insert(QStringLiteral("op"), QLatin1String(op));
    return m;
}

static bool result(const QVariantMap& r, QString* err)
{
    if (err)
        *err = r.value(QStringLiteral("err")).toString();
    return r.value(QStringLiteral("ok")).toBool();
}

bool RemoteBackend::list(const QString& file, const QByteArray& pass, QVector<ArchiveIO::Entry>* out,
                         ArchiveIO::Info* info, QString* err, const ArchiveIO::Progress& progress)
{
    QVariantMap q = request("list");
    q.insert(QStringLiteral("file"), file);
    q.insert(QStringLiteral("pass"), pass);
    const QVariantMap r = call(q, progress);
    out->clear();
    for (const QVariant& v : r.value(QStringLiteral("entries")).toList())
        out->append(Wire::toEntry(v.toMap()));
    if (info)
        *info = Wire::toInfo(r.value(QStringLiteral("info")).toMap());
    return result(r, err);
}

bool RemoteBackend::readEntry(const QString& file, const QByteArray& pass, const QString& path, qint64 maxBytes,
                              QByteArray* data, bool* truncated, QString* err)
{
    QVariantMap q = request("read");
    q.insert(QStringLiteral("file"), file);
    q.insert(QStringLiteral("pass"), pass);
    q.insert(QStringLiteral("path"), path);
    q.insert(QStringLiteral("max"), maxBytes);
    const QVariantMap r = call(q);
    *data = r.value(QStringLiteral("data")).toByteArray();
    if (truncated)
        *truncated = r.value(QStringLiteral("truncated")).toBool();
    return result(r, err);
}

bool RemoteBackend::extract(const QString& file, const QByteArray& pass, const QStringList& paths, const QString& strip,
                            const QString& dest, bool overwrite, const ArchiveIO::Progress& progress,
                            ArchiveIO::ExtractResult* res, QString* err)
{
    QVariantMap q = request("extract");
    q.insert(QStringLiteral("file"), file);
    q.insert(QStringLiteral("pass"), pass);
    q.insert(QStringLiteral("paths"), paths);
    q.insert(QStringLiteral("strip"), strip);
    q.insert(QStringLiteral("dest"), dest);
    q.insert(QStringLiteral("overwrite"), overwrite);
    const QVariantMap r = call(q, progress);
    if (res) {
        res->written = r.value(QStringLiteral("written")).toInt();
        res->skipped = r.value(QStringLiteral("skipped")).toInt();
    }
    return result(r, err);
}

bool RemoteBackend::rewrite(const QString& file, const QByteArray& pass, const ArchiveIO::Changes& changes,
                            const ArchiveIO::Progress& progress, QString* err)
{
    QVariantMap q = request("rewrite");
    q.insert(QStringLiteral("file"), file);
    q.insert(QStringLiteral("pass"), pass);
    q.insert(QStringLiteral("changes"), Wire::fromChanges(changes));
    return result(call(q, progress), err);
}

bool RemoteBackend::create(const QString& dest, const QString& format, const QStringList& sources,
                           const QByteArray& zipPassword, const ArchiveIO::Progress& progress, QString* err)
{
    QVariantMap q = request("create");
    q.insert(QStringLiteral("dest"), dest);
    q.insert(QStringLiteral("format"), format);
    q.insert(QStringLiteral("sources"), sources);
    q.insert(QStringLiteral("pass"), zipPassword);
    return result(call(q, progress), err);
}

QVariantList RemoteBackend::dir(const QString& path, bool hidden, bool foldersOnly, bool* readable)
{
    QVariantMap q = request("dir");
    q.insert(QStringLiteral("path"), path);
    q.insert(QStringLiteral("hidden"), hidden);
    q.insert(QStringLiteral("foldersOnly"), foldersOnly);
    const QVariantMap r = call(q);
    if (readable)
        *readable = r.value(QStringLiteral("readable")).toBool();
    return r.value(QStringLiteral("items")).toList();
}

QVector<bool> RemoteBackend::exists(const QStringList& paths)
{
    QVariantMap q = request("exists");
    q.insert(QStringLiteral("paths"), paths);
    const QVariantList l = call(q).value(QStringLiteral("result")).toList();
    QVector<bool> out;
    for (int i = 0; i < paths.size(); ++i)
        out << (i < l.size() && l.at(i).toBool());
    return out;
}

bool RemoteBackend::writable(const QString& path)
{
    QVariantMap q = request("writable");
    q.insert(QStringLiteral("path"), path);
    return call(q).value(QStringLiteral("result")).toBool();
}

QString RemoteBackend::mkdir(const QString& path)
{
    QVariantMap q = request("mkdir");
    q.insert(QStringLiteral("path"), path);
    const QVariantMap r = call(q);
    return r.value(QStringLiteral("ok")).toBool() ? QString() : r.value(QStringLiteral("err")).toString();
}

bool RemoteBackend::transfer(const QString& src, const QString& destDir, bool move,
                             const ArchiveIO::Progress& progress, QString* target, QString* err)
{
    QVariantMap q = request("transfer");
    q.insert(QStringLiteral("path"), src);
    q.insert(QStringLiteral("dest"), destDir);
    q.insert(QStringLiteral("move"), move);
    const QVariantMap r = call(q, progress);
    if (target)
        *target = r.value(QStringLiteral("target")).toString();
    return result(r, err);
}

bool RemoteBackend::removePath(const QString& path, const ArchiveIO::Progress& progress, QString* err)
{
    QVariantMap q = request("removePath");
    q.insert(QStringLiteral("path"), path);
    return result(call(q, progress), err);
}
