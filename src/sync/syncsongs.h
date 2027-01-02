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

#ifndef SYNCSONGS_H
#define SYNCSONGS_H

#include <QtGlobal>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QUrl>

#include "core/song.h"
#include "songref.h"
#include "syncstate.h"

// The songs of this device as the sync knows them, in the table sync_songs of SyncState. Each has an id that is never used again and stays the
// same when the file is renamed or gets other tags, and remembers all its earlier keys and file names. Other modules can refer to this id in
// their own tables. Songs that disappear from the collection are kept: missing never means deleted.
class SyncSongs {
 public:
  explicit SyncSongs(SyncState *state);

  struct Entry {
    Entry() : id(-1), collection_id(-1) {}
    bool is_valid() const { return id != -1; }
    // Whether the song is in the collection now.
    bool is_present() const { return collection_id != -1; }
    qint64 id;
    QString uid;  // 32 random hex digits, names the song in the files of this device.
    SongRef ref;  // All keys and files, the current ones first.
    int collection_id;
    QString location;  // Url, with the beginning for the songs of a CUE sheet.
  };

  // Creates the table and reads it.
  bool Load(QString *error);

  // Tells that the collection has this song, now or still. Finds the entry of it, or makes one. Returns its id, -1 on error.
  // changed is set to whether the entry is new, or has other keys, files or texts now.
  // With same_id the collection reported the change, so its id still belongs to the same song.
  qint64 Observe(const Song &song, bool *changed = nullptr, const bool same_id = false);
  // The song isn't in the collection anymore.
  void Remove(const Song &song);
  // All songs of the collection: entries of others are marked as missing. Call it before Observe() for the songs, so a moved file finds its entry.
  void RemoveAllExcept(const SongList &songs);

  Entry entry(const qint64 id) const { return entries_.value(id); }
  bool HasCollectionId(const int collection_id) const { return by_collection_id_.contains(collection_id); }
  // The id for a song of the collection, -1 when it's unknown.
  qint64 IdOf(const Song &song) const;
  // The same by only one of both, for a file that was renamed a moment ago.
  qint64 IdOfCollectionId(const int collection_id) const { return collection_id == -1 ? -1 : by_collection_id_.value(collection_id, -1); }
  qint64 IdOfFile(const QUrl &url) const;
  QList<qint64> ids() const { return entries_.keys(); }

  // Searches only songs that are in the collection now.
  SongRefIndex::Match Find(const SongRef &ref) const { return present_.Find(ref); }

  static QString LocationOf(const Song &song);

 private:
  // Entries keep more than is written to the sync folder, but not without an end.
  static constexpr int kMaxEarlier = 64;

  static bool IsSameSong(const Entry &entry, const SongRef &ref);
  qint64 FindEntry(const Song &song, const SongRef &ref, const bool same_id) const;
  void Put(const Entry &entry);
  void SetMissing(const qint64 id, const bool forget_location);
  bool Save(const Entry &entry);

 private:
  SyncState *state_;
  QHash<qint64, Entry> entries_;
  QHash<QString, qint64> by_location_;
  QHash<int, qint64> by_collection_id_;
  SongRefIndex present_;
  SongRefIndex missing_;
};

#endif  // SYNCSONGS_H
