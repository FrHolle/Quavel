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

#ifndef WORKRESOLVER_H
#define WORKRESOLVER_H

#include <functional>

#include <QHash>
#include <QMap>
#include <QString>
#include <QStringList>

#include "core/song.h"

// The spoken word work a song belongs to.
struct WorkInfo {
  // Kind of the work, empty for music.
  QString kind;
  QString work;
  // The work key from the tags, when work is made from a MusicBrainz ID, for devices that don't read the IDs.
  QString work_alt;
  QString track;
  QString track_alt;
  QString album_key;
  // Whether the user marked the album or folder.
  bool marked = false;
  // Whether the file is a work of its own, like a podcast episode.
  bool single = false;
  // Whether the song itself is music, like a song in an audiobook.
  bool music_track = false;
  bool is_valid() const { return !work.isEmpty(); }
};

// Albums and folders the user marked as "treat as audiobook" or "treat as music", kept on the device and never synced.
class WorkMarks {
 public:
  static constexpr char kMusic[] = "music";

  // mark is a kind of ResumeRecord or kMusic, empty removes the mark.
  void SetAlbum(const QString &album_key, const QString &mark);
  void SetFolder(const QString &folder, const QString &mark);
  QString Album(const QString &album_key) const { return albums_.value(album_key); }
  // Mark of the folder or the closest marked folder above it.
  QString Folder(const QString &folder) const;
  const QMap<QString, QString> &albums() const { return albums_; }
  const QMap<QString, QString> &folders() const { return folders_; }

  QString ToJson() const;
  static WorkMarks FromJson(const QString &json);

 private:
  QMap<QString, QString> albums_;
  QMap<QString, QString> folders_;
};

// Decides for whole albums whether they are spoken word works, so the songs in an audiobook belong to it.
// A mark of the user comes first, then podcast episodes and .m4b files, then what most of the playing time of the album is.
class WorkResolver {
 public:
  // Returns the songs of the album of the song, complete is set to false if songs can still be added, then the result isn't kept.
  using AlbumSongs = std::function<SongList(const Song &song, bool *complete)>;

  explicit WorkResolver(const AlbumSongs &album_songs = AlbumSongs());

  void SetGenres(const QStringList &genres);
  void SetMarks(const WorkMarks &marks);
  const QStringList &genres() const { return genres_; }
  const WorkMarks &marks() const { return marks_; }
  // Forgets the albums, when the collection changed.
  void Clear() { albums_.clear(); }

  // Takes the songs of an album from a list with all of its songs, so they aren't loaded one album at a time.
  void AddAlbum(const QString &album_key, const SongList &songs);

  WorkInfo Resolve(const Song &song);
  // Whether the song is part of the work, without looking at the other songs of its album.
  bool IsSameWork(const Song &song, const WorkInfo &info) const;

  // The kind most of the playing time is, empty if at least half of it is music.
  static QString KindOfAlbum(const SongList &songs, const QStringList &genres);
  // The MusicBrainz album ID if all songs have the same one, otherwise an empty string.
  static QString SharedAlbumId(const SongList &songs);

 private:
  struct Album {
    QString kind;
    QString musicbrainz_id;
  };
  Album GetAlbum(const Song &song, const QString &album_key);

 private:
  AlbumSongs album_songs_;
  QStringList genres_;
  WorkMarks marks_;
  QHash<QString, Album> albums_;
};

#endif  // WORKRESOLVER_H
