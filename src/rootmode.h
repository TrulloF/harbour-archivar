#ifndef ROOTMODE_H
#define ROOTMODE_H

// Root mode: the app stays an ordinary user process; a helper process
// (the same binary, "--root-helper 3") runs as root and does the file work.
// It is started through devel-su in a pseudo terminal, which gets the root
// password the user typed, and it talks to the app only over a socket pair
// whose end it inherits as fd 3, so no other program can reach it. It ends
// when the app closes its end.

#include "backend.h"

#include <QByteArray>
#include <QHash>
#include <QLocalSocket>
#include <QMutex>
#include <QObject>
#include <QThread>
#include <QWaitCondition>
#include <memory>
#include <sys/types.h>

// ---------------------------------------------------------------- helper side

class RootHelper : public QObject
{
    Q_OBJECT
public:
    explicit RootHelper(int fd, QObject* parent = nullptr);
    void cancelAll(); // the app is gone: running jobs stop at their next step

signals:
    void post(const QVariantMap& m); // from worker threads

private slots:
    void send(const QVariantMap& m);
    void onRead();

private:
    void handle(const QVariantMap& req, std::shared_ptr<std::atomic<bool>> cancel);

    QLocalSocket m_sock;
    QByteArray m_buf;
    QMutex m_mutex;
    bool m_closing = false;
    QHash<int, std::shared_ptr<std::atomic<bool>>> m_cancel;
};

int runRootHelper(int fd, const QString& locale);

// ---------------------------------------------------------------- app side

struct RootLaunch {
    bool ok = false;
    QString error;
    int sock = -1;
    int pty = -1;
    pid_t pid = -1;
};

// Blocking (a few seconds): starts devel-su, answers the password prompt,
// waits for the helper's hello. Call from a worker thread.
RootLaunch launchRootHelper(QByteArray password);

class RootConnection : public QObject
{
    Q_OBJECT
public:
    RootConnection(int sock, int pty);
    ~RootConnection() override;

public slots:
    void start();
    void send(const QVariantMap& m);
    void close();

signals:
    void received(const QVariantMap& m);
    void closed();

private:
    int m_sockFd;
    int m_ptyFd;
    QLocalSocket* m_sock = nullptr;
    QByteArray m_buf;
};

class RemoteBackend : public QObject, public Backend
{
    Q_OBJECT
public:
    explicit RemoteBackend(const RootLaunch& launch);
    ~RemoteBackend() override;

    bool isRoot() const override { return true; }
    bool alive() const;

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

signals:
    void died();

private:
    QVariantMap call(QVariantMap req, const ArchiveIO::Progress& progress = nullptr);
    void onReceived(const QVariantMap& m);
    void onClosed();

    QThread m_thread;
    RootConnection* m_conn;
    pid_t m_pid;
    mutable QMutex m_mutex;
    QWaitCondition m_cond;
    QHash<int, QVariantMap> m_results;
    QHash<int, QPair<qint64, qint64>> m_progress;
    int m_nextId = 0;
    bool m_dead = false;
};

#endif
