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

#include "tagcoverfiles.h"

#include <optional>

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include "covermanager/albumcoverchoicecontroller.h"

namespace {
// All covers are kept in the memory until the next saving.
constexpr qint64 kMaxUndoSize = 512LL * 1024 * 1024;
}  // namespace

bool TagCoverFiles::KeepForUndo(QByteArray *data) {

  if (data->isEmpty()) return true;
  const QByteArray hash = TagSaveUndo::DataHash(*data);
  if (undo_covers_.contains(hash)) {
    *data = undo_covers_.value(hash);
    return true;
  }
  if (undo_size_ + data->size() > kMaxUndoSize) {
    ++without_undo_;
    return false;
  }
  undo_size_ += data->size();
  undo_covers_.insert(hash, *data);
  return true;

}

bool TagCoverFiles::HasData(const QString &filename, const QByteArray &data) {

  // Only a regular file of the same size is read, so a named pipe or a large file is never read.
  const QFileInfo fileinfo(filename);
  if (!fileinfo.isFile() || fileinfo.size() != data.size()) return false;
  QFile file(filename);
  return file.open(QIODevice::ReadOnly) && file.read(data.size() + 1) == data;

}

bool TagCoverFiles::Plan(const QString &filename, const QByteArray &data) {

  if (planned_.contains(filename)) return planned_.value(filename) == data;
  planned_.insert(filename, data);
  return true;

}

QStringList TagCoverFiles::ExistingFiles() const {

  QStringList filenames;
  for (QMap<QString, QByteArray>::const_iterator it = planned_.constBegin(); it != planned_.constEnd(); ++it) {
    const QFileInfo fileinfo(it.key());
    if ((fileinfo.exists() || fileinfo.isSymLink()) && !HasData(it.key(), it.value())) filenames << it.key();
  }
  return filenames;

}

void TagCoverFiles::Keep(const QStringList &filenames) {
  for (const QString &filename : filenames) kept_ << filename;
}

TagCoverFiles::Result TagCoverFiles::Write(const QString &filename, QString *error) {

  if (results_.contains(filename)) {
    *error = errors_.value(filename);
    return results_.value(filename);
  }

  Result result = Result::Done;
  const QByteArray data = planned_.value(filename);
  if (kept_.contains(filename)) {
    result = Result::Kept;
  }
  else if (!HasData(filename, data)) {
    std::optional<TagSaveUndo::FileChange> change = TagSaveUndo::FileBefore(filename);
    // QSaveFile discards the file if it is not committed, so an existing cover is not left truncated.
    QSaveFile file(filename);
    if (data.isEmpty() || !file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
      result = Result::Failed;
      errors_.insert(filename, QCoreApplication::translate("TagTableEditor", "Could not save the cover to %1").arg(filename));
    }
    else if (change) {
      // The cover is written through a link, the link is still there.
      change->link_target.clear();
      TagSaveUndo::SetFileAfter(&*change);
      undo_files_ << *change;
    }
    else {
      ++without_undo_;
    }
  }
  results_.insert(filename, result);
  *error = errors_.value(filename);
  return result;

}

TagCoverFiles::Result TagCoverFiles::Delete(const QString &filename, const Song::Source source, const ConfirmedCoverFiles &confirmed_files, QString *error) {

  if (deleted_files_.contains(filename)) return Result::Done;
  const QFileInfo fileinfo(filename);
  if (!fileinfo.exists() && !fileinfo.isSymLink()) return Result::Done;
  if (!AlbumCoverChoiceController::CanDeleteCoverFile(source, filename, confirmed_files)) {
    *error = QCoreApplication::translate("TagTableEditor", "The cover file %1 was not deleted, it changed since you confirmed deleting it.").arg(filename);
    return Result::Failed;
  }
  std::optional<TagSaveUndo::FileChange> change = TagSaveUndo::FileBefore(filename);
  QFile file(filename);
  if (!file.remove()) {
    *error = QCoreApplication::translate("TagTableEditor", "Failed to delete cover file %1: %2").arg(filename, file.errorString());
    return Result::Failed;
  }
  deleted_files_ << filename;
  if (change) {
    TagSaveUndo::SetFileAfter(&*change);
    undo_files_ << *change;
  }
  else {
    ++without_undo_;
  }
  return Result::Done;

}
