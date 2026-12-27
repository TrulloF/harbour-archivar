#include "archivesession.h"
#include <QCoreApplication>
#include "backend.h"
#include "recentfiles.h"
#include "rootmode.h"

#include <QCollator>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QTextCodec>
#include <QUrl>
#include <QtConcurrent>

#include <archive.h>
#include <unistd.h>

namespace {

const qint64 kTextLimit = 512 * 1024;
const char* const kSuffixes[] = {
    // longest first: "x.tar.gz" must not end as "x.tar"
    ".tar.gz", ".tar.xz", ".tar.bz2", ".tar.zst", ".tar.lz", ".tar.lzma", ".tar.z",
    ".tgz", ".txz", ".tbz", ".tbz2", ".tzst", ".tar", ".zip", ".7z", ".rar", ".iso", ".cpio",
    ".jar", ".apk", ".cbz", ".cbr", ".cb7", ".xpi", ".deb", ".rpm",
    ".gz", ".xz", ".bz2", ".zst", ".lzma", ".lz", ".z",
};

QString archiveBase(const QString& fileName)
{
    const QString lower = fileName.toLower();
    for (const char* s : kSuffixes) {
        const QLatin1String suf(s);
        if (lower.endsWith(suf) && lower.size() > int(qstrlen(s)))
            return fileName.left(fileName.size() - int(qstrlen(s)));
    }
    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? fileName.left(dot) : fileName + QStringLiteral("-entpackt");
}

QString lastPart(const QString& path)
{
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? path : path.mid(slash + 1);
}

QString join(const QString& folder, const QString& name)
{
    return folder.isEmpty() ? name : folder + QLatin1Char('/') + name;
}

QString hexDump(const QByteArray& data)
{
    QString out;
    const int n = qMin(data.size(), 16 * 1024);
    for (int off = 0; off < n; off += 16) {
        QString hex, ascii;
        for (int i = 0; i < 16; ++i) {
            if (off + i < n) {
                const uchar c = uchar(data.at(off + i));
                hex += QStringLiteral("%1 ").arg(c, 2, 16, QLatin1Char('0'));
                ascii += (c >= 32 && c < 127) ? QChar(c) : QChar('.');
            } else {
                hex += QStringLiteral("   ");
            }
            if (i == 7)
                hex += QLatin1Char(' ');
        }
        out += QStringLiteral("%1  %2 %3\n").arg(off, 8, 16, QLatin1Char('0')).arg(hex, ascii);
    }
    return out;
}

QString modeString(int mode, bool dir, bool link)
{
    QString s = link ? QStringLiteral("l") : dir ? QStringLiteral("d") : QStringLiteral("-");
    const char* rwx = "rwxrwxrwx";
    for (int i = 0; i < 9; ++i)
        s += (mode & (0400 >> i)) ? QChar(rwx[i]) : QChar('-');
    return s;
}

QString friendly(const QString& err)
{
    if (err.contains(QLatin1String("Incorrect passphrase"), Qt::CaseInsensitive))
        return QCoreApplication::translate("ArchiveSession", "Falsches Passwort");
    if (err.contains(QLatin1String("Unrecognized archive format"), Qt::CaseInsensitive))
        return QCoreApplication::translate("ArchiveSession", "Unbekanntes Archivformat");
    if (err.contains(QLatin1String("Failed to open"), Qt::CaseInsensitive))
        return QCoreApplication::translate("ArchiveSession", "Datei kann nicht geöffnet werden: %1").arg(err);
    return err;
}

} // namespace

ArchiveSession::ArchiveSession(QObject* parent)
    : QObject(parent)
{
    m_progressTimer.setInterval(200);
    connect(&m_progressTimer, &QTimer::timeout, this, [this]() {
        const qint64 t = m_total.load();
        const double p = t > 0 ? qBound(0.0, double(m_done.load()) / double(t), 1.0) : 0.0;
        if (!qFuzzyCompare(p + 1.0, m_progress + 1.0)) {
            m_progress = p;
            emit progressChanged();
        }
    });
    // files opened with other apps by earlier runs; keep those of running instances
    QDir open(cacheDir() + QStringLiteral("/open"));
    for (const QString& pid : open.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!QFileInfo::exists(QStringLiteral("/proc/") + pid))
            QDir(open.filePath(pid)).removeRecursively();
    }
}

ArchiveSession::~ArchiveSession()
{
    if (m_watcher) {
        m_cancel = true;
        m_watcher->waitForFinished();
    }
    for (const QString& d : m_secretDirs)
        QDir(d).removeRecursively();
}

QString ArchiveSession::settingsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/harbour-archivar.conf");
}

QString ArchiveSession::cacheDir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
}

void ArchiveSession::snapshot(QString* file, QByteArray* pass) const
{
    QMutexLocker lock(&m_mutex);
    *file = m_path;
    *pass = m_pass;
}

QString ArchiveSession::name() const
{
    return QFileInfo(m_path).fileName();
}

QString ArchiveSession::formatName() const
{
    if (!m_listed)
        return QString();
    QString ext;
    for (const QString& f : m_info.filters) {
        if (f == QLatin1String("gzip"))
            ext = QStringLiteral(".gz");
        else if (f == QLatin1String("bzip2"))
            ext = QStringLiteral(".bz2");
        else if (f == QLatin1String("xz"))
            ext = QStringLiteral(".xz");
        else if (f == QLatin1String("zstd"))
            ext = QStringLiteral(".zst");
        else if (f == QLatin1String("lzma"))
            ext = QStringLiteral(".lzma");
        else if (f == QLatin1String("lzip"))
            ext = QStringLiteral(".lz");
        else
            ext = QLatin1Char('.') + f;
    }
    if (m_info.raw)
        return QStringLiteral("%1-Datei").arg(ext.mid(1));
    switch (m_info.formatCode & ARCHIVE_FORMAT_BASE_MASK) {
    case ARCHIVE_FORMAT_ZIP: return QStringLiteral("ZIP") + ext;
    case ARCHIVE_FORMAT_7ZIP: return QStringLiteral("7z") + ext;
    case ARCHIVE_FORMAT_TAR: return QStringLiteral("tar") + ext;
    case ARCHIVE_FORMAT_RAR: return QStringLiteral("RAR") + ext;
    case ARCHIVE_FORMAT_RAR_V5: return QStringLiteral("RAR5") + ext;
    case ARCHIVE_FORMAT_ISO9660: return QStringLiteral("ISO") + ext;
    case ARCHIVE_FORMAT_CPIO: return QStringLiteral("cpio") + ext;
    default: return m_info.format + ext;
    }
}

QString ArchiveSession::formatDetail() const
{
    QString s = m_info.format;
    if (!m_info.filters.isEmpty())
        s += QStringLiteral(", ") + m_info.filters.join(QStringLiteral(", "));
    return s;
}

bool ArchiveSession::writable() const
{
    return m_listed && m_readOnlyReason.isEmpty();
}

QString ArchiveSession::readOnlyReason() const
{
    return m_listed ? m_readOnlyReason : QString();
}

bool ArchiveSession::fastAccess() const
{
    // ZIP is read through its central directory: single entries are found
    // without decompressing the rest, so thumbnails are cheap
    return m_listed && (m_info.formatCode & ARCHIVE_FORMAT_BASE_MASK) == ARCHIVE_FORMAT_ZIP && m_info.filters.isEmpty();
}

// ------------------------------------------------------------------ jobs

void ArchiveSession::setBusy(bool b, const QString& job, const QString& text)
{
    m_busy = b;
    m_job = b ? job : QString();
    m_busyText = b ? text : QString();
    if (b) {
        m_progress = 0;
        emit progressChanged();
        m_progressTimer.start();
    } else {
        m_progressTimer.stop();
    }
    emit busyChanged();
}

void ArchiveSession::setError(const QString& e)
{
    if (e == m_error)
        return;
    m_error = e;
    emit errorChanged();
}

ArchiveIO::Progress ArchiveSession::progressFn()
{
    return [this](qint64 done, qint64 total) {
        if (done >= 0) { // -1: only asking whether to go on
            m_done = done;
            m_total = total;
        }
        return !m_cancel.load();
    };
}

void ArchiveSession::run(const QString& job, const QString& text, Work work, Done done, std::function<void()> retry)
{
    if (m_busy)
        return;
    m_cancel = false;
    m_done = 0;
    m_total = 0;
    m_onDone = done;
    m_retry = retry;
    setError(QString());
    setBusy(true, job, text);
    m_watcher = new QFutureWatcher<Result>(this);
    connect(m_watcher, &QFutureWatcher<Result>::finished, this, [this]() {
        const Result r = m_watcher->result();
        m_watcher->deleteLater();
        m_watcher = nullptr;
        const Done d = m_onDone;
        m_onDone = nullptr;
        if (m_discard) { // another archive was opened (or this one closed) meanwhile
            m_discard = false;
            m_retry = nullptr;
            setBusy(false);
            if (!m_path.isEmpty())
                relist(QStringLiteral("list"), QString());
            return;
        }
        setBusy(false);
        if (!r.ok && ArchiveIO::needsPassword(r.error) && m_retry) {
            emit passwordRequested(!m_pass.isEmpty());
            return; // setPassword() runs m_retry
        }
        m_retry = nullptr;
        d(r);
    });
    m_watcher->setFuture(QtConcurrent::run(work));
}

void ArchiveSession::cancel()
{
    m_cancel = true;
}

void ArchiveSession::setPassword(const QString& pw)
{
    {
        QMutexLocker lock(&m_mutex);
        m_pass = pw.toUtf8();
    }
    ++m_revision; // image URLs change, so failed previews load again
    emit passwordChanged();
    emit openedChanged();
    if (m_retry) {
        const auto again = m_retry;
        m_retry = nullptr;
        again();
    }
}

void ArchiveSession::dropPassword()
{
    m_retry = nullptr;
    setError(QCoreApplication::translate("ArchiveSession", "Ohne Passwort kann dieser Inhalt nicht gelesen werden."));
    emit jobFinished(QStringLiteral("password"), false, m_error);
}

void ArchiveSession::unlock(const QString& path)
{
    const QString file = m_path;
    const QByteArray pass = m_pass;
    run(QStringLiteral("unlock"), QString(),
        [file, pass, path]() {
            Result r;
            r.ok = backend()->readEntry(file, pass, path, 1, &r.data, &r.truncated, &r.error);
            return r;
        },
        [this](const Result& r) { emit jobFinished(QStringLiteral("unlock"), r.ok, r.ok ? QString() : friendly(r.error)); },
        [this, path]() { unlock(path); });
}

bool ArchiveSession::fileExists(const QString& path) const
{
    return backend()->exists({ path }).value(0);
}

QString ArchiveSession::folderOf(const QString& path) const
{
    return QFileInfo(path).absolutePath();
}

QString ArchiveSession::fileNameOf(const QString& path) const
{
    return QFileInfo(path).fileName();
}

QString ArchiveSession::baseNameOf(const QString& path) const
{
    const QFileInfo fi(path);
    return fi.isDir() ? fi.fileName() : archiveBase(fi.fileName());
}

// ------------------------------------------------------------------ open

bool ArchiveSession::onlyReading() const
{
    return m_job == QLatin1String("list") || m_job == QLatin1String("text") || m_job == QLatin1String("unlock");
}

bool ArchiveSession::open(const QString& path)
{
    if (m_busy && !onlyReading())
        return false;
    QString p = path;
    if (p.startsWith(QLatin1String("file://")))
        p = QUrl(p).toLocalFile();
    {
        QMutexLocker lock(&m_mutex);
        m_path = QFileInfo(p).absoluteFilePath();
        m_pass.clear();
    }
    emit passwordChanged();
    m_listed = false;
    m_entries.clear();
    m_index.clear();
    m_children.clear();
    m_info = ArchiveIO::Info();
    setError(QString());
    emit openedChanged();
    if (m_busy) { // the list starts when the old job has stopped
        m_discard = true;
        m_cancel = true;
    } else {
        relist(QStringLiteral("list"), QString());
    }
    return true;
}

void ArchiveSession::close()
{
    if (m_busy) {
        m_discard = onlyReading();
        cancel();
    }
    {
        QMutexLocker lock(&m_mutex);
        m_path.clear();
        m_pass.clear();
    }
    m_listed = false;
    m_entries.clear();
    m_index.clear();
    m_children.clear();
    setError(QString());
    emit openedChanged();
}

void ArchiveSession::relist(const QString& kind, const QString& message)
{
    const QString file = m_path;
    const QByteArray pass = m_pass;
    const auto progress = progressFn();
    run(QStringLiteral("list"), QCoreApplication::translate("ArchiveSession", "Lese Archiv …"),
        [file, pass, progress]() {
            Result r;
            r.ok = backend()->list(file, pass, &r.entries, &r.info, &r.error, progress);
            return r;
        },
        [this, kind, message](const Result& r) {
            if (!r.ok) {
                setError(friendly(r.error));
                emit jobFinished(kind, false, m_error);
                return;
            }
            applyListing(r);
            if (kind == QLatin1String("list"))
                addRecent(m_path);
            emit jobFinished(kind, true, message);
        },
        [this, kind, message]() { relist(kind, message); });
}

void ArchiveSession::applyListing(const Result& r)
{
    m_entries = r.entries;
    m_info = r.info;
    m_index.clear();
    m_children.clear();
    m_fileCount = m_folderCount = 0;
    m_totalSize = 0;
    for (int i = 0; i < m_entries.size(); ++i) {
        const ArchiveIO::Entry& e = m_entries.at(i);
        m_index.insert(e.path, i);
        m_children[parentOf(e.path)].append(e.path);
        if (e.dir) {
            ++m_folderCount;
        } else {
            ++m_fileCount;
            m_totalSize += e.size;
        }
    }
    m_fileSize = QFileInfo(m_path).size();
    // checked once here: in root mode every check is a call to the helper
    QString why;
    m_rootWouldHelp = false;
    if (!ArchiveIO::canWrite(m_info, &why))
        m_readOnlyReason = why;
    else if (!backend()->writable(m_path) || !backend()->writable(QFileInfo(m_path).absolutePath()))
    {
        m_rootWouldHelp = !backend()->isRoot();
        m_readOnlyReason = backend()->isRoot() ? QCoreApplication::translate("ArchiveSession", "Die Datei oder ihr Ordner ist schreibgeschützt.")
                                               : QCoreApplication::translate("ArchiveSession", "Keine Schreibrechte für die Datei oder ihren Ordner. Im Root-Modus geht es vielleicht.");
    } else
        m_readOnlyReason.clear();
    m_listed = true;
    ++m_revision;
    emit openedChanged();
}

// ------------------------------------------------------------------ queries

QString ArchiveSession::parentOf(const QString& path) const
{
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? QString() : path.left(slash);
}

QVariantList ArchiveSession::folder(const QString& folder) const
{
    QStringList kids = m_children.value(folder);
    QCollator coll;
    coll.setNumericMode(true);
    coll.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(kids.begin(), kids.end(), [&](const QString& a, const QString& b) {
        const bool da = m_entries.at(m_index.value(a)).dir;
        const bool db = m_entries.at(m_index.value(b)).dir;
        if (da != db)
            return da;
        return coll.compare(lastPart(a), lastPart(b)) < 0;
    });
    QVariantList out;
    for (const QString& p : kids)
        out << entry(p);
    return out;
}

QVariantMap ArchiveSession::entry(const QString& path) const
{
    QVariantMap m;
    const auto it = m_index.find(path);
    if (it == m_index.end())
        return m;
    const ArchiveIO::Entry& e = m_entries.at(it.value());
    const QString n = lastPart(e.path);
    m.insert(QStringLiteral("name"), n);
    m.insert(QStringLiteral("path"), e.path);
    m.insert(QStringLiteral("dir"), e.dir);
    m.insert(QStringLiteral("size"), e.size);
    m.insert(QStringLiteral("mtime"), e.mtime > 0 ? QVariant(QDateTime::fromMSecsSinceEpoch(e.mtime * 1000)) : QVariant());
    m.insert(QStringLiteral("kind"), e.dir ? QStringLiteral("folder") : kindOf(n));
    m.insert(QStringLiteral("encrypted"), e.encrypted);
    m.insert(QStringLiteral("link"), e.link);
    m.insert(QStringLiteral("implicit"), e.implicitDir);
    m.insert(QStringLiteral("mode"), e.implicitDir ? QString() : modeString(e.mode, e.dir, e.symlink));
    m.insert(QStringLiteral("count"), e.dir ? m_children.value(e.path).size() : 0);
    return m;
}

bool ArchiveSession::exists(const QString& path) const
{
    return m_index.contains(path);
}

QStringList ArchiveSession::imagesIn(const QString& folder) const
{
    QStringList out;
    for (const QVariant& v : this->folder(folder)) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("kind")).toString() == QLatin1String("image"))
            out << m.value(QStringLiteral("path")).toString();
    }
    return out;
}

QString ArchiveSession::imageSource(const QString& path) const
{
    // hex keeps "/" and other characters away from the URL parser
    return QStringLiteral("image://archivar/%1/%2").arg(m_revision).arg(QString::fromLatin1(path.toUtf8().toHex()));
}

QString ArchiveSession::defaultExtractDir() const
{
    const QFileInfo fi(m_path);
    return fi.absolutePath() + QLatin1Char('/') + archiveBase(fi.fileName());
}

int ArchiveSession::conflicts(const QStringList& paths, const QString& strip, const QString& dest) const
{
    QStringList targets;
    for (const ArchiveIO::Entry& e : m_entries) {
        if (e.dir)
            continue;
        bool sel = paths.isEmpty();
        for (const QString& s : paths)
            sel = sel || ArchiveIO::isUnder(e.path, s);
        if (!sel)
            continue;
        const QString rel = (!strip.isEmpty() && ArchiveIO::isUnder(e.path, strip)) ? e.path.mid(strip.size() + 1) : e.path;
        targets << dest + QLatin1Char('/') + rel;
    }
    if (targets.isEmpty())
        return 0;
    // one question to the helper instead of one per file
    if (!backend()->exists({ dest }).value(0))
        return 0;
    int n = 0;
    for (bool b : backend()->exists(targets))
        n += b ? 1 : 0;
    return n;
}

int ArchiveSession::addConflicts(const QStringList& sources, const QString& target) const
{
    int n = 0;
    for (const QString& s : sources)
        if (m_index.contains(join(target, QFileInfo(s).fileName())))
            ++n;
    return n;
}

QString ArchiveSession::checkName(const QString& folder, const QString& name, const QString& except) const
{
    const QString n = name.trimmed();
    if (n.isEmpty())
        return QCoreApplication::translate("ArchiveSession", "Bitte einen Namen eingeben");
    if (n.contains(QLatin1Char('/')) || n == QLatin1String(".") || n == QLatin1String(".."))
        return QCoreApplication::translate("ArchiveSession", "Der Name darf kein „/“ enthalten");
    const QString p = join(folder, n);
    if (p != except && m_index.contains(p))
        return QCoreApplication::translate("ArchiveSession", "Diesen Namen gibt es hier schon");
    return QString();
}

QString ArchiveSession::kindOf(const QString& name)
{
    static const QStringList images = { "png", "jpg", "jpeg", "gif", "webp", "bmp", "tif", "tiff", "ico", "cur",
                                        "svg", "svgz", "pbm", "pgm", "ppm", "xbm", "xpm" };
    static const QStringList texts = { "txt", "md", "markdown", "rst", "json", "xml", "html", "htm", "xhtml", "css",
                                       "js", "mjs", "ts", "c", "h", "cpp", "hpp", "cc", "cxx", "hh", "py", "sh",
                                       "bash", "zsh", "pl", "pm", "rb", "go", "rs", "java", "kt", "kts", "qml",
                                       "pro", "pri", "spec", "desktop", "service", "ini", "conf", "cfg", "log",
                                       "csv", "tsv", "yaml", "yml", "toml", "diff", "patch", "srt", "vtt", "nfo",
                                       "tex", "bib", "sql", "gradle", "properties", "lua", "php", "cmake", "mk",
                                       "m3u", "m3u8", "pls", "cue", "gitignore", "gitattributes", "editorconfig",
                                       "license", "env", "plist", "svgtxt", "asc", "sig", "pem", "pub", "ts",
                                       "vcf", "ics", "lst", "list", "po", "pot", "ts", "rc", "bat", "cmd", "ps1",
                                       "awk", "sed", "dart", "swift", "scala", "hs", "el", "lisp", "clj", "erl",
                                       "ex", "exs", "r", "m", "mm", "s", "asm", "f90", "vb", "cs", "fs", "groovy" };
    static const QStringList plainNames = { "readme", "license", "licence", "copying", "makefile", "dockerfile",
                                            "changelog", "authors", "news", "todo", "install", "notice",
                                            "cmakelists.txt", "rules", "control", "changes" };
    static const QStringList audio = { "mp3", "ogg", "oga", "opus", "flac", "wav", "m4a", "aac", "wma", "mid", "midi", "sf2" };
    static const QStringList video = { "mp4", "mkv", "webm", "avi", "mov", "m4v", "mpg", "mpeg", "ts", "3gp", "flv", "wmv" };
    static const QStringList docs = { "pdf", "odt", "ods", "odp", "doc", "docx", "xls", "xlsx", "ppt", "pptx", "rtf", "epub" };

    const QString lower = name.toLower();
    const int dot = lower.lastIndexOf(QLatin1Char('.'));
    const QString ext = dot >= 0 ? lower.mid(dot + 1) : QString();
    if (images.contains(ext))
        return QStringLiteral("image");
    if (isArchiveName(lower))
        return QStringLiteral("archive");
    if (texts.contains(ext) || plainNames.contains(lower) || (dot <= 0 && plainNames.contains(lower.section(QLatin1Char('.'), 0, 0))))
        return QStringLiteral("text");
    if (audio.contains(ext))
        return QStringLiteral("audio");
    if (video.contains(ext))
        return QStringLiteral("video");
    if (ext == QLatin1String("pdf"))
        return QStringLiteral("pdf");
    if (docs.contains(ext))
        return QStringLiteral("document");
    if (ext == QLatin1String("apk"))
        return QStringLiteral("apk");
    if (ext == QLatin1String("rpm"))
        return QStringLiteral("rpm");
    return QStringLiteral("other");
}

bool ArchiveSession::isArchiveName(const QString& name)
{
    const QString lower = name.toLower();
    for (const char* s : kSuffixes)
        if (lower.endsWith(QLatin1String(s)))
            return true;
    return false;
}

// ------------------------------------------------------------------ text

void ArchiveSession::loadText(const QString& path)
{
    const QString file = m_path;
    const QByteArray pass = m_pass;
    run(QStringLiteral("text"), QString(),
        [file, pass, path]() {
            Result r;
            r.ok = backend()->readEntry(file, pass, path, kTextLimit, &r.data, &r.truncated, &r.error);
            return r;
        },
        [this, path](const Result& r) {
            if (!r.ok) {
                emit textReady(path, QString(), false, false, friendly(r.error));
                return;
            }
            const QByteArray head = r.data.left(8000);
            if (head.contains('\0')) {
                emit textReady(path, hexDump(r.data), r.data.size() > 16 * 1024 || r.truncated, true, QString());
                return;
            }
            QTextCodec::ConverterState state;
            QString text = QTextCodec::codecForName("UTF-8")->toUnicode(r.data.constData(), r.data.size(), &state);
            // a cut through a multi-byte character at the end is fine
            if (state.invalidChars > (r.truncated ? 1 : 0))
                text = QTextCodec::codecForName("Windows-1252")->toUnicode(r.data);
            if (text.startsWith(QChar(0xFEFF)))
                text.remove(0, 1);
            emit textReady(path, text, r.truncated, false, QString());
        },
        [this, path]() { loadText(path); });
}

// ------------------------------------------------------------------ extract

void ArchiveSession::extract(const QStringList& paths, const QString& strip, const QString& dest, bool overwrite)
{
    const QString file = m_path;
    const QByteArray pass = m_pass;
    const auto progress = progressFn();
    run(QStringLiteral("extract"), QCoreApplication::translate("ArchiveSession", "Entpacke …"),
        [=]() {
            Result r;
            r.ok = backend()->extract(file, pass, paths, strip, dest, overwrite, progress, &r.extracted, &r.error);
            return r;
        },
        [this, dest](const Result& r) {
            if (!r.ok) {
                emit jobFinished(QStringLiteral("extract"), false, friendly(r.error));
                return;
            }
            QString msg = r.extracted.written == 1 ? QCoreApplication::translate("ArchiveSession", "1 Datei entpackt")
                                                   : QCoreApplication::translate("ArchiveSession", "%1 Dateien entpackt").arg(r.extracted.written);
            if (r.extracted.skipped > 0)
                msg += QCoreApplication::translate("ArchiveSession", ", %1 vorhandene übersprungen").arg(r.extracted.skipped);
            emit jobFinished(QStringLiteral("extract"), true, msg + QStringLiteral(" (%1)").arg(dest));
        },
        [=]() { extract(paths, strip, dest, overwrite); });
}

void ArchiveSession::openExternally(const QString& path)
{
    const QString file = m_path;
    const QByteArray pass = m_pass;
    const QString dest = QStringLiteral("%1/open/%2/%3").arg(cacheDir()).arg(::getpid()).arg(++m_openCounter);
    const QString root = cacheDir() + QStringLiteral("/open");
    const QString strip = parentOf(path);
    const auto progress = progressFn();
    if (m_info.encrypted)
        m_secretDirs << dest;
    run(QStringLiteral("open"), QCoreApplication::translate("ArchiveSession", "Bereite %1 vor …").arg(lastPart(path)),
        [=]() {
            Result r;
            QDir().mkpath(dest);
            QFile::setPermissions(root, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            r.ok = backend()->extract(file, pass, { path }, strip, dest, true, progress, &r.extracted, &r.error);
            return r;
        },
        [this, dest, path](const Result& r) {
            if (!r.ok) {
                emit jobFinished(QStringLiteral("open"), false, friendly(r.error));
                return;
            }
            const QString local = dest + QLatin1Char('/') + lastPart(path);
            const bool ok = QDesktopServices::openUrl(QUrl::fromLocalFile(local));
            emit jobFinished(QStringLiteral("open"), ok, ok ? QString() : QCoreApplication::translate("ArchiveSession", "Keine App für diesen Dateityp gefunden"));
        },
        [this, path]() { openExternally(path); });
}

// ------------------------------------------------------------------ change

void ArchiveSession::rewrite(const QString& kind, const QString& text, const ArchiveIO::Changes& c, const QString& okMessage)
{
    const QString file = m_path;
    const QByteArray pass = m_pass;
    const auto progress = progressFn();
    run(kind, text,
        [=]() {
            Result r;
            r.ok = backend()->rewrite(file, pass, c, progress, &r.error);
            return r;
        },
        [this, kind, okMessage](const Result& r) {
            if (!r.ok) {
                emit jobFinished(kind, false, friendly(r.error));
                return;
            }
            relist(kind, okMessage);
            if (!r.error.isEmpty())
                emit jobFinished(QStringLiteral("note"), true, r.error);
        },
        [=]() { rewrite(kind, text, c, okMessage); });
}

void ArchiveSession::remove(const QStringList& paths)
{
    ArchiveIO::Changes c;
    c.remove = paths;
    rewrite(QStringLiteral("remove"), QCoreApplication::translate("ArchiveSession", "Lösche …"), c,
            paths.size() == 1 ? QCoreApplication::translate("ArchiveSession", "„%1“ gelöscht").arg(lastPart(paths.first()))
                              : QCoreApplication::translate("ArchiveSession", "%1 Einträge gelöscht").arg(paths.size()));
}

void ArchiveSession::rename(const QString& path, const QString& newName)
{
    ArchiveIO::Changes c;
    const QString target = join(parentOf(path), newName.trimmed());
    if (target == path)
        return;
    c.rename.insert(path, target);
    rewrite(QStringLiteral("rename"), QCoreApplication::translate("ArchiveSession", "Benenne um …"), c, QCoreApplication::translate("ArchiveSession", "Umbenannt in „%1“").arg(newName.trimmed()));
}

void ArchiveSession::makeFolder(const QString& folder, const QString& name)
{
    ArchiveIO::Changes c;
    c.newFolders << join(folder, name.trimmed());
    rewrite(QStringLiteral("folder"), QCoreApplication::translate("ArchiveSession", "Lege Ordner an …"), c, QCoreApplication::translate("ArchiveSession", "Ordner „%1“ angelegt").arg(name.trimmed()));
}

void ArchiveSession::addFiles(const QStringList& sources, const QString& target)
{
    ArchiveIO::Changes c;
    c.addSources = sources;
    c.addTarget = target;
    rewrite(QStringLiteral("add"), QCoreApplication::translate("ArchiveSession", "Füge hinzu …"), c,
            sources.size() == 1 ? QCoreApplication::translate("ArchiveSession", "„%1“ hinzugefügt").arg(QFileInfo(sources.first()).fileName())
                                : QCoreApplication::translate("ArchiveSession", "%1 Einträge hinzugefügt").arg(sources.size()));
}

void ArchiveSession::create(const QString& dest, const QString& format, const QStringList& sources, const QString& password)
{
    const QByteArray pw = password.toUtf8();
    const auto progress = progressFn();
    run(QStringLiteral("create"), QCoreApplication::translate("ArchiveSession", "Packe …"),
        [=]() {
            Result r;
            r.ok = backend()->create(dest, format, sources, pw, progress, &r.error);
            return r;
        },
        [this, dest](const Result& r) {
            emit jobFinished(QStringLiteral("create"), r.ok, r.ok ? dest : friendly(r.error));
            if (r.ok && !r.error.isEmpty())
                emit jobFinished(QStringLiteral("note"), true, r.error);
        },
        nullptr);
}

// ------------------------------------------------------------------ files on disk

void ArchiveSession::transferFile(const QString& path, const QString& destDir, bool move)
{
    const QString name = lastPart(path);
    const QString kind = move ? QStringLiteral("filemove") : QStringLiteral("filecopy");
    const auto progress = progressFn();
    run(kind, (move ? QCoreApplication::translate("ArchiveSession", "Verschiebe „%1“ …") : QCoreApplication::translate("ArchiveSession", "Kopiere „%1“ …")).arg(name),
        [=]() {
            Result r;
            r.ok = backend()->transfer(path, destDir, move, progress, &r.extra, &r.error);
            return r;
        },
        [=](const Result& r) {
            if (!r.ok) {
                emit jobFinished(kind, false, r.error);
                return;
            }
            if (move)
                fileGone(path, r.extra);
            const QString got = lastPart(r.extra);
            QString msg = (move ? QCoreApplication::translate("ArchiveSession", "„%1“ verschoben") : QCoreApplication::translate("ArchiveSession", "„%1“ kopiert")).arg(name);
            if (got != name)
                msg += QCoreApplication::translate("ArchiveSession", ", neuer Name: „%1“").arg(got);
            emit jobFinished(kind, true, msg);
        },
        nullptr);
}

void ArchiveSession::deleteFile(const QString& path)
{
    const auto progress = progressFn();
    run(QStringLiteral("filedelete"), QCoreApplication::translate("ArchiveSession", "Lösche „%1“ …").arg(lastPart(path)),
        [=]() {
            Result r;
            r.ok = backend()->removePath(path, progress, &r.error);
            return r;
        },
        [this, path](const Result& r) {
            if (r.ok)
                fileGone(path, QString());
            emit jobFinished(QStringLiteral("filedelete"), r.ok,
                             r.ok ? QCoreApplication::translate("ArchiveSession", "„%1“ gelöscht").arg(lastPart(path)) : r.error);
        },
        nullptr);
}

// ------------------------------------------------------------------ recent

static QSettings* settings()
{
    static QSettings s(ArchiveSession::settingsFile(), QSettings::IniFormat);
    return &s;
}

// The state of every listed file. Deleted ones are only hidden, so an entry
// comes back with its file; addRecent() drops them for good. The volume is
// noted while the file is there (see recentfiles.h).
static QVector<RecentFiles::State> recentStates(const QStringList& list)
{
    const QString key = QStringLiteral("recentVolumes");
    const QVariantMap old = settings()->value(key).toMap();
    const QVector<bool> there = backend()->exists(list);
    const QByteArray mounts = RecentFiles::mountTable();
    QVariantMap volumes;
    QVector<RecentFiles::State> out;
    for (int i = 0; i < list.size(); ++i) {
        const QString& p = list.at(i);
        const bool seen = there.value(i);
        const QString volume = seen ? RecentFiles::volumeOf(p, mounts) : old.value(p).toString();
        if (!volume.isEmpty())
            volumes.insert(p, volume);
        out << RecentFiles::stateOf(p, seen, backend()->isRoot(), volume, mounts);
    }
    if (volumes != old)
        settings()->setValue(key, volumes);
    return out;
}

void ArchiveSession::addRecent(const QString& path)
{
    const QStringList old = settings()->value(QStringLiteral("recent")).toStringList();
    const QVector<RecentFiles::State> states = recentStates(old);
    QStringList list;
    for (int i = 0; i < old.size(); ++i) {
        if (states.at(i) != RecentFiles::Gone)
            list << old.at(i);
    }
    list.removeAll(path);
    list.prepend(path);
    while (list.size() > 20)
        list.removeLast();
    settings()->setValue(QStringLiteral("recent"), list);
    emit recentChanged();
}

// A file or folder was moved or deleted: the recent list follows
void ArchiveSession::fileGone(const QString& path, const QString& movedTo)
{
    if (m_path == path || m_path.startsWith(path + QLatin1Char('/')))
        close(); // only left over from an archive page that is no longer shown
    const QStringList old = settings()->value(QStringLiteral("recent")).toStringList();
    QStringList list;
    for (const QString& p : old) {
        if (p != path && !p.startsWith(path + QLatin1Char('/')))
            list << p;
        else if (!movedTo.isEmpty())
            list << movedTo + p.mid(path.size());
    }
    if (list == old)
        return;
    settings()->setValue(QStringLiteral("recent"), list);
    emit recentChanged();
}

void ArchiveSession::forgetRecent(const QString& path)
{
    QStringList list = settings()->value(QStringLiteral("recent")).toStringList();
    list.removeAll(path);
    settings()->setValue(QStringLiteral("recent"), list);
    emit recentChanged();
}

// Empties the list, with the volumes noted for its entries
void ArchiveSession::clearRecent()
{
    settings()->remove(QStringLiteral("recent"));
    settings()->remove(QStringLiteral("recentVolumes"));
    emit recentChanged();
}

QVariantList ArchiveSession::recent() const
{
    QVariantList out;
    const QStringList list = settings()->value(QStringLiteral("recent")).toStringList();
    const QVector<RecentFiles::State> states = recentStates(list);
    for (int i = 0; i < list.size(); ++i) {
        if (states.at(i) == RecentFiles::Gone)
            continue;
        const QString& p = list.at(i);
        const QFileInfo fi(p);
        QVariantMap m;
        m.insert(QStringLiteral("path"), p);
        m.insert(QStringLiteral("name"), fi.fileName());
        m.insert(QStringLiteral("folder"), fi.absolutePath());
        m.insert(QStringLiteral("exists"), states.at(i) == RecentFiles::There);
        m.insert(QStringLiteral("size"), fi.size());
        out << m;
    }
    return out;
}

// ------------------------------------------------------------------ root

bool ArchiveSession::rootMode() const
{
    return backend()->isRoot();
}

void ArchiveSession::startRoot(const QString& password)
{
    if (m_rootStarting || rootMode() || m_busy)
        return;
    m_rootStarting = true;
    emit rootModeChanged();
    auto* watcher = new QFutureWatcher<RootLaunch>(this);
    connect(watcher, &QFutureWatcher<RootLaunch>::finished, this, [this, watcher]() {
        const RootLaunch launch = watcher->result();
        watcher->deleteLater();
        m_rootStarting = false;
        if (!launch.ok) {
            emit rootModeChanged();
            emit rootFailed(launch.error);
            return;
        }
        auto remote = std::make_shared<RemoteBackend>(launch);
        RemoteBackend* raw = remote.get();
        connect(raw, &RemoteBackend::died, this, [this, raw]() {
            // only if it is still the one in use (stopRoot closes it on purpose)
            if (backend().get() != raw)
                return;
            setBackend(nullptr);
            emit rootModeChanged();
            emit rootFailed(QCoreApplication::translate("ArchiveSession", "Der Root-Hilfsprozess wurde beendet. Archivar arbeitet wieder als normaler Benutzer."));
        }, Qt::QueuedConnection);
        setBackend(remote);
        emit rootModeChanged();
        emit recentChanged();
        if (!m_path.isEmpty())
            relist(QStringLiteral("root"), QString());
    });
    auto pw = std::make_shared<QByteArray>(password.toUtf8());
    watcher->setFuture(QtConcurrent::run([pw]() {
        const RootLaunch r = launchRootHelper(*pw);
        pw->fill('\0');
        return r;
    }));
}

void ArchiveSession::stopRoot()
{
    if (!rootMode() || m_busy)
        return;
    setBackend(nullptr); // the helper ends when the last holder lets go
    emit rootModeChanged();
    emit recentChanged();
    if (!m_path.isEmpty())
        relist(QStringLiteral("root"), QString());
}
