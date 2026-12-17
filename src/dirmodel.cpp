#include "dirmodel.h"
#include "archivesession.h"

#include <QCollator>
#include <QDateTime>
#include <QDir>

DirModel::DirModel(QObject* parent)
    : QAbstractListModel(parent)
    , m_folder(QDir::homePath())
{
    refresh();
}

int DirModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_items.size();
}

QVariant DirModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_items.size())
        return QVariant();
    const QFileInfo& fi = m_items.at(index.row());
    switch (role) {
    case NameRole: return fi.fileName();
    case PathRole: return fi.absoluteFilePath();
    case IsDirRole: return fi.isDir();
    case SizeRole: return fi.isDir() ? 0 : fi.size();
    case ModifiedRole: return fi.lastModified();
    case IsArchiveRole: return !fi.isDir() && ArchiveSession::isArchiveName(fi.fileName());
    case KindRole: return fi.isDir() ? QStringLiteral("folder") : ArchiveSession::kindOf(fi.fileName());
    default: return QVariant();
    }
}

QHash<int, QByteArray> DirModel::roleNames() const
{
    return { { NameRole, "name" }, { PathRole, "path" }, { IsDirRole, "isDir" }, { SizeRole, "size" },
             { ModifiedRole, "modified" }, { IsArchiveRole, "isArchive" }, { KindRole, "kind" } };
}

void DirModel::setFolder(const QString& f)
{
    QString p = QDir::cleanPath(f.isEmpty() ? QDir::homePath() : f);
    if (p == m_folder)
        return;
    m_folder = p;
    emit folderChanged();
    refresh();
}

void DirModel::setShowHidden(bool s)
{
    if (s == m_showHidden)
        return;
    m_showHidden = s;
    emit showHiddenChanged();
    refresh();
}

void DirModel::setFoldersOnly(bool f)
{
    if (f == m_foldersOnly)
        return;
    m_foldersOnly = f;
    emit foldersOnlyChanged();
    refresh();
}

bool DirModel::readable() const
{
    return QFileInfo(m_folder).isReadable();
}

bool DirModel::writable() const
{
    return QFileInfo(m_folder).isWritable();
}

void DirModel::refresh()
{
    beginResetModel();
    QDir::Filters filters = QDir::NoDotAndDotDot | QDir::AllDirs;
    if (!m_foldersOnly)
        filters |= QDir::Files;
    if (m_showHidden)
        filters |= QDir::Hidden | QDir::System;
    QFileInfoList list = QDir(m_folder).entryInfoList(filters, QDir::NoSort);
    QCollator coll;
    coll.setNumericMode(true);
    coll.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(list.begin(), list.end(), [&](const QFileInfo& a, const QFileInfo& b) {
        if (a.isDir() != b.isDir())
            return a.isDir();
        return coll.compare(a.fileName(), b.fileName()) < 0;
    });
    m_items = list.toVector();
    endResetModel();
    emit countChanged();
}

QString DirModel::parentFolder() const
{
    if (m_folder == QLatin1String("/"))
        return QString();
    return QFileInfo(m_folder).absolutePath();
}

QString DirModel::homePath() const
{
    return QDir::homePath();
}

QVariantList DirModel::places() const
{
    QVariantList out;
    auto add = [&](const QString& name, const QString& path, const QString& icon) {
        if (!QFileInfo(path).isDir())
            return;
        QVariantMap m;
        m.insert(QStringLiteral("name"), name);
        m.insert(QStringLiteral("path"), path);
        m.insert(QStringLiteral("icon"), icon);
        out << m;
    };
    const QString home = QDir::homePath();
    add(QStringLiteral("Persönlich"), home, QStringLiteral("image://theme/icon-m-home"));
    add(QStringLiteral("Downloads"), home + QStringLiteral("/Downloads"), QStringLiteral("image://theme/icon-m-downloads"));
    add(QStringLiteral("Dokumente"), home + QStringLiteral("/Documents"), QStringLiteral("image://theme/icon-m-document"));
    add(QStringLiteral("Bilder"), home + QStringLiteral("/Pictures"), QStringLiteral("image://theme/icon-m-image"));
    const QString media = QStringLiteral("/run/media/") + QDir::home().dirName();
    const QStringList cards = QDir(media).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& c : cards)
        add(cards.size() == 1 ? QStringLiteral("Speicherkarte") : QStringLiteral("Speicherkarte %1").arg(c.left(8)),
            media + QLatin1Char('/') + c, QStringLiteral("image://theme/icon-m-sd-card"));
    add(QStringLiteral("Netzlaufwerke (Fernablage)"), home + QStringLiteral("/Remote"), QStringLiteral("image://theme/icon-m-cloud-download"));
    add(QStringLiteral("Android"), home + QStringLiteral("/android_storage"), QStringLiteral("image://theme/icon-m-android"));
    add(QStringLiteral("Gerät (/)"), QStringLiteral("/"), QStringLiteral("image://theme/icon-m-device"));
    return out;
}

QString DirModel::makeFolder(const QString& name)
{
    const QString n = name.trimmed();
    if (n.isEmpty() || n.contains(QLatin1Char('/')) || n == QLatin1String(".") || n == QLatin1String(".."))
        return QStringLiteral("Ungültiger Name");
    QDir d(m_folder);
    if (d.exists(n))
        return QStringLiteral("Diesen Namen gibt es hier schon");
    if (!d.mkdir(n))
        return QStringLiteral("Ordner kann hier nicht angelegt werden");
    refresh();
    return QString();
}

bool DirModel::fileExists(const QString& path) const
{
    return QFileInfo::exists(path);
}

QString DirModel::fileName(const QString& path) const
{
    return QFileInfo(path).fileName();
}

QString DirModel::folderOf(const QString& path) const
{
    return QFileInfo(path).absolutePath();
}
