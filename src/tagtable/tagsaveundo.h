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

#ifndef TAGSAVEUNDO_H
#define TAGSAVEUNDO_H

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QUrl>

// Takes back the last saving of the tag table: what was written to a file, and what it had before.
// The previous tags are the text tags of the file itself, since the fields of the tag table don't have everything, like the full date or each of several values.
namespace TagSaveUndo {

using Properties = QMap<QString, QStringList>;

struct Item {
  // The file before it was saved, and after it was saved, these are different when it was renamed.
  QUrl old_url;
  QUrl new_url;
  // Only the text tags which were changed, a tag the file didn't have is not in the map.
  Properties before;
  Properties after;
  // The rating is not only in the text tags, and it's in the collection too, where it can be different from the file.
  bool rating_changed = false;
  float rating_before = -1.0F;
  float rating_after = -1.0F;
  float file_rating_before = -1.0F;
  // To find out whether it's still the same file, the size and the time change with every writing, the audio doesn't.
  qint64 size = 0;
  qint64 modified = 0;
  qint64 length_nanosec = 0;
  int samplerate = 0;

  bool renamed() const { return old_url != new_url; }
  bool tags_changed() const { return before != after || rating_changed; }
  bool empty() const { return !renamed() && !tags_changed(); }
};

// Keeps only the tags which are different in the two maps.
void KeepChanged(Properties *before, Properties *after);

// Sets the size and the time of the file as it is now.
void SetFileState(Item *item);

// The text tag with the rating, which is only taken back with the rating.
extern const char kRatingTag[];

// Sets the previous values of the tags which still have the values which were written, returns their keys.
// Tags which were changed by something else since are kept, their keys are added to skipped.
QStringList Restore(const Item &item, Properties *properties, QStringList *skipped);

// Returns whether the file is one of the other files, which can happen when files were renamed by something else, like when the names of two files were swapped.
bool IsOtherFile(const Item &item, const QList<Item> &items);

// Renames the file back within its directory, never replaces an existing file.
// Returns an error, or an empty string when it was renamed.
QString RenameBack(const Item &item);

}  // namespace TagSaveUndo

#endif  // TAGSAVEUNDO_H
