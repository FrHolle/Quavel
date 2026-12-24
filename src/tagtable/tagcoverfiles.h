/*
 * Strawberry Music Player
 * Copyright 2026, Strawberrytag contributors
 *
 * Strawberry is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Strawberry is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Strawberry.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef TAGCOVERFILES_H
#define TAGCOVERFILES_H

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

#include "core/song.h"
#include "covermanager/confirmedcoverfiles.h"
#include "tagsaveundo.h"

// The cover files of one saving of the tag table. A file shared by several songs is only written or deleted once.
class TagCoverFiles {
 public:
  TagCoverFiles() = default;

  // Plans to write the cover file, returns false when another cover is written to the same file already.
  bool Plan(const QString &filename, const QByteArray &data);
  // The planned files which exist with another content, these are only replaced after asking.
  QStringList ExistingFiles() const;
  // The user doesn't want to replace these files.
  void Keep(const QStringList &filenames);

  enum class Result { Done, Kept, Failed };
  Result Write(const QString &filename, QString *error);
  // Deletes the cover file, only when the user confirmed deleting it and it was not changed since.
  Result Delete(const QString &filename, const Song::Source source, const ConfirmedCoverFiles &confirmed_files, QString *error);

  // Keeps the embedded cover to take the saving back, the same covers share their data. Returns false when there are too many covers to keep them all.
  bool KeepForUndo(QByteArray *data);

  const QSet<QString> &deleted_files() const { return deleted_files_; }
  const QList<TagSaveUndo::FileChange> &undo_files() const { return undo_files_; }
  // The number of covers which are too large to be taken back.
  int without_undo() const { return without_undo_; }

 private:
  static bool HasData(const QString &filename, const QByteArray &data);

  QMap<QString, QByteArray> planned_;
  QSet<QString> kept_;
  QHash<QString, Result> results_;
  QHash<QString, QString> errors_;
  QSet<QString> deleted_files_;
  QList<TagSaveUndo::FileChange> undo_files_;
  int without_undo_ = 0;
  // The embedded covers by their hash.
  QHash<QByteArray, QByteArray> undo_covers_;
  qint64 undo_size_ = 0;
};

#endif  // TAGCOVERFILES_H
