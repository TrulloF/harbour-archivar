#ifndef ARCHIVESESSION_H
#define ARCHIVESESSION_H

// The open archive (QML singleton "Archive"). Long work (listing, extracting,
// rewriting, creating) runs in a worker thread, one job at a time.

#include "archiveio.h"

#include <QFutureWatcher>
#include <QMutex>
#include <QObject>
#include <QTimer>
#include <QVariant>
#include <atomic>
#include <functional>

class ArchiveSession : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool isOpen READ isOpen NOTIFY openedChanged)
    Q_PROPERTY(QString path READ path NOTIFY openedChanged)
    Q_PROPERTY(QString name READ name NOTIFY openedChanged)
    Q_PROPERTY(QString formatName READ formatName NOTIFY openedChanged)
    Q_PROPERTY(QString formatDetail READ formatDetail NOTIFY openedChanged)
    Q_PROPERTY(bool writable READ writable NOTIFY openedChanged)
    Q_PROPERTY(QString readOnlyReason READ readOnlyReason NOTIFY openedChanged)
    Q_PROPERTY(bool rootWouldHelp READ rootWouldHelp NOTIFY openedChanged)
    Q_PROPERTY(bool encrypted READ encrypted NOTIFY openedChanged)
    Q_PROPERTY(bool fastAccess READ fastAccess NOTIFY openedChanged)
    Q_PROPERTY(int fileCount READ fileCount NOTIFY openedChanged)
    Q_PROPERTY(int folderCount READ folderCount NOTIFY openedChanged)
    Q_PROPERTY(qint64 totalSize READ totalSize NOTIFY openedChanged)
    Q_PROPERTY(qint64 fileSize READ fileSize NOTIFY openedChanged)
    Q_PROPERTY(int revision READ revision NOTIFY openedChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY busyChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString busyText READ busyText NOTIFY busyChanged)
    Q_PROPERTY(QString busyJob READ busyJob NOTIFY busyChanged)
    Q_PROPERTY(bool cancellable READ cancellable NOTIFY busyChanged)
    Q_PROPERTY(bool fileJob READ fileJob NOTIFY busyChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool hasPassword READ hasPassword NOTIFY passwordChanged)
    Q_PROPERTY(bool rootMode READ rootMode NOTIFY rootModeChanged)
    Q_PROPERTY(bool rootStarting READ rootStarting NOTIFY rootModeChanged)

public:
    // settings and the recent list (our common folders, github/CLAUDE.md)
    static QString settingsFile();
    explicit ArchiveSession(QObject* parent = nullptr);
    ~ArchiveSession() override;

    bool isOpen() const { return !m_path.isEmpty() && m_listed; }
    QString path() const { return m_path; }
    QString name() const;
    QString formatName() const;
    QString formatDetail() const;
    bool writable() const;
    QString readOnlyReason() const;
    bool encrypted() const { return m_info.encrypted; }
    bool fastAccess() const;
    int fileCount() const { return m_fileCount; }
    int folderCount() const { return m_folderCount; }
    qint64 totalSize() const { return m_totalSize; }
    qint64 fileSize() const { return m_fileSize; }
    int revision() const { return m_revision; }
    bool loading() const { return m_busy && m_job == QLatin1String("list"); }
    bool busy() const { return m_busy; }
    QString busyText() const { return m_busyText; }
    QString busyJob() const { return m_busy ? m_job : QString(); }
    bool rootWouldHelp() const { return m_rootWouldHelp; }
    bool cancellable() const { return m_busy && m_job != QLatin1String("list") && m_job != QLatin1String("text")
                                            && m_job != QLatin1String("unlock"); }
    // copying, moving or deleting in the file browser, not in an archive
    bool fileJob() const { return m_busy && m_job.startsWith(QLatin1String("file")); }
    double progress() const { return m_progress; }
    QString error() const { return m_error; }
    bool hasPassword() const { return !m_pass.isEmpty(); }
    bool rootMode() const;
    bool rootStarting() const { return m_rootStarting; }

    // for the image provider (any thread)
    void snapshot(QString* file, QByteArray* pass) const;

    // false (and nothing changes) while a job runs that must finish first;
    // a listing still running for another archive is given up
    Q_INVOKABLE bool open(const QString& path);
    Q_INVOKABLE void close();
    Q_INVOKABLE QVariantList folder(const QString& folder) const;
    Q_INVOKABLE QVariantMap entry(const QString& path) const;
    Q_INVOKABLE bool exists(const QString& path) const;
    Q_INVOKABLE QStringList imagesIn(const QString& folder) const;
    Q_INVOKABLE QString imageSource(const QString& path) const;
    Q_INVOKABLE QString parentOf(const QString& path) const;
    Q_INVOKABLE QString defaultExtractDir() const;
    Q_INVOKABLE int conflicts(const QStringList& paths, const QString& strip, const QString& dest) const;
    Q_INVOKABLE int addConflicts(const QStringList& sources, const QString& target) const;
    Q_INVOKABLE QString checkName(const QString& folder, const QString& name, const QString& except = QString()) const;

    Q_INVOKABLE void setPassword(const QString& pw);
    Q_INVOKABLE void dropPassword();
    Q_INVOKABLE void cancel();
    // root mode: password for devel-su; rootModeChanged or rootFailed follow
    Q_INVOKABLE void startRoot(const QString& password);
    Q_INVOKABLE void stopRoot();
    // asks for the password (if needed) by reading the start of an encrypted entry
    Q_INVOKABLE void unlock(const QString& path);

    // small file helpers for QML
    Q_INVOKABLE bool fileExists(const QString& path) const;
    Q_INVOKABLE QString folderOf(const QString& path) const;
    Q_INVOKABLE QString fileNameOf(const QString& path) const;
    Q_INVOKABLE QString baseNameOf(const QString& path) const; // without archive suffixes

    Q_INVOKABLE void loadText(const QString& path);
    Q_INVOKABLE void extract(const QStringList& paths, const QString& strip, const QString& dest, bool overwrite);
    Q_INVOKABLE void openExternally(const QString& path);
    Q_INVOKABLE void remove(const QStringList& paths);
    Q_INVOKABLE void rename(const QString& path, const QString& newName);
    Q_INVOKABLE void makeFolder(const QString& folder, const QString& name);
    Q_INVOKABLE void addFiles(const QStringList& sources, const QString& target);
    Q_INVOKABLE void create(const QString& dest, const QString& format, const QStringList& sources, const QString& password);

    // files and folders on disk (file browser)
    Q_INVOKABLE void transferFile(const QString& path, const QString& destDir, bool move);
    Q_INVOKABLE void deleteFile(const QString& path);

    // recently opened archives
    Q_INVOKABLE QVariantList recent() const;
    Q_INVOKABLE void forgetRecent(const QString& path);
    Q_INVOKABLE void clearRecent();

    static QString kindOf(const QString& name);
    static bool isArchiveName(const QString& name);
    Q_INVOKABLE QString kind(const QString& name) const { return kindOf(name); }

signals:
    void openedChanged();
    void busyChanged();
    void progressChanged();
    void errorChanged();
    void recentChanged();
    void passwordChanged();
    void rootModeChanged();
    void rootFailed(const QString& message);
    void passwordRequested(bool wrong);
    void textReady(const QString& path, const QString& text, bool truncated, bool binary, const QString& error);
    // kind: note (message only), list, extract, open, remove, rename, folder, add, create, filecopy, filemove, filedelete
    void jobFinished(const QString& kind, bool ok, const QString& message);

private:
    struct Result {
        bool ok = false;
        QString error;
        QVector<ArchiveIO::Entry> entries;
        ArchiveIO::Info info;
        ArchiveIO::ExtractResult extracted;
        QByteArray data;
        bool truncated = false;
        QString extra;
    };
    using Work = std::function<Result()>;
    using Done = std::function<void(const Result&)>;

    void run(const QString& job, const QString& text, Work work, Done done, std::function<void()> retry);
    void setBusy(bool b, const QString& job = QString(), const QString& text = QString());
    void setError(const QString& e);
    void applyListing(const Result& r);
    void relist(const QString& kind, const QString& message);
    void rewrite(const QString& kind, const QString& text, const ArchiveIO::Changes& c, const QString& okMessage);
    void addRecent(const QString& path);
    void fileGone(const QString& path, const QString& movedTo);
    ArchiveIO::Progress progressFn();
    bool onlyReading() const; // the running job may be dropped
    QString cacheDir() const;

    QString m_path;
    QByteArray m_pass;
    mutable QMutex m_mutex; // m_path/m_pass for the image provider
    bool m_listed = false;
    QVector<ArchiveIO::Entry> m_entries;
    QHash<QString, int> m_index;
    QHash<QString, QStringList> m_children;
    ArchiveIO::Info m_info;
    int m_fileCount = 0;
    int m_folderCount = 0;
    qint64 m_totalSize = 0;
    qint64 m_fileSize = 0;
    int m_revision = 0;
    QString m_readOnlyReason;
    bool m_rootWouldHelp = false;
    bool m_rootStarting = false;

    QStringList m_secretDirs; // decrypted files given to other apps, removed at exit

    bool m_busy = false;
    bool m_discard = false; // drop the running job's result
    QString m_job;
    QString m_busyText;
    double m_progress = 0;
    QString m_error;
    std::atomic<qint64> m_done { 0 };
    std::atomic<qint64> m_total { 0 };
    std::atomic<bool> m_cancel { false };
    QTimer m_progressTimer;
    QFutureWatcher<Result>* m_watcher = nullptr;
    Done m_onDone;
    std::function<void()> m_retry;
    int m_openCounter = 0;
};

#endif
