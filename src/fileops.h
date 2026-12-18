#ifndef FILEOPS_H
#define FILEOPS_H

// Copy, move and delete for the file browser (files and folders). Nothing is
// ever overwritten: a taken name becomes "name (2)". See CLAUDE.md for the rules.

#include "archiveio.h"

namespace FileOps {

// Why path must not be moved or deleted ("" = allowed): top-level system
// folders, home folders, and folders with something mounted in them
QString blocked(const QString& path);

// Copies or moves src into destDir. target gets the final path.
bool transfer(const QString& src, const QString& destDir, bool move,
              const ArchiveIO::Progress& progress, QString* target, QString* err);

// Deletes a file or a folder with its contents; links are not followed
bool remove(const QString& path, const ArchiveIO::Progress& progress, QString* err);

} // namespace FileOps

#endif
