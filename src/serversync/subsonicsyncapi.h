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

#ifndef SUBSONICSYNCAPI_H
#define SUBSONICSYNCAPI_H

#include <functional>

#include <QtGlobal>
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QNetworkReply>
#include <QString>
#include <QStringList>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "subsonic/subsonicbaserequest.h"
#include "serversyncapi.h"

class SubsonicService;
class NetworkAccessManager;

class SubsonicSyncApi : public SubsonicBaseRequest, public ServerSyncApi {
  Q_OBJECT

 public:
  explicit SubsonicSyncApi(SubsonicService *service, const SharedPtr<NetworkAccessManager> network, QObject *parent = nullptr);
  ~SubsonicSyncApi() override;

  bool Supports(const ServerSyncState::Content content) const override { Q_UNUSED(content) return true; }
  bool Ready() override;
  void Abort() override;
  QString account() const override;
  QString server_name() const override;

  bool has_comments() const override { return true; }
  void GetPositions(const Receive<ServerSyncPlan::ServerPositionList> &receive) override;
  void SetPosition(const QString &song_id, const qint64 position_ms, const qint64 heard_ms, const Done &done) override;
  void RemovePosition(const QString &song_id, const Done &done) override;
  void GetSong(const QString &song_id, const Receive<SongInfo> &receive) override;
  void CheckRatings(const Done &done) override;
  int ServerRating(const float rating) const override { return ServerSyncPlan::WholeStars(rating); }
  void SetRating(const QString &song_id, const float rating, const Done &done) override;
  void GetFavorites(const Receive<SongList> &receive) override;
  void SetFavorite(const QString &song_id, const bool favorite, const Done &done) override;
  void GetQueue(const Receive<Queue> &receive) override;
  void SaveQueue(const ServerSyncPlan::Queue &queue, const Done &done) override;
  void GetPlaylists(const Receive<PlaylistList> &receive) override;
  void GetPlaylist(const QString &id, const Receive<PlaylistSongs> &receive) override;
  void CreatePlaylist(const QString &name, const QStringList &song_ids, const Done &done) override;
  void ChangePlaylist(const QString &id, const PlaylistSongs &current, const QStringList &target, const Done &done) override;
  void RenamePlaylist(const QString &id, const QString &name, const Done &done) override;
  void DeletePlaylist(const QString &id, const Done &done) override;

  static Result ParseReply(const QNetworkReply::NetworkError network_error, const int http_status, const QByteArray &data, QJsonObject *response);
  static Song ParseSong(const QJsonObject &object);
  static SongInfo ParseSongInfo(const QJsonObject &object);
  static ServerSyncPlan::ServerPositionList ParseBookmarks(const QJsonObject &response);
  static Queue ParseQueue(const QJsonObject &response);
  static PlaylistList ParsePlaylists(const QJsonObject &response, const QString &username);

 protected:
  void Error(const QString &error, const QVariant &debug = QVariant()) override;

 private:
  void Send(const QString &method, const ParamList &params, const Receive<QJsonObject> &receive);
  void SendDone(const QString &method, const ParamList &params, const Done &done);
  void AddToPlaylist(const QString &id, const QStringList &song_ids, const Done &done);
  void RemoveFromPlaylist(const QString &id, const QList<int> &indexes, const Done &done);
  void WithIndexedQueue(const std::function<void(const bool indexed)> &callback);

 private:
  SubsonicService *service_;
  QList<QNetworkReply*> replies_;
  // Whether the server has the queue by index, for which account this was asked.
  bool indexed_queue_;
  QString indexed_queue_account_;
};

#endif  // SUBSONICSYNCAPI_H
