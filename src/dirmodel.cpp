#include "dirmodel.h"
#include <QCoreApplication>
#include "archivesession.h"
#include "backend.h"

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
    const Item& it = m_items.at(index.row());
    switch (role) {
    case NameRole: return it.name;
    case PathRole: return m_folder == QLatin1String("/") ? QLatin1Char('/') + it.name : m_folder + QLatin1Char('/') + it.name;
    case IsDirRole: return it.isDir;
    case SizeRole: return it.size;
    case ModifiedRole: return it.modified;
    case IsArchiveRole: return !it.isDir && ArchiveSession::isArchiveName(it.name);
    case KindRole: return it.isDir ? QStringLiteral("folder") : ArchiveSession::kindOf(it.name);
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

void DirModel::refresh()
{
    // through the backend: in root mode the helper lists folders the user cannot read
    const auto b = backend();
    bool readable = false;
    const QVariantList list = b->dir(m_folder, m_showHidden, m_foldersOnly, &readable);
    const bool writable = b->writable(m_folder);
    m_onlyHidden = list.isEmpty() && readable && !m_showHidden
                   && !b->dir(m_folder, true, m_foldersOnly, nullptr).isEmpty();
    beginResetModel();
    m_items.clear();
    m_items.reserve(list.size());
    for (const QVariant& v : list) {
        const QVariantMap m = v.toMap();
        m_items.append({ m.value(QStringLiteral("name")).toString(), m.value(QStringLiteral("isDir")).toBool(),
                         m.value(QStringLiteral("size")).toLongLong(),
                         QDateTime::fromMSecsSinceEpoch(m.value(QStringLiteral("modified")).toLongLong()) });
    }
    endResetModel();
    emit countChanged();
    if (readable != m_readable || writable != m_writable) {
        m_readable = readable;
        m_writable = writable;
        emit folderChanged();
    }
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
    add(QCoreApplication::translate("DirModel", "Persönlich"), home, QStringLiteral("image://theme/icon-m-home"));
    add(QCoreApplication::translate("DirModel", "Downloads"), home + QStringLiteral("/Downloads"), QStringLiteral("image://theme/icon-m-downloads"));
    add(QCoreApplication::translate("DirModel", "Dokumente"), home + QStringLiteral("/Documents"), QStringLiteral("image://theme/icon-m-document"));
    add(QCoreApplication::translate("DirModel", "Bilder"), home + QStringLiteral("/Pictures"), QStringLiteral("image://theme/icon-m-image"));
    const QString media = QStringLiteral("/run/media/") + QDir::home().dirName();
    const QStringList cards = QDir(media).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& c : cards)
        add(cards.size() == 1 ? QCoreApplication::translate("DirModel", "Speicherkarte") : QCoreApplication::translate("DirModel", "Speicherkarte %1").arg(c.left(8)),
            media + QLatin1Char('/') + c, QStringLiteral("image://theme/icon-m-sd-card"));
    add(QCoreApplication::translate("DirModel", "Netzlaufwerke (Fernablage)"), home + QStringLiteral("/Remote"), QStringLiteral("image://theme/icon-m-cloud-download"));
    add(QCoreApplication::translate("DirModel", "Android"), home + QStringLiteral("/android_storage"), QStringLiteral("image://theme/icon-m-android"));
    add(QCoreApplication::translate("DirModel", "Gerät (/)"), QStringLiteral("/"), QStringLiteral("image://theme/icon-m-device"));
    return out;
}

QString DirModel::makeFolder(const QString& name)
{
    const QString n = name.trimmed();
    if (n.isEmpty() || n.contains(QLatin1Char('/')) || n == QLatin1String(".") || n == QLatin1String(".."))
        return QCoreApplication::translate("DirModel", "Ungültiger Name");
    const QString err = backend()->mkdir(m_folder == QLatin1String("/") ? QLatin1Char('/') + n : m_folder + QLatin1Char('/') + n);
    if (err.isEmpty())
        refresh();
    return err;
}

bool DirModel::fileExists(const QString& path) const
{
    return backend()->exists({ path }).value(0);
}

QString DirModel::fileName(const QString& path) const
{
    return QFileInfo(path).fileName();
}

QString DirModel::folderOf(const QString& path) const
{
    return QFileInfo(path).absolutePath();
}
