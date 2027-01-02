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

#ifndef SERVERSYNC_H
#define SERVERSYNC_H

#include <functional>
#include <memory>
#include <optional>

#include <QtGlobal>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include "includes/scoped_ptr.h"
#include "includes/shared_ptr.h"
#include "core/song.h"
#include "resume/workresolver.h"
#include "serversyncapi.h"
#include "serversyncplan.h"
#include "serversyncstate.h"

class QTimer;
class ResumeStore;

// Syncs listening positions, ratings, favorites, the queue and playlists of the songs of the own server with it, each only after it was switched on.
// Changes wait on this device until the server has answered. Nothing is read or written for a content that is switched off.
class ServerSync : public QObject {
  Q_OBJECT

 public:
  using Content = ServerSyncState::Content;
  using Result = ServerSyncApi::Result;

  // The state is stored in the directory, or kept in memory if it's empty.
  explicit ServerSync(ServerSyncApi *api, const QString &directory, QObject *parent = nullptr);
  ~ServerSync() override;

  struct Preview {
    // Only for the positions: what is taken over from the server and sent to it.
    int take = 0;
    int send = 0;
    // What the server has, how many of it can only be read.
    int count = 0;
    int read_only = 0;
  };

  void SetResume(const SharedPtr<ResumeStore> store, const std::function<WorkInfo(const Song&)> &resolve);
  void SetNow(const std::function<qint64()> &now) { now_ = now; }
  void SetDelay(const int msec) { delay_ms_ = msec; }

  ServerSyncApi *api() const { return &*api_; }
  QString server_name() const { return api_->server_name(); }
  bool has_account() const { return static_cast<bool>(state_); }
  bool IsActive(const Content content) const { return state_ && state_->IsActive(content); }
  // The last error, empty when the last run was successful.
  QString error() const { return error_; }
  qint64 last_sync_ms() const { return last_sync_ms_; }

  // Only reads.
  void LoadPreview(const Content content, const std::function<void(const Result &result, const Preview &preview)> &receive);
  // After the preview was confirmed.
  void TurnOn(const Content content);
  // Keeps the values on both sides.
  void TurnOff(const Content content);

  // A song of the server plays. Its ID is needed for the position, the resume record only has the keys.
  void Playing(const Song &song);

  // The rating to show for what the server answered.
  float ResolveRating(const QString &song_id, const int server_value, const float server_rating);
  void Rate(const QStringList &song_ids, const float rating);
  void SetFavorite(const QStringList &song_ids, const bool favorite);
  void LoadFavorites(const ServerSyncApi::Receive<SongList> &receive);

  void QueueChanged(const ServerSyncPlan::Queue &queue);
  // Accepted or rejected, the same queue isn't offered again.
  void QueueAnswered(const ServerSyncApi::Queue &queue);
  // Whether the work of the offered queue was listened to later on this device.
  bool HeardLaterHere(const ServerSyncApi::Queue &queue) const;

  void LoadPlaylists(const ServerSyncApi::Receive<ServerSyncApi::PlaylistList> &receive);
  void LoadPlaylist(const ServerSyncApi::Playlist &playlist, const ServerSyncApi::Receive<SongList> &receive);
  void EditPlaylist(const QString &id, const QStringList &before, const QStringList &after);
  void RenamePlaylist(const QString &id, const QString &name, const ServerSyncApi::Done &done);
  // The songs are kept for 30 days to restore the playlist.
  void DeletePlaylist(const ServerSyncApi::Playlist &playlist, const ServerSyncApi::Done &done);
  void RestorePlaylist(const ServerSyncState::PlaylistCopy &copy, const ServerSyncApi::Done &done);
  QList<ServerSyncState::PlaylistCopy> DeletedPlaylists() const { return state_ ? state_->DeletedPlaylists() : QList<ServerSyncState::PlaylistCopy>(); }
  ServerSyncState *state() const { return state_.get(); }

 public Q_SLOTS:
  // The server, the user or the login changed.
  void AccountChanged();
  void SyncSoon();

 Q_SIGNALS:
  void StatusChanged();
  // What the server tells about the playing song, with the own rating if it isn't sent yet.
  void SongInfoReceived(const ServerSyncApi::SongInfo &info);
  void QueueOffered(const ServerSyncApi::Queue &queue);
  // The server only has whole stars, sent with the first half star.
  void HalfStarRounded();
  // The user wants to see the playlists and favorites of the server.
  void ListsRequested();

 private:
  using Step = std::function<void(const ServerSyncApi::Done &done)>;

  void Schedule(const qint64 delay_ms);
  void Run();
  // Runs the steps one after the other and tells the first error, only stops when the other steps would fail too.
  void RunSteps(const std::shared_ptr<QList<Step>> &steps, const ServerSyncApi::Done &done, const Result &first_error = Result::Ok());
  void Finished(const Result &result);

  void GetPositionPlan(const std::function<void(const Result &result, const ServerSyncPlan::Positions &plan)> &receive);
  void SyncPositions(const ServerSyncApi::Done &done);
  void SyncRatings(const ServerSyncApi::Done &done);
  void SyncFavorites(const ServerSyncApi::Done &done);
  void SyncQueue(const ServerSyncApi::Done &done);
  void SyncPlaylists(const ServerSyncApi::Done &done);
  void SyncPlaylist(const QString &id, const ServerSyncState::PlaylistEdit &edit, const ServerSyncApi::Done &done);
  static Result NotAccepted();
  Result NoAccount() const;
  void BackupPositions() const;

 private:
  ScopedPtr<ServerSyncApi> api_;
  QString directory_;
  ScopedPtr<ServerSyncState> state_;
  QString account_;
  SharedPtr<ResumeStore> store_;
  std::function<WorkInfo(const Song&)> resolve_;
  std::function<qint64()> now_;

  QTimer *timer_;
  int delay_ms_;
  qint64 retry_ms_;
  bool running_;
  // Changed while it was running, so it runs again.
  bool again_;
  // Values from the server that are just stored are no change of this device.
  bool taking_;
  QString error_;
  qint64 last_sync_ms_;
  QString playing_id_;

  std::optional<ServerSyncPlan::Queue> queue_;
  bool look_for_queue_;
};

#endif  // SERVERSYNC_H
