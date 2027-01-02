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

#ifndef SERVERSYNCCONNECTOR_H
#define SERVERSYNCCONNECTOR_H

#include <functional>

#include <QtGlobal>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "serversyncapi.h"

class QTimer;
class QWidget;
class Player;
class Playlist;
class PlaylistManager;
class ResumeManager;
class StreamingService;
class ServerSync;

// Connects the sync of a service with the player, the listening positions and the playlists.
class ServerSyncConnector : public QObject {
  Q_OBJECT

 public:
  // The dialogs are shown above window. The connector is deleted with the sync of the service.
  explicit ServerSyncConnector(StreamingService *service, const SharedPtr<Player> player, const SharedPtr<PlaylistManager> playlist_manager, const SharedPtr<ResumeManager> resume_manager, QWidget *window);
  ~ServerSyncConnector() override;

  // IDs of the songs in the playlist, an empty string for everything that isn't from the server.
  // Returns false if a song of the server couldn't be loaded, then the playlist says nothing about what was removed.
  static bool SongIds(const Song::Source source, const SongList &songs, QStringList *song_ids);

  void OpenPlaylist(const ServerSyncApi::Playlist &server_playlist, const SongList &server_songs);
  void ContinueQueue(const ServerSyncApi::Queue &queue);

 private:
  void CurrentSongChanged(const Song &song);
  void SendQueue(const bool started);
  void SongsRated(const Song::Source source, const QStringList &song_ids, const float rating);
  void SongInfoReceived(const ServerSyncApi::SongInfo &info);
  // The songs of the library instead of the ones from the answers, which have no cover.
  SongList LibrarySongs(const SongList &songs) const;
  void UpdateSongs(const QStringList &song_ids, const std::function<void(Song &song)> &change);
  void ShowHalfStarNote();
  void ShowMessage(const QString &title, const QString &text);
  void ShowLists();
  void PlaylistChanged(Playlist *playlist);
  void CheckPlaylists();
  void CheckPlaylist(Playlist *playlist);

 private:
  StreamingService *service_;
  ServerSync *sync_;
  const Song::Source source_;
  const SharedPtr<Player> player_;
  const SharedPtr<PlaylistManager> playlist_manager_;
  const SharedPtr<ResumeManager> resume_manager_;
  QWidget *window_;
  QTimer *timer_check_playlists_;
  QSet<int> changed_playlists_;
  // Playlists for which it was already told that songs of this device stay here.
  QSet<int> local_songs_told_;
};

#endif  // SERVERSYNCCONNECTOR_H
