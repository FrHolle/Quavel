/*
 * Strawberry Music Player
 * Copyright 2027, Strawberrytag contributors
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

#ifndef SONGREF_H
#define SONGREF_H

#include <QtGlobal>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

class Song;

// How a file of the sync folder names a song (docs/sync-format-v1.md, "Song reference"): by the keys made from its tags and by the end of its path,
// each the current one first, then the earlier ones. So a device that still has the old tags or the old file name finds the song too.
class SongRef {
 public:
  SongRef() : length_ms(0) {}

  // Only the last ones are written to the sync folder.
  static constexpr int kMaxKeys = 8;
  static constexpr int kMaxFiles = 8;
  static constexpr int kMaxTextLength = 4096;

  QStringList keys;   // "mb:", "mbr:" and "meta:" keys of WorkKey.
  QStringList files;  // FileEnd(), only for telling songs with the same keys apart, never for opening a file.
  QString title;      // For showing a song that is missing here.
  QString artist;
  qint64 length_ms;

  // A reference needs a "meta:" key, every device can make that one.
  bool is_valid() const;
  bool operator==(const SongRef &other) const;
  bool operator!=(const SongRef &other) const { return !(*this == other); }

  // Adds the keys and files of an earlier state of the song behind the current ones.
  void AddEarlier(const QStringList &earlier_keys, const QStringList &earlier_files);

  // Writes at most kMaxKeys keys and kMaxFiles files. The current "meta:" key is always one of them.
  QJsonObject ToJson() const;
  // An invalid reference when the object is damaged or has too long texts.
  static SongRef FromJson(const QJsonObject &object);

  static SongRef FromSong(const Song &song);
  // The last two parts of a path, normalized like the keys: "album/01 song.mp3".
  static QString FileEnd(const QString &path);

  static bool IsMetaKey(const QString &key);
};

// Finds the songs of this device for the references of other devices. id is whatever the caller uses to identify a song.
class SongRefIndex {
 public:
  // Devices can read the length of the same file slightly differently.
  static constexpr qint64 kMaxLengthDifferenceMs = 3000;

  enum class Result {
    Found,
    Missing,    // No song of this device fits.
    Ambiguous,  // More than one song fits, or only one that can't be told for sure. Nothing may be applied then.
  };

  struct Match {
    Match() : result(Result::Missing), id(-1) {}
    Result result;
    qint64 id;                 // Only for Result::Found.
    QList<qint64> candidates;  // All songs that fit, in ascending order.
  };

  void Clear();
  // Adds a song, or replaces it. ref has its current and earlier keys.
  void Set(const qint64 id, const SongRef &ref);
  void Remove(const qint64 id);
  qsizetype count() const { return songs_.count(); }

  Match Find(const SongRef &ref) const;

 private:
  static QString IndexKey(const QString &key);
  static bool IsWeakKey(const QString &key);

 private:
  QHash<qint64, SongRef> songs_;
  QMultiHash<QString, qint64> by_key_;
};

#endif  // SONGREF_H
