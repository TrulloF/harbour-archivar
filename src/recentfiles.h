#pragma once
#include <QByteArray>
#include <QString>

// Tells a deleted file from one that is only out of reach (memory card taken
// out, network drive not mounted, no permission), for the recent list.
namespace RecentFiles {

enum State { There, Gone, Unreachable };

// The mount table, as in /proc/self/mounts
QByteArray mountTable();

// Mount point of the file system that holds the path, or would hold it: with
// a drive unmounted this is the file system below its mount point.
QString volumeOf(const QString& path, const QByteArray& mounts);

// seen: the backend in use (user or root helper) finds the file; root: it is
// the root helper; volume: what volumeOf() said while the file was there,
// empty if unknown
State stateOf(const QString& path, bool seen, bool root, const QString& volume, const QByteArray& mounts);

}
