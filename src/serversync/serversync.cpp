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
#include <memory>
#include <optional>
#include <utility>

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "includes/shared_ptr.h"
#include "core/logging.h"
#include "core/song.h"
#include "resume/resumerecord.h"
#include "resume/resumestore.h"
#include "resume/workkey.h"
#include "resume/workresolver.h"
#include "serversync.h"
#include "serversyncapi.h"
#include "serversyncplan.h"
#include "serversyncstate.h"

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr int kDelayMsec = 5000;
constexpr qint64 kMinuteMsec = 60000;
constexpr qint64 kMaxRetryMsec = 30 * kMinuteMsec;
}  // namespace

ServerSync::ServerSync(ServerSyncApi *api, const QString &directory, QObject *parent)
    : QObject(parent),
      api_(api),
      directory_(directory),
      now_([]() { return QDateTime::currentMSecsSinceEpoch(); }),
      timer_(new QTimer(this)),
      delay_ms_(kDelayMsec),
      retry_ms_(kMinuteMsec),
      running_(false),
      again_(false),
      taking_(false),
      last_sync_ms_(0),
      look_for_queue_(false) {

  timer_->setSingleShot(true);
  QObject::connect(timer_, &QTimer::timeout, this, &ServerSync::Run);

}

ServerSync::~ServerSync() {
  api_->Abort();
}

void ServerSync::SetResume(const SharedPtr<ResumeStore> store, const std::function<WorkInfo(const Song&)> &resolve) {

  store_ = store;
  resolve_ = resolve;
  QObject::connect(&*store_, &ResumeStore::RecordCommitted, this, [this]() {
    if (IsActive(Content::Positions)) Schedule(delay_ms_);
  });
  // Also while playing for a long time, but not more than once a minute.
  QObject::connect(&*store_, &ResumeStore::Changed, this, [this]() {
    if (IsActive(Content::Positions) && !taking_) Schedule(kMinuteMsec);
  });

}

void ServerSync::AccountChanged() {

  const QString account = api_->account();
  if (account == account_) {
    // Only the login, what was waiting for it can be sent now.
    SyncSoon();
    return;
  }

  api_->Abort();
  timer_->stop();
  running_ = false;
  again_ = false;
  account_ = account;
  error_.clear();
  last_sync_ms_ = 0;
  retry_ms_ = kMinuteMsec;
  queue_.reset();
  playing_id_.clear();

  if (account_.isEmpty()) {
    state_.reset();
  }
  else {
    const QString key = QString::fromLatin1(QCryptographicHash::hash(account_.toUtf8(), QCryptographicHash::Sha256).first(8).toHex());
    state_.reset(new ServerSyncState(directory_.isEmpty() ? QString() : directory_ + "/server-abgleich-"_L1 + key + ".json"_L1));
  }

  Q_EMIT StatusChanged();
  SyncSoon();

}

void ServerSync::SyncSoon() {

  if (!state_ || !state_->has_active()) return;
  look_for_queue_ = true;
  Schedule(0);

}

void ServerSync::Schedule(const qint64 delay_ms) {

  if (running_) {
    again_ = true;
    return;
  }
  // An earlier run stays.
  if (timer_->isActive() && timer_->remainingTime() <= delay_ms) return;
  timer_->start(static_cast<int>(delay_ms));

}

void ServerSync::Run() {

  if (running_ || !state_ || !state_->has_active()) return;

  // The service tells when the login is finished, otherwise it's tried again.
  if (!api_->Ready()) {
    Schedule(retry_ms_);
    return;
  }

  running_ = true;
  again_ = false;

  const std::shared_ptr<QList<Step>> steps = std::make_shared<QList<Step>>();
  const auto add = [this, steps](const Content content, const Step &step) {
    if (IsActive(content)) *steps << step;
  };
  add(Content::Ratings, [this](const ServerSyncApi::Done &done) { SyncRatings(done); });
  add(Content::Favorites, [this](const ServerSyncApi::Done &done) { SyncFavorites(done); });
  add(Content::Positions, [this](const ServerSyncApi::Done &done) { SyncPositions(done); });
  add(Content::Playlists, [this](const ServerSyncApi::Done &done) { SyncPlaylists(done); });
  add(Content::Queue, [this](const ServerSyncApi::Done &done) { SyncQueue(done); });
  RunSteps(steps, [this](const Result &result) { Finished(result); });

}

void ServerSync::RunSteps(const std::shared_ptr<QList<Step>> &steps, const ServerSyncApi::Done &done, const Result &first_error) {

  if (steps->isEmpty()) {
    done(first_error);
    return;
  }
  const Step step = steps->takeFirst();
  step([this, steps, done, first_error](const Result &result) {
    // An error of one step doesn't stop the others.
    if (result.StopsSync()) done(result);
    else RunSteps(steps, done, first_error.ok ? result : first_error);
  });

}

void ServerSync::Finished(const Result &result) {

  running_ = false;
  error_ = result.ok ? QString() : result.error;
  if (result.ok) {
    last_sync_ms_ = now_();
    retry_ms_ = kMinuteMsec;
    if (again_) Schedule(delay_ms_);
  }
  else {
    Schedule(retry_ms_);
    retry_ms_ = qMin(retry_ms_ * 2, kMaxRetryMsec);
  }
  Q_EMIT StatusChanged();

}

ServerSync::Result ServerSync::NotAccepted() {
  Result result;
  result.code = 0;
  result.rejected = true;
  result.error = tr("The server did not accept the change to the playlist.");
  return result;
}

ServerSync::Result ServerSync::NoAccount() const {
  Result result;
  result.error = tr("The server isn't set up or the login isn't finished yet.");
  return result;
}

void ServerSync::LoadPreview(const Content content, const std::function<void(const Result &result, const Preview &preview)> &receive) {

  if (!state_ || !api_->Ready()) {
    receive(NoAccount(), Preview());
    return;
  }

  switch (content) {
    case Content::Positions:
      GetPositionPlan([receive](const Result &result, const ServerSyncPlan::Positions &plan) {
        receive(result, Preview{static_cast<int>(plan.take.count()), static_cast<int>(plan.put.count()), 0, 0});
      });
      break;
    case Content::Ratings:
      api_->CheckRatings([receive](const Result &result) { receive(result, Preview()); });
      break;
    case Content::Favorites:
      api_->GetFavorites([receive](const Result &result, const SongList &songs) { receive(result, Preview{0, 0, static_cast<int>(songs.count()), 0}); });
      break;
    case Content::Queue:
      api_->GetQueue([receive](const Result &result, const ServerSyncApi::Queue &queue) { receive(result, Preview{0, 0, static_cast<int>(queue.songs.count()), 0}); });
      break;
    case Content::Playlists:
      api_->GetPlaylists([receive](const Result &result, const ServerSyncApi::PlaylistList &playlists) {
        Preview preview;
        preview.count = static_cast<int>(playlists.count());
        for (const ServerSyncApi::Playlist &playlist : playlists) {
          if (playlist.read_only) ++preview.read_only;
        }
        receive(result, preview);
      });
      break;
  }

}

void ServerSync::TurnOn(const Content content) {

  if (!state_) return;
  if (content == Content::Positions) BackupPositions();
  state_->SetActive(content, true);
  Q_EMIT StatusChanged();
  SyncSoon();

}

void ServerSync::TurnOff(const Content content) {

  if (!state_) return;
  state_->SetActive(content, false);
  if (content == Content::Queue) queue_.reset();
  error_.clear();
  Q_EMIT StatusChanged();

}

// Positions

void ServerSync::BackupPositions() const {

  if (!store_) return;
  store_->Flush();
  const QString filename = store_->filename();
  if (!QFile::exists(filename)) return;
  const QFileInfo info(filename);
  const QString backup = info.absolutePath() + u'/' + info.completeBaseName() + ".vor-server.json"_L1;
  QFile::remove(backup);
  if (!QFile::copy(filename, backup)) qLog(Error) << "Could not back up the listening positions.";

}

void ServerSync::Playing(const Song &song) {

  playing_id_ = song.song_id();
  if (!state_ || playing_id_.isEmpty()) return;
  if (IsActive(Content::Positions)) state_->RememberSong(QStringList{WorkKey::SongKey(song), WorkKey::MetaKey(song)}, playing_id_);
  if (!IsActive(Content::Ratings) || !api_->Ready()) return;

  const QString song_id = playing_id_;
  api_->GetSong(song_id, [this, song_id](const Result &result, const ServerSyncApi::SongInfo &info) {
    if (!result.ok || song_id != playing_id_) return;
    ServerSyncApi::SongInfo resolved = info;
    resolved.song_id = song_id;
    resolved.rating = ResolveRating(song_id, info.server_rating, info.rating);
    Q_EMIT SongInfoReceived(resolved);
  });

}

void ServerSync::GetPositionPlan(const std::function<void(const Result &result, const ServerSyncPlan::Positions &plan)> &receive) {

  if (!store_) {
    receive(NoAccount(), ServerSyncPlan::Positions());
    return;
  }

  api_->GetPositions([this, receive](const Result &result, const ServerSyncPlan::ServerPositionList &server) {
    if (!result.ok) {
      receive(result, ServerSyncPlan::Positions());
      return;
    }
    ServerSyncPlan::ServerPositionList positions = server;
    if (!api_->has_comments()) {
      for (ServerSyncPlan::ServerPosition &position : positions) position.own = state_->HasMark(position.song.song_id());
    }
    receive(result, ServerSyncPlan::PlanPositions(positions, store_->Records(), state_->sent(), now_(), resolve_, [this](const ResumeRecord &record) {
      const QString song_id = state_->SongId(record.track);
      return song_id.isEmpty() && !record.track_alt.isEmpty() ? state_->SongId(record.track_alt) : song_id;
    }));
  });

}

void ServerSync::SyncPositions(const ServerSyncApi::Done &done) {

  GetPositionPlan([this, done](const Result &result, const ServerSyncPlan::Positions &plan) {
    if (!result.ok) {
      done(result);
      return;
    }

    QMap<QString, qint64> sent;
    taking_ = true;
    for (const ResumeRecord &record : plan.take) {
      if (store_->ApplyRemote(record)) sent.insert(record.work, ResumeRecord::ClockMilliseconds(record.t));
    }
    taking_ = false;
    state_->SetSent(sent);

    const std::shared_ptr<QList<Step>> steps = std::make_shared<QList<Step>>();
    for (const ServerSyncPlan::Positions::Put &put : plan.put) {
      *steps << [this, put](const ServerSyncApi::Done &put_done) {
        const qint64 heard_ms = ResumeRecord::ClockMilliseconds(put.record.t);
        api_->SetPosition(put.song_id, put.record.pos_ms, heard_ms, [this, put, heard_ms, put_done](const Result &put_result) {
          if (put_result.ok || put_result.not_found) state_->SetSent(QMap<QString, qint64>{{put.record.work, heard_ms}});
          if (put_result.ok && !api_->has_comments()) state_->SetMark(put.song_id, true);
          put_done(put_result.not_found ? Result::Ok() : put_result);
        });
      };
    }
    const std::shared_ptr<QList<Step>> remove_steps = std::make_shared<QList<Step>>();
    for (const QString &song_id : plan.remove) {
      *remove_steps << [this, song_id](const ServerSyncApi::Done &remove_done) {
        api_->RemovePosition(song_id, [this, song_id, remove_done](const Result &remove_result) {
          if (remove_result.ok || remove_result.not_found) state_->SetMark(song_id, false);
          remove_done(remove_result.not_found ? Result::Ok() : remove_result);
        });
      };
    }
    // Only removed after the new ones were created, so there's rather one too many than none when it's interrupted.
    RunSteps(steps, [this, remove_steps, done](const Result &put_result) {
      if (put_result.ok) RunSteps(remove_steps, done);
      else done(put_result);
    });
  });

}

// Ratings and favorites

float ServerSync::ResolveRating(const QString &song_id, const int server_value, const float server_rating) {
  return state_ ? state_->ResolveRating(song_id, server_value, server_rating) : server_rating;
}

void ServerSync::Rate(const QStringList &song_ids, const float rating) {

  if (!IsActive(Content::Ratings)) return;
  for (const QString &song_id : song_ids) {
    if (!song_id.isEmpty()) state_->SetRating(song_id, rating);
  }
  // From 0 to 10, where the server only has steps of two an odd value is rounded.
  if (qRound(rating * 10.0F) % 2 == 1 && api_->ServerRating(0.1F) == api_->ServerRating(0.2F)) Q_EMIT HalfStarRounded();
  Schedule(delay_ms_);

}

void ServerSync::SyncRatings(const ServerSyncApi::Done &done) {

  const std::shared_ptr<QList<Step>> steps = std::make_shared<QList<Step>>();
  const QMap<QString, ServerSyncState::Rating> ratings = state_->PendingRatings();
  for (QMap<QString, ServerSyncState::Rating>::const_iterator it = ratings.begin(); it != ratings.end(); ++it) {
    const QString song_id = it.key();
    const float rating = it->rating;
    *steps << [this, song_id, rating](const ServerSyncApi::Done &rating_done) {
      api_->SetRating(song_id, rating, [this, song_id, rating, rating_done](const Result &result) {
        // The server doesn't have the song anymore.
        if (result.ok || result.not_found) state_->RatingSent(song_id, rating, api_->ServerRating(rating));
        rating_done(result.not_found ? Result::Ok() : result);
      });
    };
  }
  RunSteps(steps, done);

}

void ServerSync::SetFavorite(const QStringList &song_ids, const bool favorite) {

  if (!IsActive(Content::Favorites)) return;
  for (const QString &song_id : song_ids) {
    if (!song_id.isEmpty()) state_->SetFavorite(song_id, favorite);
  }
  Schedule(0);

}

void ServerSync::SyncFavorites(const ServerSyncApi::Done &done) {

  const std::shared_ptr<QList<Step>> steps = std::make_shared<QList<Step>>();
  const QMap<QString, bool> favorites = state_->pending_favorites();
  for (QMap<QString, bool>::const_iterator it = favorites.begin(); it != favorites.end(); ++it) {
    const QString song_id = it.key();
    const bool favorite = it.value();
    *steps << [this, song_id, favorite](const ServerSyncApi::Done &favorite_done) {
      api_->SetFavorite(song_id, favorite, [this, song_id, favorite, favorite_done](const Result &result) {
        if (result.ok || result.not_found) state_->FavoriteSent(song_id, favorite);
        favorite_done(result.not_found ? Result::Ok() : result);
      });
    };
  }
  RunSteps(steps, done);

}

void ServerSync::LoadFavorites(const ServerSyncApi::Receive<SongList> &receive) {

  if (!state_ || !api_->Ready()) {
    receive(NoAccount(), SongList());
    return;
  }
  api_->GetFavorites([this, receive](const Result &result, const SongList &songs) {
    SongList favorites;
    for (const Song &song : songs) {
      if (state_->pending_favorites().value(song.song_id(), true)) favorites << song;
    }
    receive(result, favorites);
  });

}

// Queue

void ServerSync::QueueChanged(const ServerSyncPlan::Queue &queue) {

  if (!IsActive(Content::Queue) || !queue.is_valid()) return;
  queue_ = queue;
  Schedule(delay_ms_);

}

void ServerSync::SyncQueue(const ServerSyncApi::Done &done) {

  if (!queue_ && !look_for_queue_) {
    done(Result::Ok());
    return;
  }

  const auto send = [this, done]() {
    if (!queue_) {
      done(Result::Ok());
      return;
    }
    const ServerSyncPlan::Queue mine = *queue_;
    api_->SaveQueue(mine, [this, mine, done](const Result &result) {
      if (result.ok) {
        state_->SetQueueSent(mine.Signature());
        if (queue_ && queue_->time_ms == mine.time_ms) queue_.reset();
      }
      done(result);
    });
  };

  // A queue that couldn't be sent for a long time doesn't replace one that is newer meanwhile.
  if (queue_ && now_() - queue_->time_ms <= kMinuteMsec) {
    send();
    return;
  }

  api_->GetQueue([this, send, done](const Result &result, const ServerSyncApi::Queue &theirs) {
    if (!result.ok) {
      done(result);
      return;
    }
    look_for_queue_ = false;
    QStringList song_ids;
    for (const Song &song : theirs.songs) song_ids << song.song_id();
    const bool foreign = !song_ids.isEmpty() && theirs.changed_ms != state_->queue_seen_ms() && ServerSyncPlan::QueueSignature(song_ids, song_ids[theirs.index], theirs.position_ms) != state_->queue_sent();
    if (foreign && (!queue_ || theirs.changed_ms > queue_->time_ms)) {
      queue_.reset();
      Q_EMIT QueueOffered(theirs);
      done(Result::Ok());
      return;
    }
    send();
  });

}

void ServerSync::QueueAnswered(const ServerSyncApi::Queue &queue) {
  if (state_) state_->SetQueueSeen(queue.changed_ms);
}

bool ServerSync::HeardLaterHere(const ServerSyncApi::Queue &queue) const {

  if (!store_ || queue.index < 0 || queue.index >= queue.songs.count()) return false;
  const WorkInfo info = resolve_(queue.songs[queue.index]);
  if (!info.is_valid()) return false;
  const ResumeRecord record = store_->Find(info.work, info.work_alt);
  return record.is_valid() && record.is_in_progress() && ResumeRecord::ClockMilliseconds(record.t) > queue.changed_ms;

}

// Playlists

void ServerSync::LoadPlaylists(const ServerSyncApi::Receive<ServerSyncApi::PlaylistList> &receive) {

  if (!state_ || !api_->Ready()) {
    receive(NoAccount(), ServerSyncApi::PlaylistList());
    return;
  }
  api_->GetPlaylists([this, receive](const Result &result, const ServerSyncApi::PlaylistList &playlists) {
    // Only a complete answer tells that a playlist was deleted.
    if (result.ok && !result.incomplete && IsActive(Content::Playlists)) {
      QSet<QString> ids;
      for (const ServerSyncApi::Playlist &playlist : playlists) ids.insert(playlist.id);
      state_->PlaylistsSeen(ids, now_());
    }
    receive(result, playlists);
  });

}

void ServerSync::LoadPlaylist(const ServerSyncApi::Playlist &playlist, const ServerSyncApi::Receive<SongList> &receive) {

  if (!state_ || !api_->Ready()) {
    receive(NoAccount(), SongList());
    return;
  }
  api_->GetPlaylist(playlist.id, [this, playlist, receive](const Result &result, const ServerSyncApi::PlaylistSongs &current) {
    if (!result.ok || !IsActive(Content::Playlists)) {
      receive(result, current.songs);
      return;
    }
    const QStringList song_ids = current.song_ids();
    state_->RememberPlaylist(ServerSyncState::PlaylistCopy{playlist.id, playlist.name, song_ids, 0});
    receive(result, current.songs);
  });

}

void ServerSync::EditPlaylist(const QString &id, const QStringList &before, const QStringList &after) {

  if (!IsActive(Content::Playlists)) return;
  state_->EditPlaylist(id, before, after);
  Schedule(delay_ms_);

}

void ServerSync::SyncPlaylists(const ServerSyncApi::Done &done) {

  const std::shared_ptr<QList<Step>> steps = std::make_shared<QList<Step>>();
  const QMap<QString, ServerSyncState::PlaylistEdit> edits = state_->playlist_edits();
  for (QMap<QString, ServerSyncState::PlaylistEdit>::const_iterator it = edits.begin(); it != edits.end(); ++it) {
    const QString id = it.key();
    const ServerSyncState::PlaylistEdit edit = it.value();
    *steps << [this, id, edit](const ServerSyncApi::Done &edit_done) { SyncPlaylist(id, edit, edit_done); };
  }
  RunSteps(steps, done);

}

void ServerSync::SyncPlaylist(const QString &id, const ServerSyncState::PlaylistEdit &edit, const ServerSyncApi::Done &done) {

  api_->GetPlaylist(id, [this, id, edit, done](const Result &result, const ServerSyncApi::PlaylistSongs &current) {
    if (!result.ok) {
      // It was deleted, the copy can be restored.
      if (result.not_found) state_->ReplaceEdit(id, edit, ServerSyncState::PlaylistEdit());
      done(result.not_found ? Result::Ok() : result);
      return;
    }
    if (result.incomplete) {
      // The positions of the songs wouldn't be right.
      state_->ReplaceEdit(id, edit, ServerSyncState::PlaylistEdit());
      done(NotAccepted());
      return;
    }
    const QStringList current_ids = current.song_ids();
    const QStringList target = ServerSyncPlan::IsInterruptedReplace(edit.base, edit.mine, current_ids) ? edit.mine : ServerSyncPlan::MergePlaylist(edit.base, edit.mine, current_ids);
    api_->ChangePlaylist(id, current, target, [this, id, edit, target, done](const Result &change_result) {
      if (!change_result.ok) {
        // Otherwise the songs would be added again every time.
        if (change_result.rejected) state_->ReplaceEdit(id, edit, ServerSyncState::PlaylistEdit());
        done(change_result);
        return;
      }
      // Changes made meanwhile are based on what was just sent.
      if (state_->playlist_edits().value(id) == edit) state_->ReplaceEdit(id, edit, ServerSyncState::PlaylistEdit());
      else state_->ReplaceEdit(id, state_->playlist_edits().value(id), ServerSyncState::PlaylistEdit{edit.mine, state_->playlist_edits().value(id).mine});
      // Not every server replaces the songs as it should, that's reported, but not tried again and again.
      api_->GetPlaylist(id, [target, done](const Result &read_result, const ServerSyncApi::PlaylistSongs &changed) {
        if (read_result.ok && changed.song_ids() != target) {
          done(NotAccepted());
          return;
        }
        done(Result::Ok());
      });
    });
  });

}

void ServerSync::RenamePlaylist(const QString &id, const QString &name, const ServerSyncApi::Done &done) {
  if (!IsActive(Content::Playlists) || !api_->Ready()) done(NoAccount());
  else api_->RenamePlaylist(id, name, done);
}

void ServerSync::DeletePlaylist(const ServerSyncApi::Playlist &playlist, const ServerSyncApi::Done &done) {

  if (!IsActive(Content::Playlists) || !api_->Ready()) {
    done(NoAccount());
    return;
  }
  api_->GetPlaylist(playlist.id, [this, playlist, done](const Result &result, const ServerSyncApi::PlaylistSongs &current) {
    if (!result.ok) {
      done(result);
      return;
    }
    const ServerSyncState::PlaylistCopy copy{playlist.id, playlist.name, current.song_ids(), now_()};
    // Stored before, the answer could get lost.
    state_->RememberPlaylist(ServerSyncState::PlaylistCopy{copy.id, copy.name, copy.song_ids, 0});
    api_->DeletePlaylist(playlist.id, [this, copy, done](const Result &delete_result) {
      if (delete_result.ok) {
        state_->RememberPlaylist(copy);
        state_->ReplaceEdit(copy.id, state_->playlist_edits().value(copy.id), ServerSyncState::PlaylistEdit());
      }
      done(delete_result);
    });
  });

}

void ServerSync::RestorePlaylist(const ServerSyncState::PlaylistCopy &copy, const ServerSyncApi::Done &done) {

  if (!IsActive(Content::Playlists) || !api_->Ready()) {
    done(NoAccount());
    return;
  }
  api_->CreatePlaylist(copy.name, copy.song_ids, [this, copy, done](const Result &result) {
    if (result.ok) state_->ForgetPlaylist(copy.id);
    done(result);
  });

}
