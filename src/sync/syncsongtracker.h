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

#ifndef SYNCSONGTRACKER_H
#define SYNCSONGTRACKER_H

#include <QObject>
#include <QHash>
#include <QList>
#include <QSet>

#include "core/song.h"
#include "includes/shared_ptr.h"
#include "syncsongs.h"

class QTimer;
class CollectionBackend;

// Keeps SyncSongs up to date with the collection, so the earlier keys of a song are known after its tags or its file name changed, whoever changed
// them. Needed as soon as a content that refers to songs is synced, does nothing before Start().
class SyncSongTracker : public QObject {
  Q_OBJECT

 public:
  explicit SyncSongTracker(SyncSongs *songs, SyncState *state, const SharedPtr<CollectionBackend> collection_backend, QObject *parent = nullptr);

  // Reads the whole collection and follows its changes from then on.
  void Start();
  void Stop();
  // How long changes of the collection are gathered before they are taken in.
  void set_process_delay(const int msec) { process_delay_msec_ = msec; }
  // Whether the whole collection was read.
  bool ready() const { return ready_; }
  bool active() const { return active_; }
  // Whether the collection was requested, but isn't there yet.
  bool reading() const { return reading_; }

  // The id of a song of the collection, for storing something for it right now. Takes in the song when it's new. -1 for other songs.
  qint64 IdFor(const Song &song);

 Q_SIGNALS:
  void ReadingStarted();
  void Ready();
  // All songs as they are in the collection, in portions while it's read, then the ones that are new or changed. After SongsUpdated, before Ready.
  void SongsSeen(const SongList &songs);
  // Songs that are new, or have other keys, files or texts, or that are back in the collection.
  void SongsUpdated(const QList<qint64> &ids);

 private Q_SLOTS:
  void GotSongs(const SongList &songs, const int id);
  void SongsChanged(const SongList &songs);
  void SongsDeleted(const SongList &songs);
  void Process();

 private:
  void ReadCollection();

 private:
  SyncSongs *songs_;
  SyncState *state_;
  SharedPtr<CollectionBackend> collection_backend_;
  QTimer *timer_;
  int process_delay_msec_;
  bool active_;
  bool ready_;
  bool reading_;
  SongList scan_;       // The collection when it was read, as far as it isn't processed.
  qsizetype scan_pos_;
  QHash<int, Song> changed_;  // By collection id, what was changed or deleted last counts.
  QHash<int, Song> deleted_;
};

#endif  // SYNCSONGTRACKER_H
