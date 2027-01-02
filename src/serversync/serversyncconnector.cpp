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
#include <functional>

#include <QDateTime>
#include <QHash>
#include <QMessageBox>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QWidget>

#include "includes/shared_ptr.h"
#include "constants/timeconstants.h"
#include "collection/collectionbackend.h"
#include "core/player.h"
#include "core/settings.h"
#include "core/song.h"
#include "engine/enginebase.h"
#include "playlist/playlist.h"
#include "playlist/playlistitem.h"
#include "playlist/playlistmanager.h"
#include "resume/resumemanager.h"
#include "resume/resumerecord.h"
#include "resume/resumestore.h"
#include "streaming/streamingservice.h"
#include "serversync.h"
#include "serversyncapi.h"
#include "serversyncconnector.h"
#include "serversynclists.h"
#include "serversyncplan.h"

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr int kCheckPlaylistsMsec = 1500;
constexpr char kHalfStarNote[] = "ServerSyncHalfStarNoteShown";
}  // namespace

ServerSyncConnector::ServerSyncConnector(StreamingService *service, const SharedPtr<Player> player, const SharedPtr<PlaylistManager> playlist_manager, const SharedPtr<ResumeManager> resume_manager, QWidget *window)
    : QObject(service->server_sync()),
      service_(service),
      sync_(service->server_sync()),
      source_(service->source()),
      player_(player),
      playlist_manager_(playlist_manager),
      resume_manager_(resume_manager),
      window_(window),
      timer_check_playlists_(new QTimer(this)) {

  timer_check_playlists_->setSingleShot(true);
  timer_check_playlists_->setInterval(kCheckPlaylistsMsec);
  QObject::connect(timer_check_playlists_, &QTimer::timeout, this, &ServerSyncConnector::CheckPlaylists);

  sync_->SetResume(resume_manager_->store(), [this](const Song &song) {
    // The song of the collection has the same tags as when it's played.
    const Song collection_song = service_->songs_collection_backend() ? service_->songs_collection_backend()->GetSongBySongId(song.song_id()) : Song();
    return resume_manager_->Resolve(collection_song.is_valid() ? collection_song : song);
  });

  QObject::connect(&*playlist_manager_, &PlaylistManager::CurrentSongChanged, this, &ServerSyncConnector::CurrentSongChanged);
  QObject::connect(&*playlist_manager_, &PlaylistManager::ServerSongsRated, this, &ServerSyncConnector::SongsRated);
  QObject::connect(&*playlist_manager_, &PlaylistManager::PlaylistChanged, this, &ServerSyncConnector::PlaylistChanged);
  QObject::connect(&*playlist_manager_, &PlaylistManager::PlaylistDeleted, this, [this](const int id) {
    if (sync_->has_account()) sync_->state()->RemoveConnected(id);
  });
  QObject::connect(&*player_, &Player::Paused, this, [this]() { SendQueue(false); });

  const auto update_rating = [this]() { Playlist::SetServerRatings(service_->source(), sync_->IsActive(ServerSync::Content::Ratings)); };
  QObject::connect(sync_, &ServerSync::StatusChanged, this, update_rating);
  QObject::connect(sync_, &ServerSync::SongInfoReceived, this, &ServerSyncConnector::SongInfoReceived);
  QObject::connect(sync_, &ServerSync::HalfStarRounded, this, &ServerSyncConnector::ShowHalfStarNote);
  QObject::connect(sync_, &ServerSync::ListsRequested, this, &ServerSyncConnector::ShowLists);
  update_rating();
  sync_->SyncSoon();

  // Changes that weren't noticed anymore when quitting the last time. When the program starts, the playlists are loaded later.
  const auto check_all = [this]() {
    const QList<Playlist*> playlists = playlist_manager_->GetAllPlaylists();
    for (Playlist *playlist : playlists) changed_playlists_.insert(playlist->id());
    timer_check_playlists_->start();
  };
  QObject::connect(&*playlist_manager_, &PlaylistManager::AllPlaylistsLoaded, this, check_all);
  check_all();

}

ServerSyncConnector::~ServerSyncConnector() {
  Playlist::SetServerRatings(source_, false);
}

void ServerSyncConnector::CurrentSongChanged(const Song &song) {

  if (song.source() != service_->source() || song.song_id().isEmpty()) return;
  sync_->Playing(song);
  SendQueue(true);

}

void ServerSyncConnector::SendQueue(const bool started) {

  if (!sync_->IsActive(ServerSync::Content::Queue)) return;
  Playlist *playlist = playlist_manager_->active();
  if (!playlist) return;

  QStringList song_ids;
  if (!SongIds(service_->source(), playlist->GetAllSongs(), &song_ids)) return;
  const qint64 position_ms = started ? 0 : player_->engine()->position_nanosec() / kNsecPerMsec;
  sync_->QueueChanged(ServerSyncPlan::CutQueue(song_ids, playlist->current_row(), position_ms, QDateTime::currentMSecsSinceEpoch()));

}

bool ServerSyncConnector::SongIds(const Song::Source source, const SongList &songs, QStringList *song_ids) {

  song_ids->clear();
  song_ids->reserve(songs.count());
  for (const Song &song : songs) {
    if (song.source() != source) {
      *song_ids << QString();
      continue;
    }
    if (song.song_id().isEmpty()) return false;
    *song_ids << song.song_id();
  }
  return true;

}

void ServerSyncConnector::ContinueQueue(const ServerSyncApi::Queue &queue) {

  if (queue.index < 0 || queue.index >= queue.songs.count()) return;

  const SongList songs = LibrarySongs(queue.songs);
  playlist_manager_->New(tr("Queue from %1").arg(sync_->server_name()), songs);
  Playlist *playlist = playlist_manager_->current();

  // The later time of listening counts for a work.
  qint64 position_ms = queue.position_ms;
  int row = queue.index;
  if (sync_->HeardLaterHere(queue)) {
    const WorkInfo info = resume_manager_->Resolve(songs[queue.index]);
    const ResumeRecord record = resume_manager_->store()->Find(info.work, info.work_alt);
    for (int i = 0; record.is_valid() && i < songs.count(); ++i) {
      const WorkInfo song_info = resume_manager_->Resolve(songs[i]);
      if (!record.IsSameWork(song_info.work, song_info.work_alt) || !record.IsTrack(song_info.track, song_info.track_alt)) continue;
      row = i;
      position_ms = record.pos_ms;
      break;
    }
  }
  resume_manager_->PlayRow(playlist, row, position_ms);

}

void ServerSyncConnector::SongsRated(const Song::Source source, const QStringList &song_ids, const float rating) {

  if (source != service_->source() || !sync_->IsActive(ServerSync::Content::Ratings)) return;
  UpdateSongs(song_ids, [rating](Song &song) { song.set_rating(rating); });
  sync_->Rate(song_ids, rating);

}

void ServerSyncConnector::SongInfoReceived(const ServerSyncApi::SongInfo &info) {

  UpdateSongs(QStringList{info.song_id}, [&info](Song &song) {
    song.set_rating(info.rating > 0.0F ? info.rating : song.rating() > 0.0F ? 0.0F : song.rating());
    if (info.playcount >= 0) song.set_playcount(static_cast<uint>(info.playcount));
    if (info.played_ms > 0) song.set_lastplayed(info.played_ms / kMsecPerSec);
  });

}

SongList ServerSyncConnector::LibrarySongs(const SongList &songs) const {

  const SharedPtr<CollectionBackend> backend = service_->songs_collection_backend();
  if (!backend) return songs;

  QStringList song_ids;
  for (const Song &song : songs) song_ids << song.song_id();
  QHash<QString, Song> library_songs;
  const SongList found_songs = backend->GetSongsBySongId(song_ids);
  for (const Song &song : found_songs) library_songs.insert(song.song_id(), song);

  SongList result;
  result.reserve(songs.count());
  for (const Song &song : songs) result << library_songs.value(song.song_id(), song);
  return result;

}

void ServerSyncConnector::UpdateSongs(const QStringList &song_ids, const std::function<void(Song &song)> &change) {

  const QSet<QString> ids(song_ids.cbegin(), song_ids.cend());

  const QList<Playlist*> playlists = playlist_manager_->GetAllPlaylists();
  for (Playlist *playlist : playlists) {
    for (int row = 0; row < playlist->rowCount(); ++row) {
      const PlaylistItemPtr item = playlist->item_at(row);
      if (!item || item->source() != service_->source() || !ids.contains(item->EffectiveMetadata().song_id())) continue;
      Song song = item->OriginalMetadata();
      change(song);
      playlist->UpdateItemMetadata(row, item, song, false);
    }
  }

  if (const SharedPtr<CollectionBackend> backend = service_->songs_collection_backend()) {
    for (const QString &song_id : ids) {
      Song song = backend->GetSongBySongId(song_id);
      if (!song.is_valid() || song.id() == -1) continue;
      const float rating = song.rating();
      change(song);
      if (!qFuzzyCompare(song.rating() + 2.0F, rating + 2.0F)) backend->UpdateSongRatingAsync(song.id(), song.rating());
    }
  }

}

void ServerSyncConnector::ShowHalfStarNote() {

  Settings s;
  s.beginGroup(service_->settings_group());
  if (s.value(kHalfStarNote, false).toBool()) return;
  s.setValue(kHalfStarNote, true);
  s.endGroup();

  ShowMessage(tr("Half stars"), tr("The server only has whole stars. The half star is kept on this device, the server gets the rating rounded up."));

}

void ServerSyncConnector::ShowMessage(const QString &title, const QString &text) {

  // Doesn't wait for the answer, playlists could be closed meanwhile.
  QMessageBox *message_box = new QMessageBox(QMessageBox::Information, title, QString(), QMessageBox::Ok, window_);
  message_box->setTextFormat(Qt::PlainText);
  message_box->setText(text);
  message_box->setAttribute(Qt::WA_DeleteOnClose);
  message_box->open();

}

void ServerSyncConnector::ShowLists() {

  ServerSyncLists *lists = new ServerSyncLists(sync_, window_);
  lists->setAttribute(Qt::WA_DeleteOnClose);
  QObject::connect(lists, &ServerSyncLists::OpenPlaylist, this, &ServerSyncConnector::OpenPlaylist);
  QObject::connect(this, &QObject::destroyed, lists, &QWidget::close);
  lists->show();

}

void ServerSyncConnector::OpenPlaylist(const ServerSyncApi::Playlist &server_playlist, const SongList &server_songs) {

  const SongList songs = LibrarySongs(server_songs);

  // The favorites and playlists that can only be read are opened as a copy.
  if (server_playlist.id.isEmpty() || server_playlist.read_only || !sync_->IsActive(ServerSync::Content::Playlists)) {
    playlist_manager_->New(server_playlist.name, songs);
    return;
  }

  QStringList song_ids;
  for (const Song &song : songs) song_ids << song.song_id();

  const QMap<int, ServerSyncState::Connected> connected = sync_->state()->connected();
  const QList<Playlist*> playlists = playlist_manager_->GetAllPlaylists();
  for (Playlist *playlist : playlists) {
    if (!connected.contains(playlist->id()) || connected.value(playlist->id()).id != server_playlist.id) continue;
    if (!playlist->is_restoring()) CheckPlaylist(playlist);
    playlist_manager_->SetCurrentPlaylist(playlist->id());
    // Own changes are sent first, and what's playing isn't taken away.
    const bool playing = playlist == playlist_manager_->active() && player_->GetState() != EngineBase::State::Empty && player_->GetState() != EngineBase::State::Idle;
    if (playlist->is_restoring() || playing || !sync_->state()->connected().contains(playlist->id()) || sync_->state()->playlist_edits().contains(server_playlist.id) || sync_->state()->connected().value(playlist->id()).synced == song_ids) return;
    // Stored first, so the change isn't taken for one of this device.
    sync_->state()->SetConnected(playlist->id(), ServerSyncState::Connected{server_playlist.id, song_ids});
    playlist->Clear();
    playlist->InsertSongsOrCollectionItems(songs);
    return;
  }

  playlist_manager_->New(server_playlist.name, songs);
  sync_->state()->SetConnected(playlist_manager_->current()->id(), ServerSyncState::Connected{server_playlist.id, song_ids});

}

void ServerSyncConnector::PlaylistChanged(Playlist *playlist) {

  if (!sync_->IsActive(ServerSync::Content::Playlists) || !sync_->state()->connected().contains(playlist->id())) return;
  changed_playlists_.insert(playlist->id());
  timer_check_playlists_->start();

}

void ServerSyncConnector::CheckPlaylists() {

  if (!sync_->IsActive(ServerSync::Content::Playlists)) return;

  const QSet<int> changed_playlists = changed_playlists_;
  changed_playlists_.clear();
  const QList<Playlist*> playlists = playlist_manager_->GetAllPlaylists();
  for (Playlist *playlist : playlists) {
    if (!changed_playlists.contains(playlist->id()) || !sync_->state()->connected().contains(playlist->id())) continue;
    if (playlist->is_restoring()) {
      changed_playlists_.insert(playlist->id());
      timer_check_playlists_->start();
      continue;
    }
    CheckPlaylist(playlist);
  }

}

void ServerSyncConnector::CheckPlaylist(Playlist *playlist) {

  const ServerSyncState::Connected connected = sync_->state()->connected().value(playlist->id());
  QStringList song_ids;
  if (!SongIds(service_->source(), playlist->GetAllSongs(), &song_ids)) return;
  const qsizetype local_songs = song_ids.removeAll(QString());
  if (song_ids == connected.synced) {
    if (local_songs == 0) return;
  }
  else {
    // Other songs were loaded into the playlist or it was cleared, that isn't meant for the server.
    const QSet<QString> synced(connected.synced.cbegin(), connected.synced.cend());
    if (!connected.synced.isEmpty() && std::none_of(song_ids.cbegin(), song_ids.cend(), [&synced](const QString &song_id) { return synced.contains(song_id); })) {
      sync_->state()->RemoveConnected(playlist->id());
      ShowMessage(tr("Playlist of the server"), tr("All songs of \"%1\" were replaced or removed here. The playlist on %2 is kept as it is and isn't connected with this one anymore.").arg(playlist_manager_->GetPlaylistName(playlist->id()), sync_->server_name()));
      return;
    }
    sync_->EditPlaylist(connected.id, connected.synced, song_ids);
    // What the next change is compared with.
    sync_->state()->SetConnected(playlist->id(), ServerSyncState::Connected{connected.id, song_ids});
  }

  if (local_songs > 0 && !local_songs_told_.contains(playlist->id())) {
    local_songs_told_.insert(playlist->id());
    ShowMessage(tr("Playlist of the server"), tr("%n song(s) in this playlist aren't from %1 and stay on this device only.", nullptr, static_cast<int>(local_songs)).arg(sync_->server_name()));
  }

}
