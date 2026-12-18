#ifndef ARCHIVEIO_H
#define ARCHIVEIO_H

// Plain libarchive work, no QObject: listing, reading single entries,
// extracting, rewriting (add/delete/rename) and creating archives. Every
// function opens its own archive handle, so they can run in worker threads.

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <functional>

namespace ArchiveIO {

struct Entry {
    QString path;      // normalised: no leading "./" or "/", no trailing "/"
    bool dir = false;
    bool implicitDir = false; // only implied by deeper paths, no own entry
    bool symlink = false;
    bool encrypted = false;
    qint64 size = 0;
    qint64 mtime = 0;  // seconds since epoch
    int mode = 0;
    QString link;      // symlink target
};

struct Info {
    QString format;       // libarchive format name, e.g. "ZIP 2.0 (deflation)"
    int formatCode = 0;
    QStringList filters;  // e.g. "gzip"
    QVector<int> filterCodes;
    bool raw = false;     // single compressed file (.gz, .xz …) without archive format
    bool encrypted = false;
    bool headerEncrypted = false;
};

// progress: bytes done of total; return false from the callback to cancel
using Progress = std::function<bool(qint64 done, qint64 total)>;

QString normalise(const QString& p);
bool isUnder(const QString& path, const QString& folder); // path == folder or below it

// Reads the table of contents. pass may be empty.
bool list(const QString& file, const QByteArray& pass, QVector<Entry>* out, Info* info, QString* err,
          const Progress& progress = nullptr);

// Data of one file entry, at most maxBytes (truncated set when longer)
bool readEntry(const QString& file, const QByteArray& pass, const QString& path,
               qint64 maxBytes, QByteArray* data, bool* truncated, QString* err);

struct ExtractResult {
    int written = 0;
    int skipped = 0; // existing files kept
};

// Extracts the entries at or below each of paths (all when paths is empty)
// into destDir. stripPrefix is removed from every path first (the archive
// folder the user is looking at). Paths with ".." or absolute paths are refused.
bool extract(const QString& file, const QByteArray& pass, const QStringList& paths,
             const QString& stripPrefix, const QString& destDir, bool overwrite,
             const Progress& progress, ExtractResult* result, QString* err);

// Rewrite operations, applied while copying the archive into a new file
struct Changes {
    QStringList remove;                 // entries (and everything below) to leave out
    QHash<QString, QString> rename;     // old path -> new path (folders move their contents)
    QStringList newFolders;             // empty folders to create
    QStringList addSources;             // files/folders on disk
    QString addTarget;                  // archive folder they go into ("" = top)
};

bool canWrite(const Info& info, QString* why);

// Writes the changed archive to a temporary file next to it, reads that back
// completely, and only then replaces the original (atomic rename).
bool rewrite(const QString& file, const QByteArray& pass, const Changes& changes,
             const Progress& progress, QString* err);

// rewrite and create: an unreadable file or folder is an error. On success err
// holds a note when something could not be packed (sockets, pipes), else "".

// New archive, never replaces a file. format: zip, 7z, tar, tar.gz, tar.xz, tar.bz2, tar.zst.
// Password only for zip (AES-256).
bool create(const QString& dest, const QString& format, const QStringList& sources,
            const QByteArray& zipPassword, const Progress& progress, QString* err);

bool needsPassword(const QString& err);

} // namespace ArchiveIO

#endif
