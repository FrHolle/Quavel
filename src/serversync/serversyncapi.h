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

#ifndef SERVERSYNCAPI_H
#define SERVERSYNCAPI_H

#include <functional>

#include <QtGlobal>
#include <QList>
#include <QString>
#include <QStringList>

#include "core/song.h"
#include "serversyncplan.h"
#include "serversyncstate.h"

// The requests of the sync to one kind of server. The callbacks are not called after the object is deleted or Abort() was called.
class ServerSyncApi {
 public:
  virtual ~ServerSyncApi() = default;

  struct Result {
    bool ok = false;
    // Error of the API or HTTP status, -1 without an answer.
    int code = -1;
    // The server can have done what was asked, only the answer is missing.
    bool unclear = false;
    // Never has the address, which can contain the login.
    QString error;
    // The server doesn't know the song or playlist.
    bool not_found = false;
    // The server doesn't know the request.
    bool unsupported = false;
    // The server answered, but didn't do what it should, trying again would not help.
    bool rejected = false;
    // The answer has entries that can't be used here, or not everything.
    bool incomplete = false;
    // No connection or a refused login, other requests would fail too.
    bool StopsSync() const { return !ok && (code == -1 || code == 401 || code == 429 || (code >= 40 && code <= 44)); }
    static Result Ok() { Result result; result.ok = true; return result; }
  };
  using Done = std::function<void(const Result &result)>;
  template<typename T>
  using Receive = std::function<void(const Result &result, const T &value)>;

  struct SongInfo {
    QString song_id;
    // Value of the server and the rating from 0 to 1 for it.
    int server_rating = 0;
    float rating = 0.0F;
    // -1 when the server doesn't tell.
    int playcount = -1;
    qint64 played_ms = 0;
    bool favorite = false;
  };
  struct Queue {
    SongList songs;
    int index = 0;
    qint64 position_ms = 0;
    qint64 changed_ms = 0;
    QString changed_by;
  };
  struct Playlist {
    QString id;
    QString name;
    int song_count = 0;
    QString owner;
    bool read_only = false;
  };
  using PlaylistList = QList<Playlist>;
  // ID of each entry, for servers where songs in a playlist have one.
  struct PlaylistSongs {
    SongList songs;
    QStringList entry_ids;
    QStringList song_ids() const;
  };

  virtual bool Supports(const ServerSyncState::Content content) const = 0;
  // Whether requests can be sent, otherwise a login is started and the service tells when it's finished.
  virtual bool Ready() = 0;
  virtual void Abort() = 0;
  // Identifies server and user, empty when they aren't set.
  virtual QString account() const = 0;
  virtual QString server_name() const = 0;

  virtual bool has_comments() const = 0;
  virtual void GetPositions(const Receive<ServerSyncPlan::ServerPositionList> &receive) = 0;
  virtual void SetPosition(const QString &song_id, const qint64 position_ms, const qint64 heard_ms, const Done &done) = 0;
  virtual void RemovePosition(const QString &song_id, const Done &done) = 0;

  virtual void GetSong(const QString &song_id, const Receive<SongInfo> &receive) = 0;
  // Finds out whether the server has ratings, without changing one.
  virtual void CheckRatings(const Done &done) = 0;
  // The value that is sent for the rating.
  virtual int ServerRating(const float rating) const = 0;
  virtual void SetRating(const QString &song_id, const float rating, const Done &done) = 0;

  virtual void GetFavorites(const Receive<SongList> &receive) = 0;
  virtual void SetFavorite(const QString &song_id, const bool favorite, const Done &done) = 0;

  virtual void GetQueue(const Receive<Queue> &receive) = 0;
  virtual void SaveQueue(const ServerSyncPlan::Queue &queue, const Done &done) = 0;

  virtual void GetPlaylists(const Receive<PlaylistList> &receive) = 0;
  virtual void GetPlaylist(const QString &id, const Receive<PlaylistSongs> &receive) = 0;
  virtual void CreatePlaylist(const QString &name, const QStringList &song_ids, const Done &done) = 0;
  virtual void ChangePlaylist(const QString &id, const PlaylistSongs &current, const QStringList &target, const Done &done) = 0;
  virtual void RenamePlaylist(const QString &id, const QString &name, const Done &done) = 0;
  virtual void DeletePlaylist(const QString &id, const Done &done) = 0;
};

inline QStringList ServerSyncApi::PlaylistSongs::song_ids() const {
  QStringList ids;
  ids.reserve(songs.count());
  for (const Song &song : songs) ids << song.song_id();
  return ids;
}

#endif  // SERVERSYNCAPI_H
