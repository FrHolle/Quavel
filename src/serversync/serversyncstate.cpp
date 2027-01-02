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
#include <utility>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QSaveFile>
#include <QSet>
#include <QString>
#include <QStringList>

#include "core/logging.h"
#include "serversyncstate.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr int kMaxKeys = 20000;
constexpr int kMaxPlaylists = 200;

constexpr std::pair<ServerSyncState::Content, const char*> kContents[] = {
  {ServerSyncState::Content::Positions, "positions"},
  {ServerSyncState::Content::Ratings, "ratings"},
  {ServerSyncState::Content::Favorites, "favorites"},
  {ServerSyncState::Content::Queue, "queue"},
  {ServerSyncState::Content::Playlists, "playlists"},
};

QStringList ToStrings(const QJsonValue &value) {

  QStringList strings;
  const QJsonArray array = value.toArray();
  for (const QJsonValue &v : array) strings << v.toString();
  return strings;

}

}  // namespace

ServerSyncState::ServerSyncState(const QString &filename) : filename_(filename), queue_seen_ms_(0) {
  Load();
}

void ServerSyncState::Load() {

  if (filename_.isEmpty()) return;
  QFile file(filename_);
  if (!file.exists() || !file.open(QIODevice::ReadOnly)) return;
  const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();

  const QStringList active = ToStrings(object["active"_L1]);
  for (const auto &[content, key] : kContents) {
    if (active.contains(QLatin1String(key))) active_.insert(content);
  }
  const QJsonObject songs = object["tracks"_L1].toObject();
  for (QJsonObject::const_iterator it = songs.begin(); it != songs.end(); ++it) song_ids_.insert(it.key(), it.value().toString());
  const QJsonObject sent = object["sent"_L1].toObject();
  for (QJsonObject::const_iterator it = sent.begin(); it != sent.end(); ++it) sent_.insert(it.key(), static_cast<qint64>(it.value().toDouble()));
  const QStringList marks = ToStrings(object["marks"_L1]);
  marks_ = QSet<QString>(marks.cbegin(), marks.cend());
  const QJsonObject ratings = object["ratings"_L1].toObject();
  for (QJsonObject::const_iterator it = ratings.begin(); it != ratings.end(); ++it) {
    const QJsonObject rating = it.value().toObject();
    ratings_.insert(it.key(), Rating{qBound(0.0F, static_cast<float>(rating["rating"_L1].toDouble()), 1.0F), rating["sent"_L1].toInt(), rating["pending"_L1].toBool()});
  }
  const QJsonObject favorites = object["favorites"_L1].toObject();
  for (QJsonObject::const_iterator it = favorites.begin(); it != favorites.end(); ++it) favorites_.insert(it.key(), it.value().toBool());
  queue_sent_ = object["queue_sent"_L1].toString();
  queue_seen_ms_ = static_cast<qint64>(object["queue_seen"_L1].toDouble());
  const QJsonObject edits = object["edits"_L1].toObject();
  for (QJsonObject::const_iterator it = edits.begin(); it != edits.end(); ++it) {
    edits_.insert(it.key(), PlaylistEdit{ToStrings(it.value().toObject()["base"_L1]), ToStrings(it.value().toObject()["mine"_L1])});
  }
  const QJsonObject connected = object["connected"_L1].toObject();
  for (QJsonObject::const_iterator it = connected.begin(); it != connected.end(); ++it) {
    connected_.insert(it.key().toInt(), Connected{it.value().toObject()["id"_L1].toString(), ToStrings(it.value().toObject()["synced"_L1])});
  }
  const QJsonObject playlists = object["copies"_L1].toObject();
  for (QJsonObject::const_iterator it = playlists.begin(); it != playlists.end(); ++it) {
    const QJsonObject copy = it.value().toObject();
    playlists_.insert(it.key(), PlaylistCopy{it.key(), copy["name"_L1].toString(), ToStrings(copy["ids"_L1]), static_cast<qint64>(copy["deleted"_L1].toDouble())});
  }

}

void ServerSyncState::Save() const {

  if (filename_.isEmpty()) return;

  QJsonArray active;
  for (const auto &[content, key] : kContents) {
    if (active_.contains(content)) active.append(QLatin1String(key));
  }
  QJsonObject songs;
  for (QMap<QString, QString>::const_iterator it = song_ids_.begin(); it != song_ids_.end(); ++it) songs.insert(it.key(), it.value());
  QJsonObject sent;
  for (QMap<QString, qint64>::const_iterator it = sent_.begin(); it != sent_.end(); ++it) sent.insert(it.key(), it.value());
  QJsonObject ratings;
  for (QMap<QString, Rating>::const_iterator it = ratings_.begin(); it != ratings_.end(); ++it) {
    ratings.insert(it.key(), QJsonObject{{u"rating"_s, static_cast<double>(it->rating)}, {u"sent"_s, it->sent}, {u"pending"_s, it->pending}});
  }
  QJsonObject favorites;
  for (QMap<QString, bool>::const_iterator it = favorites_.begin(); it != favorites_.end(); ++it) favorites.insert(it.key(), it.value());
  QJsonObject edits;
  for (QMap<QString, PlaylistEdit>::const_iterator it = edits_.begin(); it != edits_.end(); ++it) {
    edits.insert(it.key(), QJsonObject{{u"base"_s, QJsonArray::fromStringList(it->base)}, {u"mine"_s, QJsonArray::fromStringList(it->mine)}});
  }
  QJsonObject connected;
  for (QMap<int, Connected>::const_iterator it = connected_.begin(); it != connected_.end(); ++it) {
    connected.insert(QString::number(it.key()), QJsonObject{{u"id"_s, it->id}, {u"synced"_s, QJsonArray::fromStringList(it->synced)}});
  }
  QJsonObject playlists;
  for (QMap<QString, PlaylistCopy>::const_iterator it = playlists_.begin(); it != playlists_.end(); ++it) {
    playlists.insert(it.key(), QJsonObject{{u"name"_s, it->name}, {u"ids"_s, QJsonArray::fromStringList(it->song_ids)}, {u"deleted"_s, it->deleted_ms}});
  }

  const QJsonObject object{
    {u"version"_s, 1}, {u"active"_s, active}, {u"tracks"_s, songs}, {u"sent"_s, sent}, {u"marks"_s, QJsonArray::fromStringList(QStringList(marks_.cbegin(), marks_.cend()))},
    {u"ratings"_s, ratings}, {u"favorites"_s, favorites}, {u"queue_sent"_s, queue_sent_}, {u"queue_seen"_s, queue_seen_ms_}, {u"edits"_s, edits}, {u"copies"_s, playlists}, {u"connected"_s, connected}
  };

  QDir().mkpath(QFileInfo(filename_).absolutePath());
  QSaveFile file(filename_);
  if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(object).toJson(QJsonDocument::Compact)) < 0 || !file.commit()) {
    qLog(Error) << "Could not write the state of the server sync:" << file.errorString();
  }

}

void ServerSyncState::SetActive(const Content content, const bool active) {

  if (active == active_.contains(content)) return;
  if (active) active_.insert(content);
  else active_.remove(content);
  Save();

}

void ServerSyncState::RememberSong(const QStringList &keys, const QString &song_id) {

  bool changed = false;
  for (const QString &key : keys) {
    if (key.isEmpty() || song_ids_.value(key) == song_id) continue;
    if (song_ids_.count() >= kMaxKeys) song_ids_.clear();
    song_ids_.insert(key, song_id);
    changed = true;
  }
  if (changed) Save();

}

void ServerSyncState::SetSent(const QMap<QString, qint64> &sent) {

  bool changed = false;
  for (QMap<QString, qint64>::const_iterator it = sent.begin(); it != sent.end(); ++it) {
    if (sent_.value(it.key()) == it.value()) continue;
    sent_.insert(it.key(), it.value());
    changed = true;
  }
  if (changed) Save();

}

void ServerSyncState::SetMark(const QString &song_id, const bool mark) {

  if (mark == marks_.contains(song_id)) return;
  if (mark) marks_.insert(song_id);
  else marks_.remove(song_id);
  Save();

}

QMap<QString, ServerSyncState::Rating> ServerSyncState::PendingRatings() const {

  QMap<QString, Rating> pending;
  for (QMap<QString, Rating>::const_iterator it = ratings_.begin(); it != ratings_.end(); ++it) {
    if (it->pending) pending.insert(it.key(), it.value());
  }
  return pending;

}

void ServerSyncState::SetRating(const QString &song_id, const float rating) {

  ratings_.insert(song_id, Rating{qBound(0.0F, rating, 1.0F), 0, true});
  Save();

}

void ServerSyncState::RatingSent(const QString &song_id, const float rating, const int sent) {

  const QMap<QString, Rating>::iterator it = ratings_.find(song_id);
  if (it == ratings_.end() || !it->pending || !qFuzzyCompare(1.0F + it->rating, 1.0F + rating)) return;
  it->pending = false;
  it->sent = sent;
  Save();

}

float ServerSyncState::ResolveRating(const QString &song_id, const int server_value, const float server_rating) {

  const QMap<QString, Rating>::iterator it = ratings_.find(song_id);
  if (it == ratings_.end()) return server_rating;
  if (it->pending || it->sent == server_value) return it->rating;
  // Changed elsewhere.
  ratings_.erase(it);
  Save();
  return server_rating;

}

void ServerSyncState::SetFavorite(const QString &song_id, const bool favorite) {

  favorites_.insert(song_id, favorite);
  Save();

}

void ServerSyncState::FavoriteSent(const QString &song_id, const bool favorite) {

  if (!favorites_.contains(song_id) || favorites_.value(song_id) != favorite) return;
  favorites_.remove(song_id);
  Save();

}

void ServerSyncState::SetQueueSent(const QString &signature) {
  queue_sent_ = signature;
  Save();
}

void ServerSyncState::SetQueueSeen(const qint64 changed_ms) {
  queue_seen_ms_ = changed_ms;
  Save();
}

void ServerSyncState::EditPlaylist(const QString &id, const QStringList &base, const QStringList &mine) {
  edits_.insert(id, PlaylistEdit{edits_.contains(id) ? edits_.value(id).base : base, mine});
  Save();
}

void ServerSyncState::ReplaceEdit(const QString &id, const PlaylistEdit &old_edit, const PlaylistEdit &new_edit) {

  if (!edits_.contains(id) || !(edits_.value(id) == old_edit)) return;
  if (new_edit.base == new_edit.mine) edits_.remove(id);
  else edits_.insert(id, new_edit);
  Save();

}

void ServerSyncState::SetConnected(const int playlist_id, const Connected &connected) {
  connected_.insert(playlist_id, connected);
  Save();
}

void ServerSyncState::RemoveConnected(const int playlist_id) {
  if (connected_.remove(playlist_id) > 0) Save();
}

void ServerSyncState::RememberPlaylist(const PlaylistCopy &copy) {

  if (!playlists_.contains(copy.id) && playlists_.count() >= kMaxPlaylists) {
    // One that still exists on the server makes room, or the one that was deleted first.
    QMap<QString, PlaylistCopy>::iterator oldest = playlists_.begin();
    for (QMap<QString, PlaylistCopy>::iterator it = playlists_.begin(); it != playlists_.end(); ++it) {
      if (it->deleted_ms < oldest->deleted_ms) oldest = it;
    }
    playlists_.erase(oldest);
  }
  playlists_.insert(copy.id, copy);
  Save();

}

void ServerSyncState::ForgetPlaylist(const QString &id) {
  if (playlists_.remove(id) > 0) Save();
}

void ServerSyncState::PlaylistsSeen(const QSet<QString> &ids, const qint64 now_ms) {

  bool changed = false;
  for (QMap<QString, PlaylistCopy>::iterator it = playlists_.begin(); it != playlists_.end();) {
    if (ids.contains(it.key())) {
      changed = changed || it->deleted_ms != 0;
      it->deleted_ms = 0;
    }
    else if (it->deleted_ms == 0) {
      it->deleted_ms = now_ms;
      edits_.remove(it.key());
      changed = true;
    }
    else if (now_ms - it->deleted_ms > kKeepDeletedMsec) {
      it = playlists_.erase(it);
      changed = true;
      continue;
    }
    ++it;
  }
  if (changed) Save();

}

QList<ServerSyncState::PlaylistCopy> ServerSyncState::DeletedPlaylists() const {

  QList<PlaylistCopy> deleted;
  for (const PlaylistCopy &copy : playlists_) {
    if (copy.deleted_ms != 0 && !copy.song_ids.isEmpty()) deleted << copy;
  }
  std::sort(deleted.begin(), deleted.end(), [](const PlaylistCopy &a, const PlaylistCopy &b) { return a.deleted_ms > b.deleted_ms; });
  return deleted;

}
