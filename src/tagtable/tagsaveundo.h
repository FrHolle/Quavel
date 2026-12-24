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

#include <optional>

#include <QtGlobal>
#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QUrl>

#include "core/song.h"

// Takes back the last saving of the tag table: what was written to a file, and what it had before.
// The previous tags are the text tags of the file itself, since the fields of the tag table don't have everything, like the full date or each of several values.
namespace TagSaveUndo {

using Properties = QMap<QString, QStringList>;

// A cover file or LRC file which was written or deleted.
struct FileChange {
  QString filename;
  bool existed = false;
  QByteArray before;
  // Set when a link was deleted, its target is kept.
  QString link_target;
  bool exists = false;
  QByteArray after_hash;
};

struct LyricsChange {
  bool changed = false;
  // The lyrics of the song in the collection, with where they are stored.
  QString before;
  QString after;
  Song::StorageType storage_before = Song::StorageType::None;
  Song::StorageType storage_after = Song::StorageType::None;
  qint64 lrc_mtime_before = 0;
  qint64 lrc_mtime_after = 0;
  // The lyrics in the tag of the file, only when it was written.
  bool tag_written = false;
  QString tag_before;
  QString tag_after;
  std::optional<FileChange> lrc_file;
};

// The covers of the song which are not embedded in the file.
struct Art {
  Art() = default;
  explicit Art(const Song &song) : manual(song.art_manual()), automatic(song.art_automatic()), automatic_mtime(song.art_automatic_mtime()), unset(song.art_unset()) {}
  void ApplyTo(Song *song) const;
  bool operator==(const Art &other) const { return manual == other.manual && automatic == other.automatic && unset == other.unset; }
  bool operator!=(const Art &other) const { return !(*this == other); }
  QUrl manual;
  QUrl automatic;
  qint64 automatic_mtime = 0;
  bool unset = false;
};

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
  // The version of the ID3v2 tag, 0 when it was not changed.
  int id3v2_before = 0;
  int id3v2_after = 0;
  // The play statistics are reset in the collection.
  bool statistics_reset = false;
  uint playcount_before = 0;
  uint file_playcount_before = 0;
  uint skipcount_before = 0;
  qint64 lastplayed_before = -1;
  // The embedded cover, empty when the file didn't have one.
  bool cover_changed = false;
  QByteArray cover_before;
  QByteArray cover_after_hash;
  bool art_changed = false;
  Art art_before;
  Art art_after;
  LyricsChange lyrics;
  LyricsChange synced_lyrics;
  // The LRC file which was renamed with the file.
  QString lrc_old_filename;
  QString lrc_new_filename;
  // To find out whether it's still the same file, the size and the time change with every writing, the audio doesn't.
  qint64 size = 0;
  qint64 modified = 0;
  qint64 length_nanosec = 0;
  int samplerate = 0;

  bool renamed() const { return old_url != new_url; }
  bool tags_changed() const { return before != after || rating_changed || id3v2_before != id3v2_after || statistics_reset; }
  bool lyrics_changed() const { return lyrics.changed || synced_lyrics.changed; }
  bool empty() const { return !renamed() && !tags_changed() && !cover_changed && !art_changed && !lyrics_changed(); }
};

// Keeps only the tags which are different in the two maps.
void KeepChanged(Properties *before, Properties *after);

// Keeps only the tags as they are in the file, see TaggerTagLib::ReadRawTags().
void KeepRawTags(Properties *properties);

// The names of the tags for messages.
QStringList KeyNames(const QStringList &keys);

// Sets the size and the time of the file as it is now.
void SetFileState(Item *item);

// The text tag with the rating, which is only taken back with the rating.
extern const char kRatingTag[];
// The rating in the tags as they are in the file.
extern const char kRawRatingTag[];

// Sets the previous values of the tags which still have the values which were written, returns their keys.
// Tags which were changed by something else since are kept, their keys are added to skipped.
QStringList Restore(const Item &item, Properties *properties, QStringList *skipped);

// Returns whether the file is one of the other files, which can happen when files were renamed by something else, like when the names of two files were swapped.
bool IsOtherFile(const Item &item, const QList<Item> &items);

// Renames the file back within its directory, never replaces an existing file.
// Returns an error, or an empty string when it was renamed.
QString RenameBack(const Item &item);

// The SHA-256 hash of the data, empty for no data.
QByteArray DataHash(const QByteArray &data);

// The file as it is before writing or deleting it, only regular files up to the size limit of covers are kept, otherwise nothing.
std::optional<FileChange> FileBefore(const QString &filename);

// Sets the file as it is after writing or deleting it.
void SetFileAfter(FileChange *change);

// Writes the previous file again, or deletes the file when there was none.
// Only when the file was not changed by something else since, returns an error, or an empty string.
QString RestoreFile(const FileChange &change);

}  // namespace TagSaveUndo

#endif  // TAGSAVEUNDO_H
