#include "recentfiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <cerrno>
#include <sys/stat.h>

namespace RecentFiles {

QByteArray mountTable()
{
    QFile f(QStringLiteral("/proc/self/mounts"));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// the table writes blanks and the like as \040
static QByteArray unescaped(const QByteArray& s)
{
    QByteArray out;
    for (int i = 0; i < s.size(); ++i) {
        bool ok = false;
        const int c = s.at(i) == '\\' ? s.mid(i + 1, 3).toInt(&ok, 8) : 0;
        if (ok && i + 3 < s.size()) {
            out += char(c);
            i += 3;
        } else {
            out += s.at(i);
        }
    }
    return out;
}

// links resolved as far as the path exists
static QString resolved(const QString& path)
{
    const QString clean = QDir::cleanPath(path);
    QString head = clean;
    while (head.size() > 1) {
        const QString real = QFileInfo(head).canonicalFilePath();
        if (!real.isEmpty())
            return QDir::cleanPath(real + clean.mid(head.size()));
        head = head.left(qMax(1, head.lastIndexOf(QLatin1Char('/'))));
    }
    return clean;
}

QString volumeOf(const QString& path, const QByteArray& mounts)
{
    const QString p = resolved(path);
    QString best;
    for (const QByteArray& line : mounts.split('\n')) {
        const QList<QByteArray> fields = line.split(' ');
        if (fields.size() < 3)
            continue;
        const QString m = QFile::decodeName(unescaped(fields.at(1)));
        if (m.size() > best.size()
                && (m == QLatin1String("/") || p == m || p.startsWith(m + QLatin1Char('/'))))
            best = m;
    }
    return best;
}

State stateOf(const QString& path, bool seen, bool root, const QString& volume, const QByteArray& mounts)
{
    if (seen)
        return There;
    struct stat st;
    const int err = ::stat(QFile::encodeName(path).constData(), &st) == 0 ? 0 : errno;
    // only "no such file" is proof; where the user may not look, root's word
    // counts. Everything else is a disturbed drive (EIO, ENOTCONN, …).
    const bool missing = err == ENOENT || err == ENOTDIR || (root && err == EACCES);
    if (!missing || volume.isEmpty() || volumeOf(path, mounts) != volume)
        return Unreachable;
    return Gone;
}

}
