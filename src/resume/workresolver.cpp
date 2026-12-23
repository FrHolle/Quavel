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

#include "workresolver.h"

#include <algorithm>

#include <QtGlobal>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include "resumerecord.h"
#include "workkey.h"

using namespace Qt::Literals::StringLiterals;

namespace {

void SetMark(QMap<QString, QString> *marks, const QString &key, const QString &mark) {

  if (key.isEmpty()) return;
  if (mark.isEmpty()) {
    marks->remove(key);
  }
  else {
    marks->insert(key, mark);
  }

}

bool IsValidMark(const QString &mark) {
  return mark == QLatin1String(WorkMarks::kMusic) || mark == QLatin1String(ResumeRecord::kKindAudiobook) || mark == QLatin1String(ResumeRecord::kKindDrama) || mark == QLatin1String(ResumeRecord::kKindPodcast);
}

QJsonObject MarksToJson(const QMap<QString, QString> &marks) {

  QJsonObject json;
  for (auto it = marks.constBegin(); it != marks.constEnd(); ++it) {
    json.insert(it.key(), it.value());
  }
  return json;

}

}  // namespace

void WorkMarks::SetAlbum(const QString &album_key, const QString &mark) {
  SetMark(&albums_, album_key, mark);
}

void WorkMarks::SetFolder(const QString &folder, const QString &mark) {
  if (!folder.isEmpty()) SetMark(&folders_, QDir::cleanPath(folder), mark);
}

QString WorkMarks::Folder(const QString &folder) const {

  if (folders_.isEmpty() || folder.isEmpty()) return QString();

  const QString path = QDir::cleanPath(folder);
  QString mark;
  qsizetype length = -1;
  for (auto it = folders_.constBegin(); it != folders_.constEnd(); ++it) {
    const QString prefix = it.key().endsWith(u'/') ? it.key() : it.key() + u'/';
    if ((path == it.key() || path.startsWith(prefix)) && it.key().length() > length) {
      mark = it.value();
      length = it.key().length();
    }
  }
  return mark;

}

QString WorkMarks::ToJson() const {

  QJsonObject json;
  json["albums"_L1] = MarksToJson(albums_);
  json["folders"_L1] = MarksToJson(folders_);
  return QString::fromUtf8(QJsonDocument(json).toJson(QJsonDocument::Compact));

}

WorkMarks WorkMarks::FromJson(const QString &json) {

  WorkMarks marks;
  const QJsonObject object = QJsonDocument::fromJson(json.toUtf8()).object();
  const QJsonObject albums = object["albums"_L1].toObject();
  for (auto it = albums.constBegin(); it != albums.constEnd(); ++it) {
    if (IsValidMark(it.value().toString())) marks.SetAlbum(it.key(), it.value().toString());
  }
  const QJsonObject folders = object["folders"_L1].toObject();
  for (auto it = folders.constBegin(); it != folders.constEnd(); ++it) {
    if (IsValidMark(it.value().toString())) marks.SetFolder(it.key(), it.value().toString());
  }
  return marks;

}

WorkResolver::WorkResolver(const AlbumSongs &album_songs) : album_songs_(album_songs), genres_(WorkKey::DefaultGenres()) {}

void WorkResolver::SetGenres(const QStringList &genres) {
  genres_ = genres;
  Clear();
}

void WorkResolver::SetMarks(const WorkMarks &marks) {
  marks_ = marks;
}

QString WorkResolver::KindOfAlbum(const SongList &songs, const QStringList &genres) {

  // Without all lengths, the songs are counted instead.
  const bool has_lengths = std::all_of(songs.begin(), songs.end(), [](const Song &song) { return song.length_nanosec() > 0; });

  double total = 0;
  double audiobook = 0;
  double drama = 0;
  for (const Song &song : songs) {
    const double weight = has_lengths ? static_cast<double>(song.length_nanosec()) : 1.0;
    total += weight;
    const QString kind = WorkKey::DetectKind(song, genres);
    if (kind == QLatin1String(ResumeRecord::kKindAudiobook)) audiobook += weight;
    else if (kind == QLatin1String(ResumeRecord::kKindDrama)) drama += weight;
  }
  if ((audiobook + drama) * 2 <= total) return QString();
  return drama > audiobook ? QLatin1String(ResumeRecord::kKindDrama) : QLatin1String(ResumeRecord::kKindAudiobook);

}

QString WorkResolver::SharedAlbumId(const SongList &songs) {

  if (songs.isEmpty()) return QString();
  const QString id = songs.first().musicbrainz_album_id();
  return std::all_of(songs.begin(), songs.end(), [&id](const Song &song) { return song.musicbrainz_album_id() == id; }) ? id : QString();

}

WorkResolver::Album WorkResolver::GetAlbum(const Song &song, const QString &album_key) {

  const auto it = albums_.constFind(album_key);
  if (it != albums_.constEnd()) return it.value();

  bool complete = true;
  SongList songs;
  if (album_songs_) {
    const SongList all_songs = album_songs_(song, &complete);
    for (const Song &album_song : all_songs) {
      if (WorkKey::AlbumKey(album_song) == album_key) songs << album_song;
    }
  }
  if (songs.isEmpty()) {
    songs << song;
    complete = false;
  }

  Album album;
  album.kind = KindOfAlbum(songs, genres_);
  album.musicbrainz_id = SharedAlbumId(songs);
  if (complete) albums_.insert(album_key, album);
  return album;

}

void WorkResolver::AddAlbum(const QString &album_key, const SongList &songs) {

  Album album;
  album.kind = KindOfAlbum(songs, genres_);
  album.musicbrainz_id = SharedAlbumId(songs);
  albums_.insert(album_key, album);

}

WorkInfo WorkResolver::Resolve(const Song &song) {

  WorkInfo info;
  info.album_key = WorkKey::AlbumKey(song);

  QString mark = marks_.Album(info.album_key);
  if (mark.isEmpty() && song.url().isLocalFile()) {
    mark = marks_.Folder(QFileInfo(song.url().toLocalFile()).absolutePath());
  }
  info.marked = !mark.isEmpty();
  if (mark == QLatin1String(WorkMarks::kMusic)) return info;

  const QString own_kind = WorkKey::DetectKind(song, genres_);
  const bool single_file = WorkKey::IsSingleFile(song);
  const bool has_album = !song.album().isEmpty();
  Album album;
  if (has_album) album = GetAlbum(song, info.album_key);

  if (info.marked) info.kind = mark;
  else if (own_kind == QLatin1String(ResumeRecord::kKindPodcast) || single_file || !has_album) info.kind = own_kind;
  else info.kind = album.kind;
  if (info.kind.isEmpty()) return info;

  info.music_track = own_kind.isEmpty();
  info.single = single_file || info.kind == QLatin1String(ResumeRecord::kKindPodcast) || info.album_key.isEmpty();
  info.track = WorkKey::SongKey(song);
  const QString meta_key = WorkKey::MetaKey(song);
  if (info.track != meta_key) info.track_alt = meta_key;

  if (info.single) {
    info.work = info.track;
    info.work_alt = info.track_alt;
  }
  else if (!album.musicbrainz_id.isEmpty()) {
    info.work = "mbalbum:"_L1 + album.musicbrainz_id;
    info.work_alt = info.album_key;
  }
  else {
    info.work = info.album_key;
  }

  return info;

}

bool WorkResolver::IsSameWork(const Song &song, const WorkInfo &info) const {

  if (!info.is_valid() || WorkKey::AlbumKey(song) != info.album_key) return false;
  if (info.single) return WorkKey::SongKey(song) == info.track;
  if (WorkKey::IsSingleFile(song)) return false;
  return info.marked || WorkKey::DetectKind(song, genres_) != QLatin1String(ResumeRecord::kKindPodcast);

}
