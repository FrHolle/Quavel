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

#include <algorithm>

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QUrl>

#include "includes/shared_ptr.h"
#include "constants/timeconstants.h"
#include "core/networkaccessmanager.h"
#include "core/song.h"
#include "jellyfin/jellyfinservice.h"
#include "jellyfin/jellyfinbaserequest.h"
#include "serversyncplan.h"
#include "jellyfinsyncapi.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr qint64 kTicksPerMsec = 10000;
constexpr int kPageSize = 500;
constexpr int kMaxItems = 20000;
constexpr int kMaxPlaylists = 1000;
constexpr int kPacket = 50;

// Jellyfin has seven digits after the second, which are more than milliseconds.
qint64 ParseDate(const QString &text) {

  const qsizetype dot = text.indexOf(u'.');
  if (dot < 0) return ServerSyncPlan::ParseTime(text);
  qsizetype end = dot + 1;
  while (end < text.length() && text[end].isDigit()) ++end;
  return ServerSyncPlan::ParseTime(text.first(qMin(end, dot + 4)) + text.sliced(end));

}

}  // namespace

JellyfinSyncApi::JellyfinSyncApi(JellyfinService *service, const SharedPtr<NetworkAccessManager> network, QObject *parent) : JellyfinBaseRequest(service, network, parent) {}

JellyfinSyncApi::~JellyfinSyncApi() {
  AbortNetworkReplies();
}

bool JellyfinSyncApi::Ready() {

  if (service()->authenticated() && !service()->user_id().isEmpty()) return true;
  service()->EnsureLogin();
  return false;

}

QString JellyfinSyncApi::account() const {
  // Not the user ID, it's only known after the login.
  return server_url().isEmpty() || service()->username().isEmpty() ? QString() : server_url().toString(QUrl::StripTrailingSlash | QUrl::RemoveUserInfo) + u'\n' + service()->username();
}

QString JellyfinSyncApi::server_name() const {
  return server_url().host();
}

ServerSyncApi::Result JellyfinSyncApi::Unsupported() {

  Result result;
  result.unsupported = true;
  result.error = tr("The server doesn't support this.");
  return result;

}

void JellyfinSyncApi::Finish(QNetworkReply *reply, const Receive<QJsonObject> &receive) {

  QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, receive]() {
    if (!replies_.removeOne(reply)) return;
    reply->deleteLater();

    const int http_status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    Result result;
    if (http_status >= 200 && http_status < 300) {
      service()->TokenValidated();
      result = Result::Ok();
      receive(result, QJsonDocument::fromJson(reply->readAll()).object());
      return;
    }

    result.code = http_status > 0 ? http_status : -1;
    result.unclear = (http_status <= 0 && reply->error() != QNetworkReply::HostNotFoundError && reply->error() != QNetworkReply::ConnectionRefusedError && reply->error() != QNetworkReply::SslHandshakeFailedError) || (http_status >= 500 && http_status != 501);
    result.not_found = http_status == 404;
    result.unsupported = http_status == 404 || http_status == 405 || http_status == 501;
    result.error = http_status > 0 ? tr("The server answered with HTTP status %1.").arg(http_status) : tr("The server can't be reached.");
    // The sync runs again when the login is finished.
    if (http_status == 401) service()->Reauthenticate(QString::fromUtf8(reply->request().rawHeader("X-Emby-Token")));
    receive(result, QJsonObject());
  });

}

Song JellyfinSyncApi::ParseSong(const QJsonObject &item) {

  // The same tags as in JellyfinRequest::ParseAudio(), since the keys of the spoken word works are made from them.
  Song song(Song::Source::Jellyfin);
  const QString song_id = item["Id"_L1].toString();
  const QString type = item["Type"_L1].toString();
  if (song_id.isEmpty() || (type != "Audio"_L1 && type != "AudioBook"_L1)) return song;

  QStringList artists;
  const QJsonArray array_artists = item["Artists"_L1].toArray();
  for (const QJsonValue &value : array_artists) {
    if (!value.toString().isEmpty()) artists << value.toString();
  }
  QString album_artist = item["AlbumArtist"_L1].toString();
  bool compilation = false;
  if (!album_artist.isEmpty()) {
    compilation = album_artist.compare("Various Artists"_L1, Qt::CaseInsensitive) == 0;
    if (!compilation && !artists.isEmpty()) {
      compilation = !std::any_of(artists.cbegin(), artists.cend(), [&album_artist](const QString &artist) { return artist.contains(album_artist, Qt::CaseInsensitive); });
    }
  }
  QString artist = artists.isEmpty() ? album_artist : artists.first();
  if (artist.isEmpty()) artist = u"Unknown Artist"_s;
  if (album_artist.isEmpty()) album_artist = artist;
  const QString album = item["Album"_L1].toString();

  song.set_song_id(song_id);
  song.set_url(QUrl(u"jellyfin://"_s + song_id));
  song.set_title(item["Name"_L1].toString());
  song.set_artist(artist);
  song.set_albumartist(compilation ? u"Various Artists"_s : album_artist);
  song.set_album(album.isEmpty() ? u"Unknown Album"_s : album);
  song.set_album_id(item["AlbumId"_L1].toString());
  if (item["IndexNumber"_L1].toInt() > 0) song.set_track(item["IndexNumber"_L1].toInt());
  if (item["ParentIndexNumber"_L1].toInt() > 0) song.set_disc(item["ParentIndexNumber"_L1].toInt());
  if (item["ProductionYear"_L1].toInt() > 0) song.set_year(item["ProductionYear"_L1].toInt());
  const QJsonArray genres = item["Genres"_L1].toArray();
  for (const QJsonValue &value : genres) {
    if (value.toString().isEmpty()) continue;
    song.set_genre(value.toString());
    break;
  }
  const double ticks = item["RunTimeTicks"_L1].toDouble();
  if (ticks > 0.0 && ticks < 1.0e14) song.set_length_nanosec(static_cast<qint64>(ticks) * 100);
  const Song::FileType filetype = Song::FiletypeByExtension(item["Container"_L1].toString());
  song.set_filetype(filetype == Song::FileType::Unknown ? Song::FileType::Stream : filetype);
  song.set_valid(true);
  return song;

}

ServerSyncApi::SongInfo JellyfinSyncApi::ParseUserData(const QString &song_id, const QJsonObject &user_data) {

  SongInfo info;
  info.song_id = song_id;
  info.server_rating = qBound(0, qRound(user_data["Rating"_L1].toDouble()), 10);
  info.rating = static_cast<float>(info.server_rating) / 10.0F;
  info.playcount = user_data.contains("PlayCount"_L1) ? qMax(0, user_data["PlayCount"_L1].toInt()) : -1;
  info.played_ms = ParseDate(user_data["LastPlayedDate"_L1].toString());
  info.favorite = user_data["IsFavorite"_L1].toBool();
  return info;

}

ServerSyncPlan::ServerPositionList JellyfinSyncApi::ParsePositions(const QJsonObject &response) {

  ServerSyncPlan::ServerPositionList positions;
  const QJsonArray items = response["Items"_L1].toArray();
  for (const QJsonValue &value : items) {
    const QJsonObject item = value.toObject();
    const QJsonObject user_data = item["UserData"_L1].toObject();
    ServerSyncPlan::ServerPosition position;
    position.song = ParseSong(item);
    position.position_ms = static_cast<qint64>(qBound(0.0, user_data["PlaybackPositionTicks"_L1].toDouble() / static_cast<double>(kTicksPerMsec), static_cast<double>(ResumeRecord::kMaxPositionMs)));
    if (position.song.song_id().isEmpty() || position.position_ms <= 0) continue;
    position.heard_ms = ParseDate(user_data["LastPlayedDate"_L1].toString());
    positions << position;
  }
  return positions;

}

void JellyfinSyncApi::GetPositions(const Receive<ServerSyncPlan::ServerPositionList> &receive) {
  GetPositionsPage(ServerSyncPlan::ServerPositionList(), 0, receive);
}

void JellyfinSyncApi::GetPositionsPage(const ServerSyncPlan::ServerPositionList &positions, const int offset, const Receive<ServerSyncPlan::ServerPositionList> &receive) {

  const ParamList params = ParamList() << Param(u"Recursive"_s, u"true"_s) << Param(u"Filters"_s, u"IsResumable"_s) << Param(u"IncludeItemTypes"_s, u"Audio,AudioBook"_s)
                                       << Param(u"Fields"_s, u"Genres"_s) << Param(u"EnableUserData"_s, u"true"_s) << Param(u"SortBy"_s, u"SortName"_s)
                                       << Param(u"StartIndex"_s, QString::number(offset)) << Param(u"Limit"_s, QString::number(kPageSize));
  Finish(CreateGetRequest(u"Users/%1/Items"_s.arg(service()->user_id()), params), [this, positions, offset, receive](const Result &result, const QJsonObject &response) {
    if (!result.ok) {
      receive(result, ServerSyncPlan::ServerPositionList());
      return;
    }
    const ServerSyncPlan::ServerPositionList all = positions + ParsePositions(response);
    if (response["Items"_L1].toArray().count() < kPageSize || offset + kPageSize >= kMaxItems) receive(result, all);
    else GetPositionsPage(all, offset + kPageSize, receive);
  });

}

void JellyfinSyncApi::SetPosition(const QString &song_id, const qint64 position_ms, const qint64 heard_ms, const Done &done) {

  // The time of listening, otherwise a position which is sent late would look new.
  const QJsonObject object{{u"PlaybackPositionTicks"_s, position_ms * kTicksPerMsec}, {u"LastPlayedDate"_s, QDateTime::fromMSecsSinceEpoch(heard_ms).toUTC().toString(Qt::ISODateWithMs)}};
  Finish(CreatePostRequest(u"UserItems/%1/UserData"_s.arg(song_id), object), [done](const Result &result, const QJsonObject&) { done(result); });

}

void JellyfinSyncApi::RemovePosition(const QString &song_id, const Done &done) {
  Finish(CreatePostRequest(u"UserItems/%1/UserData"_s.arg(song_id), QJsonObject{{u"PlaybackPositionTicks"_s, 0}}), [done](const Result &result, const QJsonObject&) { done(result); });
}

void JellyfinSyncApi::GetSong(const QString &song_id, const Receive<SongInfo> &receive) {
  Finish(CreateGetRequest(u"UserItems/%1/UserData"_s.arg(song_id), ParamList()), [song_id, receive](const Result &result, const QJsonObject &response) { receive(result, ParseUserData(song_id, response)); });
}

void JellyfinSyncApi::CheckRatings(const Done &done) {

  // Any song will do to find out whether the server has the request.
  const ParamList params = ParamList() << Param(u"Recursive"_s, u"true"_s) << Param(u"IncludeItemTypes"_s, u"Audio"_s) << Param(u"Limit"_s, u"1"_s);
  Finish(CreateGetRequest(u"Users/%1/Items"_s.arg(service()->user_id()), params), [this, done](const Result &result, const QJsonObject &response) {
    const QString song_id = response["Items"_L1].toArray().first().toObject()["Id"_L1].toString();
    if (!result.ok || song_id.isEmpty()) {
      done(result);
      return;
    }
    GetSong(song_id, [done](const Result &song_result, const SongInfo&) { done(song_result); });
  });

}

void JellyfinSyncApi::SetRating(const QString &song_id, const float rating, const Done &done) {
  Finish(CreatePostRequest(u"UserItems/%1/UserData"_s.arg(song_id), QJsonObject{{u"Rating"_s, ServerRating(rating)}}), [done](const Result &result, const QJsonObject&) { done(result); });
}

void JellyfinSyncApi::GetPlaylists(const Receive<PlaylistList> &receive) {

  const ParamList params = ParamList() << Param(u"Recursive"_s, u"true"_s) << Param(u"IncludeItemTypes"_s, u"Playlist"_s) << Param(u"Fields"_s, u"CanDelete,ChildCount"_s)
                                       << Param(u"SortBy"_s, u"SortName"_s) << Param(u"Limit"_s, QString::number(kMaxPlaylists));
  Finish(CreateGetRequest(u"Users/%1/Items"_s.arg(service()->user_id()), params), [receive](const Result &result, const QJsonObject &response) {
    PlaylistList playlists;
    const QJsonArray items = response["Items"_L1].toArray();
    for (const QJsonValue &value : items) {
      const QJsonObject item = value.toObject();
      if (item["Id"_L1].toString().isEmpty() || item["MediaType"_L1].toString() == "Video"_L1) continue;
      Playlist playlist;
      playlist.id = item["Id"_L1].toString();
      playlist.name = item["Name"_L1].toString();
      playlist.song_count = item["ChildCount"_L1].toInt();
      playlist.read_only = item.contains("CanDelete"_L1) && !item["CanDelete"_L1].toBool();
      playlists << playlist;
    }
    Result list_result = result;
    list_result.incomplete = !response.contains("Items"_L1) || items.count() >= kMaxPlaylists;
    receive(list_result, playlists);
  });

}

void JellyfinSyncApi::GetPlaylist(const QString &id, const Receive<PlaylistSongs> &receive) {
  GetPlaylistPage(id, PlaylistSongs(), 0, receive);
}

void JellyfinSyncApi::GetPlaylistPage(const QString &id, const PlaylistSongs &playlist, const int offset, const Receive<PlaylistSongs> &receive) {

  const ParamList params = ParamList() << Param(u"userId"_s, service()->user_id()) << Param(u"startIndex"_s, QString::number(offset)) << Param(u"limit"_s, QString::number(kPageSize)) << Param(u"fields"_s, u"Genres"_s);
  Finish(CreateGetRequest(u"Playlists/%1/Items"_s.arg(id), params), [this, id, playlist, offset, receive](const Result &result, const QJsonObject &response) {
    if (!result.ok) {
      receive(result, PlaylistSongs());
      return;
    }
    PlaylistSongs all = playlist;
    const QJsonArray items = response["Items"_L1].toArray();
    for (const QJsonValue &value : items) {
      const Song song = ParseSong(value.toObject());
      if (song.song_id().isEmpty()) continue;
      all.songs << song;
      all.entry_ids << value.toObject()["PlaylistItemId"_L1].toString();
    }
    if (items.count() < kPageSize || offset + kPageSize >= kMaxItems) {
      // Entries that aren't songs are left out, then the positions are different.
      Result list_result = result;
      list_result.incomplete = items.count() >= kPageSize || all.songs.count() != offset + items.count();
      receive(list_result, all);
    }
    else GetPlaylistPage(id, all, offset + kPageSize, receive);
  });

}

void JellyfinSyncApi::CreatePlaylist(const QString &name, const QStringList &song_ids, const Done &done) {

  const QJsonObject object{{u"Name"_s, name}, {u"Ids"_s, QJsonArray::fromStringList(song_ids)}, {u"UserId"_s, service()->user_id()}, {u"MediaType"_s, u"Audio"_s}};
  Finish(CreatePostRequest(u"Playlists"_s, object), [done](const Result &result, const QJsonObject&) { done(result); });

}

void JellyfinSyncApi::AddToPlaylist(const QString &id, const QStringList &song_ids, const Done &done) {

  if (song_ids.isEmpty()) {
    done(Result::Ok());
    return;
  }
  const QStringList packet = song_ids.first(qMin<qsizetype>(kPacket, song_ids.count()));
  const QStringList rest = song_ids.sliced(packet.count());
  const ParamList params = ParamList() << Param(u"ids"_s, packet.join(u',')) << Param(u"userId"_s, service()->user_id());
  Finish(CreatePostRequest(u"Playlists/%1/Items"_s.arg(id), QJsonObject(), params), [this, id, rest, done](const Result &result, const QJsonObject&) {
    if (result.ok) AddToPlaylist(id, rest, done);
    else done(result);
  });

}

void JellyfinSyncApi::RemoveFromPlaylist(const QString &id, const QStringList &entry_ids, const Done &done) {

  if (entry_ids.isEmpty()) {
    done(Result::Ok());
    return;
  }
  const QStringList packet = entry_ids.first(qMin<qsizetype>(kPacket, entry_ids.count()));
  const QStringList rest = entry_ids.sliced(packet.count());
  Finish(CreateDeleteRequest(u"Playlists/%1/Items"_s.arg(id), ParamList() << Param(u"entryIds"_s, packet.join(u','))), [this, id, rest, done](const Result &result, const QJsonObject&) {
    if (result.ok) RemoveFromPlaylist(id, rest, done);
    else done(result);
  });

}

void JellyfinSyncApi::MoveInPlaylist(const QString &id, const QStringList &entry_ids, const QList<QPair<int, int>> &moves, const Done &done) {

  if (moves.isEmpty()) {
    done(Result::Ok());
    return;
  }
  const QPair<int, int> move = moves.first();
  QStringList moved = entry_ids;
  moved.move(move.first, move.second);
  Finish(CreatePostRequest(u"Playlists/%1/Items/%2/Move/%3"_s.arg(id, entry_ids[move.first]).arg(move.second), QJsonObject()), [this, id, moved, moves, done](const Result &result, const QJsonObject&) {
    if (result.ok) MoveInPlaylist(id, moved, moves.sliced(1), done);
    else done(result);
  });

}

void JellyfinSyncApi::ChangePlaylist(const QString &id, const PlaylistSongs &current, const QStringList &target, const Done &done) {

  // Every entry has its own ID, so only the entries that changed are removed, added and moved, the playlist is never replaced.
  QHash<QString, int> wanted;
  for (const QString &song_id : target) ++wanted[song_id];
  const QStringList current_ids = current.song_ids();
  QStringList remove;
  for (qsizetype i = 0; i < current_ids.count(); ++i) {
    if (wanted.value(current_ids[i]) > 0) --wanted[current_ids[i]];
    else remove << current.entry_ids.value(i);
  }
  QStringList add;
  for (const QString &song_id : target) {
    if (wanted.value(song_id) > 0) {
      --wanted[song_id];
      add << song_id;
    }
  }

  RemoveFromPlaylist(id, remove, [this, id, add, target, done](const Result &remove_result) {
    if (!remove_result.ok) {
      done(remove_result);
      return;
    }
    AddToPlaylist(id, add, [this, id, target, done](const Result &add_result) {
      if (!add_result.ok) {
        done(add_result);
        return;
      }
      GetPlaylist(id, [this, id, target, done](const Result &result, const PlaylistSongs &playlist) {
        if (!result.ok) done(result);
        else MoveInPlaylist(id, playlist.entry_ids, ServerSyncPlan::MovePlaylist(playlist.song_ids(), target), done);
      });
    });
  });

}

void JellyfinSyncApi::RenamePlaylist(const QString &id, const QString &name, const Done &done) {
  Finish(CreatePostRequest(u"Playlists/%1"_s.arg(id), QJsonObject{{u"Name"_s, name}}), [done](const Result &result, const QJsonObject&) { done(result); });
}

void JellyfinSyncApi::DeletePlaylist(const QString &id, const Done &done) {
  Finish(CreateDeleteRequest(u"Items/%1"_s.arg(id)), [done](const Result &result, const QJsonObject&) { done(result); });
}
