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

#ifndef JELLYFINSYNCAPI_H
#define JELLYFINSYNCAPI_H

#include <QtGlobal>
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QNetworkReply>
#include <QPair>
#include <QString>
#include <QStringList>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "jellyfin/jellyfinbaserequest.h"
#include "serversyncapi.h"

class JellyfinService;
class NetworkAccessManager;

// Jellyfin keeps no queue outside of a running session. It counts the plays itself from the playback reports, so the play count is never written.
class JellyfinSyncApi : public JellyfinBaseRequest, public ServerSyncApi {
  Q_OBJECT

 public:
  explicit JellyfinSyncApi(JellyfinService *service, const SharedPtr<NetworkAccessManager> network, QObject *parent = nullptr);
  ~JellyfinSyncApi() override;

  // The favorites of Jellyfin already have their own view and are changed there.
  bool Supports(const ServerSyncState::Content content) const override { return content != ServerSyncState::Content::Queue && content != ServerSyncState::Content::Favorites; }
  bool Ready() override;
  void Abort() override { AbortNetworkReplies(); }
  QString account() const override;
  QString server_name() const override;

  bool has_comments() const override { return false; }
  void GetPositions(const Receive<ServerSyncPlan::ServerPositionList> &receive) override;
  void SetPosition(const QString &song_id, const qint64 position_ms, const qint64 heard_ms, const Done &done) override;
  void RemovePosition(const QString &song_id, const Done &done) override;
  void GetSong(const QString &song_id, const Receive<SongInfo> &receive) override;
  void CheckRatings(const Done &done) override;
  // From 0 to 10, so half stars are exact.
  int ServerRating(const float rating) const override { return qRound(rating * 10.0F); }
  void SetRating(const QString &song_id, const float rating, const Done &done) override;
  void GetFavorites(const Receive<SongList> &receive) override { receive(Unsupported(), SongList()); }
  void SetFavorite(const QString &song_id, const bool favorite, const Done &done) override { Q_UNUSED(song_id) Q_UNUSED(favorite) done(Unsupported()); }
  void GetQueue(const Receive<Queue> &receive) override { receive(Unsupported(), Queue()); }
  void SaveQueue(const ServerSyncPlan::Queue &queue, const Done &done) override { Q_UNUSED(queue) done(Unsupported()); }
  void GetPlaylists(const Receive<PlaylistList> &receive) override;
  void GetPlaylist(const QString &id, const Receive<PlaylistSongs> &receive) override;
  void CreatePlaylist(const QString &name, const QStringList &song_ids, const Done &done) override;
  void ChangePlaylist(const QString &id, const PlaylistSongs &current, const QStringList &target, const Done &done) override;
  void RenamePlaylist(const QString &id, const QString &name, const Done &done) override;
  void DeletePlaylist(const QString &id, const Done &done) override;

  static Song ParseSong(const QJsonObject &item);
  static SongInfo ParseUserData(const QString &song_id, const QJsonObject &user_data);
  static ServerSyncPlan::ServerPositionList ParsePositions(const QJsonObject &response);

 private:
  static Result Unsupported();
  void Finish(QNetworkReply *reply, const Receive<QJsonObject> &receive);
  void GetPositionsPage(const ServerSyncPlan::ServerPositionList &positions, const int offset, const Receive<ServerSyncPlan::ServerPositionList> &receive);
  void GetPlaylistPage(const QString &id, const PlaylistSongs &playlist, const int offset, const Receive<PlaylistSongs> &receive);
  void AddToPlaylist(const QString &id, const QStringList &song_ids, const Done &done);
  void RemoveFromPlaylist(const QString &id, const QStringList &entry_ids, const Done &done);
  void MoveInPlaylist(const QString &id, const QStringList &entry_ids, const QList<QPair<int, int>> &moves, const Done &done);
};

#endif  // JELLYFINSYNCAPI_H
