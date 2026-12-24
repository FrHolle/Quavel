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

#include "tagsaveundo.h"

#include <algorithm>
#include <utility>

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QSet>

namespace TagSaveUndo {

const char kRatingTag[] = "FMPS_RATING";

namespace {

struct FileState {
  qint64 size;
  qint64 modified;
};

FileState CurrentFileState(const QUrl &url) {

  const QFileInfo fileinfo(url.toLocalFile());
  return FileState{fileinfo.size(), fileinfo.lastModified().toMSecsSinceEpoch()};

}

}  // namespace

void KeepChanged(Properties *before, Properties *after) {

  const QStringList keys = before->keys();
  for (const QString &key : keys) {
    if (after->contains(key) && after->value(key) == before->value(key)) {
      before->remove(key);
      after->remove(key);
    }
  }

}

void SetFileState(Item *item) {

  const FileState state = CurrentFileState(item->new_url);
  item->size = state.size;
  item->modified = state.modified;

}

QStringList Restore(const Item &item, Properties *properties, QStringList *skipped) {

  QSet<QString> keys;
  for (Properties::const_iterator it = item.before.constBegin(); it != item.before.constEnd(); ++it) keys << it.key();
  for (Properties::const_iterator it = item.after.constBegin(); it != item.after.constEnd(); ++it) keys << it.key();
  if (item.rating_changed) keys.remove(QLatin1String(kRatingTag));
  QStringList sorted_keys = keys.values();
  sorted_keys.sort();

  QStringList restored;
  for (const QString &key : std::as_const(sorted_keys)) {
    if (properties->contains(key) != item.after.contains(key) || properties->value(key) != item.after.value(key)) {
      // It can have the previous value already.
      if (properties->contains(key) != item.before.contains(key) || properties->value(key) != item.before.value(key)) *skipped << key;
      continue;
    }
    if (item.before.contains(key)) {
      properties->insert(key, item.before.value(key));
    }
    else {
      properties->remove(key);
    }
    restored << key;
  }
  return restored;

}

bool IsOtherFile(const Item &item, const QList<Item> &items) {

  const FileState state = CurrentFileState(item.new_url);
  if (state.size == item.size && state.modified == item.modified) return false;
  return std::any_of(items.begin(), items.end(), [&item, &state](const Item &other) { return other.new_url != item.new_url && other.size == state.size && other.modified == state.modified; });

}

QString RenameBack(const Item &item) {

  const QFileInfo new_file(item.new_url.toLocalFile());
  const QFileInfo old_file(item.old_url.toLocalFile());
  if (old_file.absolutePath() != new_file.absolutePath()) {
    return QCoreApplication::translate("TagSaveUndo", "the previous name is in another folder");
  }
  // A link to a file which doesn't exist is a file too. On file systems which are not case sensitive the previous name can be the same file.
  if ((old_file.exists() || old_file.isSymLink()) && old_file.canonicalFilePath() != new_file.canonicalFilePath()) {
    return QCoreApplication::translate("TagSaveUndo", "the file %1 exists already").arg(old_file.fileName());
  }
  // QFile::rename() doesn't replace a file which was created in the meantime.
  QFile file(new_file.filePath());
  return file.rename(old_file.filePath()) ? QString() : file.errorString();

}

}  // namespace TagSaveUndo
