#ifndef DIRMODEL_H
#define DIRMODEL_H

// One folder of the file system for the built-in browser (open an archive,
// choose files to pack or add, choose where to extract).

#include <QAbstractListModel>
#include <QDateTime>
#include <QVector>

class DirModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(bool foldersOnly READ foldersOnly WRITE setFoldersOnly NOTIFY foldersOnlyChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(bool onlyHidden READ onlyHidden NOTIFY countChanged)
    Q_PROPERTY(bool readable READ readable NOTIFY folderChanged)
    Q_PROPERTY(bool writable READ writable NOTIFY folderChanged)

public:
    enum Roles { NameRole = Qt::UserRole + 1, PathRole, IsDirRole, SizeRole, ModifiedRole, IsArchiveRole, KindRole };

    explicit DirModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString folder() const { return m_folder; }
    void setFolder(const QString& f);
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool s);
    bool foldersOnly() const { return m_foldersOnly; }
    void setFoldersOnly(bool f);
    bool onlyHidden() const { return m_onlyHidden; } // looks empty, but has hidden entries
    bool readable() const { return m_readable; }
    bool writable() const { return m_writable; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE QString parentFolder() const;
    Q_INVOKABLE QString homePath() const;
    Q_INVOKABLE QVariantList places() const;
    Q_INVOKABLE QString makeFolder(const QString& name); // "" on success, else the error
    Q_INVOKABLE bool fileExists(const QString& path) const;
    Q_INVOKABLE QString fileName(const QString& path) const;
    Q_INVOKABLE QString folderOf(const QString& path) const;

signals:
    void folderChanged();
    void showHiddenChanged();
    void foldersOnlyChanged();
    void countChanged();

private:
    QString m_folder;
    bool m_showHidden = false;
    bool m_foldersOnly = false;
    struct Item {
        QString name;
        bool isDir;
        qint64 size;
        QDateTime modified;
    };
    QVector<Item> m_items;
    bool m_onlyHidden = false;
    bool m_readable = true;
    bool m_writable = true;
};

#endif
