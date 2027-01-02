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

#ifndef SERVERSYNCSTATE_H
#define SERVERSYNCSTATE_H

#include <QtGlobal>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

// What the sync knows about one server and user, another server or user has its own state, so pending changes are never sent to the wrong one.
// The file doesn't have the address, the username or the password.
class ServerSyncState {
 public:
  enum class Content { Positions, Ratings, Favorites, Queue, Playlists };

  // The rating given on this device and the value the server got for it, which can be rounded.
  struct Rating {
    float rating = 0.0F;
    int sent = 0;
    bool pending = false;
  };
  struct PlaylistEdit {
    QStringList base;
    QStringList mine;
    bool operator==(const PlaylistEdit &other) const { return base == other.base && mine == other.mine; }
  };
  // The songs of a playlist as last seen here, deleted_ms is set when it was deleted on the server.
  struct PlaylistCopy {
    QString id;
    QString name;
    QStringList song_ids;
    qint64 deleted_ms = 0;
  };

  static constexpr qint64 kKeepDeletedMsec = 30LL * 24 * 60 * 60 * 1000;

  // An empty filename keeps the state in memory.
  explicit ServerSyncState(const QString &filename = QString());

  QString filename() const { return filename_; }

  bool IsActive(const Content content) const { return active_.contains(content); }
  bool has_active() const { return !active_.isEmpty(); }
  void SetActive(const Content content, const bool active);

  // ID of a played song on the server, a resume record only has the keys.
  QString SongId(const QString &key) const { return song_ids_.value(key); }
  void RememberSong(const QStringList &keys, const QString &song_id);

  const QMap<QString, qint64> &sent() const { return sent_; }
  void SetSent(const QMap<QString, qint64> &sent);
  // Songs with a position set by Quavel, for servers where a position has no comment.
  bool HasMark(const QString &song_id) const { return marks_.contains(song_id); }
  void SetMark(const QString &song_id, const bool mark);

  QMap<QString, Rating> PendingRatings() const;
  bool HasRating(const QString &song_id) const { return ratings_.contains(song_id); }
  void SetRating(const QString &song_id, const float rating);
  // A rating which was changed since stays pending.
  void RatingSent(const QString &song_id, const float rating, const int sent);
  // The rating to show for the value the server has, the exact one is kept as long as the server has the value that was sent for it.
  float ResolveRating(const QString &song_id, const int server_value, const float server_rating);

  const QMap<QString, bool> &pending_favorites() const { return favorites_; }
  void SetFavorite(const QString &song_id, const bool favorite);
  void FavoriteSent(const QString &song_id, const bool favorite);

  QString queue_sent() const { return queue_sent_; }
  void SetQueueSent(const QString &signature);
  qint64 queue_seen_ms() const { return queue_seen_ms_; }
  void SetQueueSeen(const qint64 changed_ms);

  const QMap<QString, PlaylistEdit> &playlist_edits() const { return edits_; }
  // The state before the first pending change stays the base.
  void EditPlaylist(const QString &id, const QStringList &base, const QStringList &mine);
  // Replaces the pending change if it's still old_edit, an edit without a change removes it.
  void ReplaceEdit(const QString &id, const PlaylistEdit &old_edit, const PlaylistEdit &new_edit);
  // Playlists of this device which show a playlist of the server, by their local ID.
  struct Connected {
    QString id;
    // What it had when it was the same as on the server.
    QStringList synced;
  };
  const QMap<int, Connected> &connected() const { return connected_; }
  void SetConnected(const int playlist_id, const Connected &connected);
  void RemoveConnected(const int playlist_id);
  void RememberPlaylist(const PlaylistCopy &copy);
  void ForgetPlaylist(const QString &id);
  // After all playlists were read, the missing ones were deleted.
  void PlaylistsSeen(const QSet<QString> &ids, const qint64 now_ms);
  QList<PlaylistCopy> DeletedPlaylists() const;

 private:
  void Load();
  void Save() const;

 private:
  QString filename_;
  QSet<Content> active_;
  QMap<QString, QString> song_ids_;
  QMap<QString, qint64> sent_;
  QSet<QString> marks_;
  QMap<QString, Rating> ratings_;
  QMap<QString, bool> favorites_;
  QString queue_sent_;
  qint64 queue_seen_ms_;
  QMap<QString, PlaylistEdit> edits_;
  QMap<QString, PlaylistCopy> playlists_;
  QMap<int, Connected> connected_;
};

#endif  // SERVERSYNCSTATE_H
