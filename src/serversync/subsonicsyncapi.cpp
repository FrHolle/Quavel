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

#include <functional>

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QString>
#include <QStringList>
#include <QTimeZone>
#include <QUrl>

#include "includes/shared_ptr.h"
#include "constants/timeconstants.h"
#include "core/logging.h"
#include "core/networkaccessmanager.h"
#include "core/song.h"
#include "subsonic/subsonicservice.h"
#include "subsonic/subsonicbaserequest.h"
#include "serversyncplan.h"
#include "subsonicsyncapi.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr int kErrorMissingParameter = 10;
constexpr int kErrorNotFound = 70;
constexpr int kMaxItems = 20000;
constexpr int kMaxPlaylists = 1000;
using ServerSyncPlan::kPlaylistPacket;

// IDs are strings, but some servers send numbers.
QString ToId(const QJsonValue &value) {
  return value.isString() ? value.toString() : value.isDouble() ? QString::number(static_cast<qint64>(value.toDouble())) : QString();
}

QJsonArray ToArray(const QJsonValue &value) {
  return value.isObject() ? QJsonArray{value} : value.toArray();
}

qint64 ToPosition(const QJsonValue &value) {
  return static_cast<qint64>(qBound(0.0, value.toDouble(), static_cast<double>(ResumeRecord::kMaxPositionMs)));
}

SongList ParseSongs(const QJsonValue &value) {

  SongList songs;
  const QJsonArray array = ToArray(value);
  for (const QJsonValue &v : array) {
    if (songs.count() >= kMaxItems) break;
    const Song song = SubsonicSyncApi::ParseSong(v.toObject());
    if (!song.song_id().isEmpty()) songs << song;
  }
  return songs;

}

}  // namespace

SubsonicSyncApi::SubsonicSyncApi(SubsonicService *service, const SharedPtr<NetworkAccessManager> network, QObject *parent)
    : SubsonicBaseRequest(service, network, parent),
      service_(service),
      indexed_queue_(false) {}

SubsonicSyncApi::~SubsonicSyncApi() {
  SubsonicSyncApi::Abort();
}

bool SubsonicSyncApi::Ready() {
  return !service_->password_loading() && !service_->password().isEmpty() && service_->server_url().isValid();
}

void SubsonicSyncApi::Abort() {

  while (!replies_.isEmpty()) {
    QNetworkReply *reply = replies_.takeFirst();
    QObject::disconnect(reply, nullptr, this, nullptr);
    if (reply->isRunning()) reply->abort();
    reply->deleteLater();
  }

}

QString SubsonicSyncApi::account() const {
  return service_->server_url().isEmpty() || service_->username().isEmpty() ? QString() : service_->server_url().toString(QUrl::StripTrailingSlash | QUrl::RemoveUserInfo) + u'\n' + service_->username();
}

QString SubsonicSyncApi::server_name() const {
  return service_->server_url().host();
}

void SubsonicSyncApi::Error(const QString &error, const QVariant &debug) {
  Q_UNUSED(debug)
  qLog(Error) << "Subsonic sync:" << error;
}

ServerSyncApi::Result SubsonicSyncApi::ParseReply(const QNetworkReply::NetworkError network_error, const int http_status, const QByteArray &data, QJsonObject *response) {

  Result result;

  if (http_status <= 0) {
    result.unclear = network_error != QNetworkReply::HostNotFoundError && network_error != QNetworkReply::ConnectionRefusedError && network_error != QNetworkReply::SslHandshakeFailedError;
    result.error = tr("The server can't be reached.");
    return result;
  }

  const QJsonObject object = QJsonDocument::fromJson(data).object()["subsonic-response"_L1].toObject();
  if (object["status"_L1].toString().compare("ok"_L1, Qt::CaseInsensitive) == 0) {
    *response = object;
    return Result::Ok();
  }

  if (object.isEmpty()) {
    result.code = http_status;
    result.unclear = http_status == 200 || (http_status >= 500 && http_status != 501);
    result.unsupported = http_status == 404 || http_status == 405 || http_status == 410 || http_status == 501;
    result.error = http_status == 200 ? tr("The server sent an invalid answer.") : QObject::tr("The server answered with HTTP status %1.").arg(http_status);
    return result;
  }

  const QJsonObject error = object["error"_L1].toObject();
  result.code = error["code"_L1].toInt();
  result.not_found = result.code == kErrorNotFound;
  // Servers answer unknown requests differently.
  result.unsupported = result.code == 0 || result.code == 30 || result.code == kErrorNotFound;
  result.error = error["message"_L1].toString().simplified().left(200);
  if (result.error.isEmpty()) result.error = tr("The server answered with error %1.").arg(result.code);
  return result;

}

void SubsonicSyncApi::Send(const QString &method, const ParamList &params, const Receive<QJsonObject> &receive) {

  QNetworkReply *reply = CreateRequest(method, params);
  replies_ << reply;
  QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, receive]() {
    if (!replies_.removeOne(reply)) return;
    reply->deleteLater();
    QJsonObject response;
    const Result result = ParseReply(reply->error(), reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->readAll(), &response);
    receive(result, response);
  });

}

void SubsonicSyncApi::SendDone(const QString &method, const ParamList &params, const Done &done) {
  Send(method, params, [done](const Result &result, const QJsonObject&) { done(result); });
}

Song SubsonicSyncApi::ParseSong(const QJsonObject &object) {

  Song song(Song::Source::Subsonic);
  const QString song_id = ToId(object["id"_L1]);
  if (song_id.isEmpty()) return song;

  QUrl url;
  url.setScheme(u"subsonic"_s);
  url.setPath(song_id);

  song.set_song_id(song_id);
  song.set_album_id(ToId(object["albumId"_L1]));
  song.set_artist_id(ToId(object["artistId"_L1]));
  song.set_title(object["title"_L1].toString());
  song.set_artist(object["artist"_L1].toString());
  song.set_album(object["album"_L1].toString());
  song.set_albumartist(object.contains("displayAlbumArtist"_L1) ? object["displayAlbumArtist"_L1].toString() : object["albumArtist"_L1].toString());
  song.set_genre(object["genre"_L1].toString());
  if (object["track"_L1].toInt() > 0) song.set_track(object["track"_L1].toInt());
  if (object["discNumber"_L1].toInt() > 0) song.set_disc(object["discNumber"_L1].toInt());
  if (object["year"_L1].toInt() > 0) song.set_year(object["year"_L1].toInt());
  const double duration = object["duration"_L1].toDouble();
  if (duration > 0.0 && duration < 1.0e7) song.set_length_nanosec(static_cast<qint64>(duration * static_cast<double>(kNsecPerSec)));
  Song::FileType filetype = Song::FiletypeByExtension(object["suffix"_L1].toString());
  if (filetype == Song::FileType::Unknown) filetype = Song::FileType::Stream;
  song.set_filetype(filetype);
  song.set_url(url);
  song.set_valid(true);
  return song;

}

ServerSyncApi::SongInfo SubsonicSyncApi::ParseSongInfo(const QJsonObject &object) {

  SongInfo info;
  info.song_id = ToId(object["id"_L1]);
  info.server_rating = qBound(0, object["userRating"_L1].toInt(), 5);
  info.rating = static_cast<float>(info.server_rating) / 5.0F;
  info.playcount = object.contains("playCount"_L1) ? qMax(0, object["playCount"_L1].toInt()) : -1;
  info.played_ms = ServerSyncPlan::ParseTime(object["played"_L1].toString());
  info.favorite = object.contains("starred"_L1);
  return info;

}

ServerSyncPlan::ServerPositionList SubsonicSyncApi::ParseBookmarks(const QJsonObject &response) {

  ServerSyncPlan::ServerPositionList positions;
  const QJsonArray array = ToArray(response["bookmarks"_L1].toObject()["bookmark"_L1]);
  for (const QJsonValue &value : array) {
    if (positions.count() >= kMaxItems) break;
    const QJsonObject object = value.toObject();
    ServerSyncPlan::ServerPosition position;
    position.song = ParseSong(object["entry"_L1].toObject());
    if (position.song.song_id().isEmpty()) continue;
    position.position_ms = ToPosition(object["position"_L1]);
    const QString comment = object["comment"_L1].toString();
    qint64 changed_ms = ServerSyncPlan::ParseTime(object["changed"_L1].toString());
    if (changed_ms == 0) changed_ms = ServerSyncPlan::ParseTime(object["created"_L1].toString());
    position.heard_ms = ServerSyncPlan::BookmarkHeard(comment, position.position_ms, changed_ms);
    position.own = ServerSyncPlan::IsOwnBookmark(comment);
    positions << position;
  }
  return positions;

}

void SubsonicSyncApi::GetPositions(const Receive<ServerSyncPlan::ServerPositionList> &receive) {
  Send(u"getBookmarks"_s, ParamList(), [receive](const Result &result, const QJsonObject &response) { receive(result, ParseBookmarks(response)); });
}

void SubsonicSyncApi::SetPosition(const QString &song_id, const qint64 position_ms, const qint64 heard_ms, const Done &done) {
  SendDone(u"createBookmark"_s, ParamList() << Param(u"id"_s, song_id) << Param(u"position"_s, QString::number(position_ms)) << Param(u"comment"_s, ServerSyncPlan::BookmarkComment(heard_ms, position_ms)), done);
}

void SubsonicSyncApi::RemovePosition(const QString &song_id, const Done &done) {
  SendDone(u"deleteBookmark"_s, ParamList() << Param(u"id"_s, song_id), done);
}

void SubsonicSyncApi::GetSong(const QString &song_id, const Receive<SongInfo> &receive) {
  Send(u"getSong"_s, ParamList() << Param(u"id"_s, song_id), [receive](const Result &result, const QJsonObject &response) { receive(result, ParseSongInfo(response["song"_L1].toObject())); });
}

void SubsonicSyncApi::CheckRatings(const Done &done) {

  // Without a song the request is incomplete on purpose, so it can't change anything.
  SendDone(u"setRating"_s, ParamList(), [done](const Result &result) { done(result.code == kErrorMissingParameter ? Result::Ok() : result); });

}

void SubsonicSyncApi::SetRating(const QString &song_id, const float rating, const Done &done) {
  SendDone(u"setRating"_s, ParamList() << Param(u"id"_s, song_id) << Param(u"rating"_s, QString::number(ServerRating(rating))), done);
}

void SubsonicSyncApi::GetFavorites(const Receive<SongList> &receive) {
  Send(u"getStarred2"_s, ParamList(), [receive](const Result &result, const QJsonObject &response) { receive(result, ParseSongs(response["starred2"_L1].toObject()["song"_L1])); });
}

void SubsonicSyncApi::SetFavorite(const QString &song_id, const bool favorite, const Done &done) {
  SendDone(favorite ? u"star"_s : u"unstar"_s, ParamList() << Param(u"id"_s, song_id), done);
}

void SubsonicSyncApi::WithIndexedQueue(const std::function<void(const bool indexed)> &callback) {

  if (!indexed_queue_account_.isEmpty() && indexed_queue_account_ == account()) {
    callback(indexed_queue_);
    return;
  }
  const QString current_account = account();
  Send(u"getOpenSubsonicExtensions"_s, ParamList(), [this, callback, current_account](const Result &result, const QJsonObject &response) {
    bool indexed = false;
    const QJsonArray extensions = response["openSubsonicExtensions"_L1].toArray();
    for (const QJsonValue &extension : extensions) {
      if (extension.toObject()["name"_L1].toString() == "indexBasedQueue"_L1) indexed = true;
    }
    // Without an answer it's asked again next time.
    if (result.ok || result.code != -1) {
      indexed_queue_ = indexed;
      indexed_queue_account_ = current_account;
    }
    callback(indexed);
  });

}

ServerSyncApi::Queue SubsonicSyncApi::ParseQueue(const QJsonObject &response) {

  const QJsonObject object = response[response.contains("playQueueByIndex"_L1) ? "playQueueByIndex"_L1 : "playQueue"_L1].toObject();
  Queue queue;
  queue.songs = ParseSongs(object["entry"_L1]);
  if (queue.songs.isEmpty()) return queue;
  if (object.contains("currentIndex"_L1)) {
    queue.index = object["currentIndex"_L1].toInt();
  }
  else {
    const QString current = ToId(object["current"_L1]);
    for (qsizetype i = 0; i < queue.songs.count(); ++i) {
      if (queue.songs[i].song_id() == current) {
        queue.index = static_cast<int>(i);
        break;
      }
    }
  }
  queue.index = qBound(0, queue.index, static_cast<int>(queue.songs.count()) - 1);
  queue.position_ms = ToPosition(object["position"_L1]);
  queue.changed_ms = ServerSyncPlan::ParseTime(object["changed"_L1].toString());
  queue.changed_by = object["changedBy"_L1].toString().simplified().left(60);
  return queue;

}

void SubsonicSyncApi::GetQueue(const Receive<Queue> &receive) {

  WithIndexedQueue([this, receive](const bool indexed) {
    Send(indexed ? u"getPlayQueueByIndex"_s : u"getPlayQueue"_s, ParamList(), [receive](const Result &result, const QJsonObject &response) { receive(result, ParseQueue(response)); });
  });

}

void SubsonicSyncApi::SaveQueue(const ServerSyncPlan::Queue &queue, const Done &done) {

  WithIndexedQueue([this, queue, done](const bool indexed) {
    ParamList params;
    for (const QString &song_id : queue.song_ids) params << Param(u"id"_s, song_id);
    params << (indexed ? Param(u"currentIndex"_s, QString::number(queue.index)) : Param(u"current"_s, queue.song_ids[queue.index]));
    params << Param(u"position"_s, QString::number(queue.position_ms));
    SendDone(indexed ? u"savePlayQueueByIndex"_s : u"savePlayQueue"_s, params, done);
  });

}

ServerSyncApi::PlaylistList SubsonicSyncApi::ParsePlaylists(const QJsonObject &response, const QString &username) {

  PlaylistList playlists;
  const QJsonArray array = ToArray(response["playlists"_L1].toObject()["playlist"_L1]);
  for (const QJsonValue &value : array) {
    if (playlists.count() >= kMaxPlaylists) break;
    const QJsonObject object = value.toObject();
    Playlist playlist;
    playlist.id = ToId(object["id"_L1]);
    if (playlist.id.isEmpty()) continue;
    playlist.name = object["name"_L1].toString();
    playlist.song_count = object["songCount"_L1].toInt();
    playlist.owner = object["owner"_L1].toString();
    playlist.read_only = object["readonly"_L1].toBool() || (!playlist.owner.isEmpty() && playlist.owner.compare(username, Qt::CaseInsensitive) != 0);
    playlists << playlist;
  }
  return playlists;

}

void SubsonicSyncApi::GetPlaylists(const Receive<PlaylistList> &receive) {
  const QString user = username();
  Send(u"getPlaylists"_s, ParamList(), [receive, user](const Result &result, const QJsonObject &response) {
    const PlaylistList playlists = ParsePlaylists(response, user);
    Result list_result = result;
    list_result.incomplete = !response.contains("playlists"_L1) || playlists.count() >= kMaxPlaylists;
    receive(list_result, playlists);
  });
}

void SubsonicSyncApi::GetPlaylist(const QString &id, const Receive<PlaylistSongs> &receive) {

  Send(u"getPlaylist"_s, ParamList() << Param(u"id"_s, id), [receive](const Result &result, const QJsonObject &response) {
    PlaylistSongs playlist;
    const QJsonValue entries = response["playlist"_L1].toObject()["entry"_L1];
    playlist.songs = ParseSongs(entries);
    Result list_result = result;
    list_result.incomplete = playlist.songs.count() != ToArray(entries).count();
    receive(list_result, playlist);
  });

}

void SubsonicSyncApi::CreatePlaylist(const QString &name, const QStringList &song_ids, const Done &done) {

  ParamList params;
  params << Param(u"name"_s, name);
  for (const QString &song_id : song_ids) params << Param(u"songId"_s, song_id);
  SendDone(u"createPlaylist"_s, params, done);

}

void SubsonicSyncApi::AddToPlaylist(const QString &id, const QStringList &song_ids, const Done &done) {

  if (song_ids.isEmpty()) {
    done(Result::Ok());
    return;
  }
  ParamList params;
  params << Param(u"playlistId"_s, id);
  const QStringList packet = song_ids.first(qMin<qsizetype>(kPlaylistPacket, song_ids.count()));
  for (const QString &song_id : packet) params << Param(u"songIdToAdd"_s, song_id);
  const QStringList rest = song_ids.sliced(packet.count());
  SendDone(u"updatePlaylist"_s, params, [this, id, rest, done](const Result &result) {
    if (result.ok) AddToPlaylist(id, rest, done);
    else done(result);
  });

}

void SubsonicSyncApi::RemoveFromPlaylist(const QString &id, const QList<int> &indexes, const Done &done) {

  if (indexes.isEmpty()) {
    done(Result::Ok());
    return;
  }
  ParamList params;
  params << Param(u"playlistId"_s, id);
  const QList<int> packet = indexes.first(qMin<qsizetype>(kPlaylistPacket, indexes.count()));
  for (const int index : packet) params << Param(u"songIndexToRemove"_s, QString::number(index));
  const QList<int> rest = indexes.sliced(packet.count());
  SendDone(u"updatePlaylist"_s, params, [this, id, rest, done](const Result &result) {
    if (result.ok) RemoveFromPlaylist(id, rest, done);
    else done(result);
  });

}

void SubsonicSyncApi::ChangePlaylist(const QString &id, const PlaylistSongs &current, const QStringList &target, const Done &done) {

  const QStringList current_ids = current.song_ids();
  const ServerSyncPlan::PlaylistChange change = ServerSyncPlan::ChangePlaylist(current_ids, target);
  switch (change.type) {
    case ServerSyncPlan::PlaylistChange::Type::None:
      done(Result::Ok());
      break;
    case ServerSyncPlan::PlaylistChange::Type::Append:
      AddToPlaylist(id, change.song_ids, done);
      break;
    case ServerSyncPlan::PlaylistChange::Type::Remove:
      RemoveFromPlaylist(id, change.indexes, done);
      break;
    case ServerSyncPlan::PlaylistChange::Type::Replace:
      if (target.count() <= kPlaylistPacket) {
        ParamList params;
        params << Param(u"playlistId"_s, id);
        for (const QString &song_id : target) params << Param(u"songId"_s, song_id);
        SendDone(u"createPlaylist"_s, params, done);
        break;
      }
      // Everything is added before the old songs are removed: when it's interrupted, songs are there twice, but none is missing.
      AddToPlaylist(id, target, [this, id, current_ids, target, done](const Result &result) {
        if (!result.ok) {
          done(result);
          return;
        }
        GetPlaylist(id, [this, id, current_ids, target, done](const Result &read_result, const PlaylistSongs &playlist) {
          if (!read_result.ok) {
            done(read_result);
            return;
          }
          if (playlist.song_ids() != current_ids + target) {
            Result error;
            error.code = 0;
            error.rejected = true;
            error.error = tr("The server did not accept the change to the playlist.");
            done(error);
            return;
          }
          QList<int> indexes;
          for (int i = static_cast<int>(current_ids.count()) - 1; i >= 0; --i) indexes << i;
          RemoveFromPlaylist(id, indexes, done);
        });
      });
      break;
  }

}

void SubsonicSyncApi::RenamePlaylist(const QString &id, const QString &name, const Done &done) {
  SendDone(u"updatePlaylist"_s, ParamList() << Param(u"playlistId"_s, id) << Param(u"name"_s, name), done);
}

void SubsonicSyncApi::DeletePlaylist(const QString &id, const Done &done) {
  SendDone(u"deletePlaylist"_s, ParamList() << Param(u"id"_s, id), done);
}
