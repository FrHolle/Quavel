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

#include "resumemanager.h"

#include <algorithm>
#include <cstdlib>

#include <QCoreApplication>
#include <QDateTime>
#include <QRegularExpression>
#include <QTimer>

#include "constants/spokenworkssettings.h"
#include "constants/timeconstants.h"
#include "collection/collectionbackend.h"
#include "core/logging.h"
#include "core/player.h"
#include "core/settings.h"
#include "playlist/playlist.h"
#include "playlist/playlistitem.h"
#include "playlist/playlistmanager.h"
#include "resumestore.h"
#include "workkey.h"

using namespace Qt::Literals::StringLiterals;
using namespace SpokenWorksSettings;

namespace {

// A new resume position is only made after listening longer than this, sampling a work leaves nothing behind.
constexpr qint64 kMinListenedMsec = 2LL * 60 * 1000;
// Positions this close to the start aren't worth continuing at.
constexpr qint64 kMinResumeMsec = 5000;
// A track counts as played to the end in the last 30 seconds, or after 97 percent.
constexpr qint64 kNearEndMsec = 30000;
constexpr double kNearEndRatio = 0.97;
constexpr int kTickMsec = 1000;
// Regular saves while playing, every 15 seconds.
constexpr int kTicksPerSave = 15;
// Looking for the saved chapter while the tags of the playlist are loading, for up to 10 seconds.
constexpr int kPendingJumpTries = 20;
constexpr int kPendingJumpIntervalMsec = 500;

// A live stream has no length, a file from the internet has one.
bool IsRadio(const Song &song) { return song.is_radio() && song.length_nanosec() <= 0; }

}  // namespace

ResumeManager::ResumeManager(const SharedPtr<Player> player, const SharedPtr<PlaylistManager> playlist_manager, const SharedPtr<ResumeStore> store, const SharedPtr<CollectionBackend> collection_backend, QObject *parent)
    : QObject(parent),
      player_(player),
      playlist_manager_(playlist_manager),
      store_(store),
      collection_backend_(collection_backend),
      tick_timer_(new QTimer(this)),
      resolver_([this](const Song &song, bool *complete) { return AlbumSongs(song, complete); }),
      enabled_(true),
      ask_(true),
      music_normal_speed_(true),
      music_speed_(1.0),
      radio_playing_(false),
      restarting_(false),
      prompt_row_(-1),
      prompt_timer_(new QTimer(this)),
      ticks_since_save_(0) {

  setObjectName(QLatin1String(metaObject()->className()));

  tick_timer_->setInterval(kTickMsec);
  QObject::connect(tick_timer_, &QTimer::timeout, this, &ResumeManager::Tick);

  prompt_timer_->setSingleShot(true);
  prompt_timer_->setInterval(kPromptMsec);
  QObject::connect(prompt_timer_, &QTimer::timeout, this, &ResumeManager::ContinuePrompt);

}

ResumeManager::~ResumeManager() {
  if (player_) {
    player_->SetPlayOffsetHook(nullptr);
    player_->SetPlaybackRateHook(nullptr);
  }
  Playlist::SetSpokenWorks(Playlist::SpokenWorks());
}

void ResumeManager::Init() {

  ReloadSettings();

  // The device id stays on this device, the settings group isn't exported or synced.
  {
    Settings s;
    s.beginGroup(kSettingsGroup);
    QString device_id = s.value(kDeviceId).toString();
    static const QRegularExpression valid_id(u"^[0-9a-f]{32}$"_s);
    if (!valid_id.match(device_id).hasMatch()) {
      device_id = ResumeStore::NewDeviceId();
      s.setValue(kDeviceId, device_id);
    }
    s.endGroup();
    store_->SetDeviceId(device_id);
  }

  store_->Load();

  player_->SetPlayOffsetHook([this](const Song &song, const int row, const quint64 offset_nanosec, const EngineBase::TrackChangeFlags change, bool *hold) {
    return TrackStarting(song, row, offset_nanosec, change, hold);
  });

  player_->SetPlaybackRateHook([this](const Song &song) { return PlaybackRateOf(song); });

  // Spoken word works are played in order, also with shuffle.
  Playlist::SpokenWorks spoken_works;
  spoken_works.is_spoken = [this](const Song &song) { return enabled_ && resolver_.Resolve(song).is_valid(); };
  spoken_works.is_same_work = [this](const Song &song, const Song &other) { return resolver_.IsSameWork(other, resolver_.Resolve(song)); };
  Playlist::SetSpokenWorks(spoken_works);

  QObject::connect(&*player_, &Player::Playing, this, &ResumeManager::Playing);
  QObject::connect(&*player_, &Player::Resumed, this, &ResumeManager::Playing);
  QObject::connect(&*player_, &Player::Paused, this, &ResumeManager::PausedOrStopped);
  QObject::connect(&*player_, &Player::Stopped, this, [this]() {
    tick_timer_->stop();
    CancelPrompt();
    LeaveCurrent(QString());
    radio_playing_ = false;
    Q_EMIT SpeedChanged(speed());
  });
  if (collection_backend_) {
    QObject::connect(&*collection_backend_, &CollectionBackend::SongsAdded, this, [this]() { resolver_.Clear(); });
    QObject::connect(&*collection_backend_, &CollectionBackend::SongsChanged, this, [this]() { resolver_.Clear(); });
    QObject::connect(&*collection_backend_, &CollectionBackend::SongsDeleted, this, [this]() { resolver_.Clear(); });
  }
  QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &ResumeManager::SaveNow);

}

void ResumeManager::ReloadSettings() {

  Settings s;
  s.beginGroup(kSettingsGroup);
  enabled_ = s.value(kEnabled, true).toBool();
  ask_ = s.value(kAsk, true).toBool();
  music_normal_speed_ = s.value(kMusicNormalSpeed, true).toBool();
  resolver_.SetGenres(s.value(kGenres, WorkKey::DefaultGenres()).toStringList());
  resolver_.SetMarks(WorkMarks::FromJson(s.value(kMarks).toString()));
  const QList<std::pair<const char*, QLatin1String>> expiry_settings = { { kExpiryDaysAudiobook, QLatin1String(ResumeRecord::kKindAudiobook) }, { kExpiryDaysDrama, QLatin1String(ResumeRecord::kKindDrama) }, { kExpiryDaysPodcast, QLatin1String(ResumeRecord::kKindPodcast) } };
  for (const auto &[key, kind] : expiry_settings) {
    ResumeRecord::SetExpiryDays(kind, s.value(key, ResumeRecord::DefaultExpiryDays(kind)).toInt());
  }
  s.endGroup();

  Q_EMIT WorksChanged();
  Q_EMIT SpeedChanged(speed());

}

qint64 ResumeManager::RewindMsec(const qint64 paused_msec) {

  if (paused_msec < 60LL * 1000) return 3000;
  if (paused_msec < 60LL * 60 * 1000) return 10000;
  return 30000;

}

qint64 ResumeManager::ResumeMsec(const ResumeRecord &record) {
  return std::max(0LL, record.pos_ms - RewindMsec(QDateTime::currentMSecsSinceEpoch() - ResumeRecord::ClockMilliseconds(record.t)));
}

void ResumeManager::PlayWork(const QString &name, const SongList &songs, const int index, const qint64 position_ms) {

  if (index < 0 || index >= songs.count()) return;

  const WorkInfo info = resolver_.Resolve(songs[index]);
  const auto row_of_song = [this, &songs, &info, index](Playlist *playlist) {
    return playlist ? RowOfTrack(playlist, info, WorkKey::SongKey(songs[index]), WorkKey::MetaKey(songs[index])) : -1;
  };

  // The current playlist first, then any other playlist with the chapter.
  Playlist *playlist = playlist_manager_->current();
  int row = row_of_song(playlist);
  if (row == -1) {
    const QList<Playlist*> playlists = playlist_manager_->GetAllPlaylists();
    for (Playlist *other_playlist : playlists) {
      row = row_of_song(other_playlist);
      if (row != -1) {
        playlist = other_playlist;
        break;
      }
    }
  }
  if (row == -1) {
    playlist_manager_->New(name.isEmpty() ? tr("Audiobook") : name, songs);
    playlist = playlist_manager_->current();
    row = row_of_song(playlist);
    if (row == -1) return;
  }

  PlayRow(playlist, row, position_ms);

}

void ResumeManager::PlayRow(Playlist *playlist, const int row, const qint64 position_ms) {

  playlist_manager_->SetCurrentPlaylist(playlist->id());
  playlist_manager_->SetActivePlaylist(playlist->id());

  // It's already decided where to play, so it's not asked again.
  restarting_ = true;
  player_->PlayAt(row, false, static_cast<quint64>(std::max(0LL, position_ms)) * kNsecPerMsec, EngineBase::TrackChangeType::Manual, Playlist::AutoScroll::Always, false);
  restarting_ = false;

}

void ResumeManager::MarkAlbums(const SongList &songs, const QString &mark) {

  WorkMarks marks = resolver_.marks();
  for (const Song &song : songs) {
    marks.SetAlbum(WorkKey::AlbumKey(song), mark);
  }

  Settings s;
  s.beginGroup(kSettingsGroup);
  s.setValue(kMarks, marks.ToJson());
  s.endGroup();
  resolver_.SetMarks(marks);
  Q_EMIT WorksChanged();

}

QString ResumeManager::MarkOfAlbums(const SongList &songs) const {

  if (songs.isEmpty()) return QString();
  const QString mark = resolver_.marks().Album(WorkKey::AlbumKey(songs.first()));
  return std::all_of(songs.begin(), songs.end(), [this, &mark](const Song &song) { return resolver_.marks().Album(WorkKey::AlbumKey(song)) == mark; }) ? mark : QString();

}

quint64 ResumeManager::TrackStarting(const Song &song, const int row, const quint64 offset_nanosec, const EngineBase::TrackChangeFlags change, bool *hold) {

  CancelPrompt();
  radio_playing_ = IsRadio(song);
  if (!enabled_) {
    // It was turned off while a work was playing, the speed is for music now.
    LeaveCurrent(QString());
    Q_EMIT SpeedChanged(speed());
    return offset_nanosec;
  }

  const WorkInfo info = resolver_.Resolve(song);
  const QString work = info.work;

  if (current_.is_valid() && current_.info.work != work) {
    LeaveCurrent(work);
  }

  if (work.isEmpty()) {
    current_ = Current();
    Q_EMIT SpeedChanged(speed());
    return offset_nanosec;
  }

  const bool entering = current_.info.work != work;
  const bool manual = !(change & EngineBase::TrackChangeType::Auto);
  const ResumeRecord record = store_->Find(info.work, info.work_alt);
  if (entering) {
    current_ = Current();
    current_.speed = record.is_valid() ? ResumeRecord::SafeSpeed(record.speed) : 1.0;
  }
  else if (manual && !restarting_ && current_.track_listened_ms >= kMinListenedMsec && current_.info.track != info.track && record.is_valid() && record.is_in_progress()) {
    store_->SetPrevious(CurrentRecord(record));
  }
  pending_jump_ = PendingJump();
  current_.info = info;
  current_.row = row;
  Q_EMIT SpeedChanged(speed());
  current_.pos_ms = static_cast<qint64>(offset_nanosec / kNsecPerMsec);
  current_.dur_ms = song.length_nanosec() > 0 ? song.length_nanosec() / kNsecPerMsec : 0;
  current_.track_listened_ms = 0;
  current_.touched = false;
  ticks_since_save_ = 0;

  const qint64 now_ms = QDateTime::currentMSecsSinceEpoch();

  // Starting over or going to another chapter from the menu, instead of continuing at the saved position.
  const bool jumping_away = restarting_ && record.is_valid() && record.is_in_progress() && (offset_nanosec == 0 || !record.IsTrack(info.track, info.track_alt));

  if (!entering) {
    // The next chapter of the same work, or starting over instead of continuing.
    if (jumping_away) store_->SetPrevious(record);
    if (record.is_valid() && record.is_in_progress() && offset_nanosec == 0) {
      current_.touched = true;
      SaveCurrent(false);
    }
    return offset_nanosec;
  }

  if (restarting_) {
    if (jumping_away) store_->SetPrevious(record);
    return offset_nanosec;
  }
  // Resuming the playback at startup, or a deliberate start position, wins.
  // The saved position can still be another one, like from another device, so it's kept to go back to.
  if (offset_nanosec != 0) {
    if (record.is_valid() && record.is_in_progress() && (!record.IsTrack(info.track, info.track_alt) || std::abs(record.pos_ms - current_.pos_ms) >= kMinListenedMsec)) {
      store_->SetPrevious(record);
    }
    return offset_nanosec;
  }
  if (!record.is_valid() || record.IsExpired(now_ms)) return offset_nanosec;

  const qint64 resume_ms = ResumeMsec(record);

  if (record.IsTrack(info.track, info.track_alt)) {
    if (resume_ms < kMinResumeMsec) return offset_nanosec;
    qLog(Debug) << "Continuing" << work << "at" << resume_ms << "ms";
    current_.pos_ms = resume_ms;
    // The work was listened to before, continuing it saves right away.
    current_.listened_ms = kMinListenedMsec;
    // A track that starts paused, like at startup, stays paused, the question would play it after a few seconds.
    if (ask_ && manual && !*hold) {
      *hold = true;
      StartPrompt(row, song, resume_ms);
    }
    return static_cast<quint64>(resume_ms) * kNsecPerMsec;
  }

  // Playing the album or folder from its start continues at the saved chapter, picking a chapter plays that chapter.
  if (!manual) return offset_nanosec;
  Playlist *playlist = playlist_manager_->active();
  if (!playlist || !IsFirstRowOfWork(playlist, info, row)) {
    store_->SetPrevious(record);
    return offset_nanosec;
  }

  // The tags of the other files of a playlist can still be loading, so the saved chapter is looked for again for a few seconds.
  // Until then the position isn't saved, so the start of the first chapter doesn't replace it.
  pending_jump_.info = info;
  pending_jump_.track = record.track;
  pending_jump_.track_alt = record.track_alt;
  pending_jump_.row = row;
  pending_jump_.resume_ms = resume_ms;
  pending_jump_.tries = 0;
  pending_jump_.paused = *hold;
  pending_jump_.ask = ask_ && !*hold;
  if (pending_jump_.ask) *hold = true;
  QTimer::singleShot(0, this, &ResumeManager::TryPendingJump);
  return offset_nanosec;

}

void ResumeManager::TryPendingJump() {

  if (!pending_jump_.is_valid()) return;
  // The user went on with something else meanwhile.
  if (current_.info.work != pending_jump_.info.work || current_.row != pending_jump_.row) {
    pending_jump_ = PendingJump();
    return;
  }

  Playlist *playlist = playlist_manager_->active();
  const int resume_row = playlist ? RowOfTrack(playlist, pending_jump_.info, pending_jump_.track, pending_jump_.track_alt) : -1;
  if (resume_row >= 0 && resume_row != pending_jump_.row) {
    const qint64 resume_ms = pending_jump_.resume_ms;
    qLog(Debug) << "Continuing" << pending_jump_.info.work << "at row" << resume_row << "at" << resume_ms << "ms";
    const bool ask = pending_jump_.ask;
    // Still paused from the start, unless it was played while the chapter was looked for.
    const bool paused = pending_jump_.paused && player_->GetState() != EngineBase::State::Playing;
    const int picked_row = pending_jump_.row;
    pending_jump_ = PendingJump();
    current_.listened_ms = kMinListenedMsec;
    player_->PlayAt(resume_row, ask || paused, static_cast<quint64>(resume_ms) * kNsecPerMsec, EngineBase::TrackChangeType::Manual, Playlist::AutoScroll::Maybe, false);
    if (ask && playlist->has_item_at(resume_row)) StartPrompt(picked_row, playlist->item_at(resume_row)->EffectiveMetadata(), resume_ms);
    return;
  }

  if (++pending_jump_.tries >= kPendingJumpTries) {
    qLog(Debug) << "Saved chapter of" << pending_jump_.info.work << "is not in the playlist";
    const bool ask = pending_jump_.ask;
    pending_jump_ = PendingJump();
    if (ask && player_->GetState() == EngineBase::State::Paused) player_->PlayPause();
    return;
  }
  QTimer::singleShot(kPendingJumpIntervalMsec, this, &ResumeManager::TryPendingJump);

}

void ResumeManager::Tick() {

  if (!current_.is_valid()) return;

  const SharedPtr<EngineBase> engine = player_->engine();
  if (engine) {
    const qint64 position_ns = engine->position_nanosec();
    const qint64 length_ns = engine->length_nanosec();
    if (position_ns >= 0) current_.pos_ms = position_ns / kNsecPerMsec;
    if (length_ns > 0) current_.dur_ms = length_ns / kNsecPerMsec;
  }
  current_.listened_ms += kTickMsec;
  current_.track_listened_ms += kTickMsec;
  current_.touched = true;

  if (++ticks_since_save_ >= kTicksPerSave) {
    ticks_since_save_ = 0;
    SaveCurrent(false);
  }

}

void ResumeManager::StartPrompt(const int row, const Song &song, const qint64 position_ms) {

  prompt_row_ = row;
  prompt_timer_->start();
  Q_EMIT PromptStarted(song.album(), song.title(), position_ms);

}

void ResumeManager::CancelPrompt() {

  if (!is_prompt_active()) return;
  prompt_row_ = -1;
  prompt_timer_->stop();
  Q_EMIT PromptFinished();

}

void ResumeManager::ContinuePrompt() {

  if (!is_prompt_active()) return;
  CancelPrompt();
  if (player_->GetState() == EngineBase::State::Paused) player_->PlayPause();

}

void ResumeManager::RestartPrompt() {

  if (!is_prompt_active()) return;
  const int row = prompt_row_;
  CancelPrompt();
  restarting_ = true;
  player_->PlayAt(row, false, 0, EngineBase::TrackChangeFlags(EngineBase::TrackChangeType::Manual) | EngineBase::TrackChangeType::Restart, Playlist::AutoScroll::Maybe, false);
  restarting_ = false;

}

double ResumeManager::SpeedOf(const WorkInfo &info) const {

  if (info.music_track && music_normal_speed_) return 1.0;
  if (current_.is_valid() && current_.info.work == info.work) return current_.speed;
  const ResumeRecord record = store_->Find(info.work, info.work_alt);
  return record.is_valid() ? ResumeRecord::SafeSpeed(record.speed) : 1.0;

}

double ResumeManager::PlaybackRateOf(const Song &song) {

  const WorkInfo info = enabled_ ? resolver_.Resolve(song) : WorkInfo();
  if (info.is_valid()) return SpeedOf(info);
  return IsRadio(song) || music_speed_ == 1.0 ? 0.0 : music_speed_;

}

QList<double> ResumeManager::SpeedSteps(const bool work) {

  if (work) return QList<double>() << 0.75 << 0.9 << 1.0 << 1.1 << 1.25 << 1.5 << 1.75 << 2.0 << 2.5 << 3.0;
  return QList<double>() << 0.25 << 0.5 << 0.6 << 0.7 << 0.8 << 0.9 << 1.0 << 1.25 << 1.5 << kMaxMusicSpeed;

}

double ResumeManager::NextSpeed(const QList<double> &steps, const double speed, const bool faster) {

  // The speed can be between two steps.
  constexpr double kTolerance = 0.001;
  if (faster) {
    const auto it = std::find_if(steps.begin(), steps.end(), [speed](const double step) { return step > speed + kTolerance; });
    return it == steps.end() ? speed : *it;
  }
  const auto it = std::find_if(steps.rbegin(), steps.rend(), [speed](const double step) { return step < speed - kTolerance; });
  return it == steps.rend() ? speed : *it;

}

double ResumeManager::speed() const {

  if (current_.is_valid()) return SpeedOf(current_.info);
  return radio_playing_ ? 1.0 : music_speed_;

}

ResumeManager::SpeedLimit ResumeManager::speed_limit() const {

  if (!player_->engine() || !player_->engine()->SupportsPlaybackRate()) return SpeedLimit::Unsupported;
  if (current_.is_valid()) return current_.info.music_track && music_normal_speed_ ? SpeedLimit::SongInWork : SpeedLimit::None;
  return radio_playing_ ? SpeedLimit::Radio : SpeedLimit::None;

}

void ResumeManager::SetSpeed(const double speed) {

  if (!can_change_speed()) return;

  if (!current_.is_valid()) {
    music_speed_ = std::min(ResumeRecord::SafeSpeed(speed), kMaxMusicSpeed);
    player_->ChangePlaybackRate(music_speed_);
    Q_EMIT SpeedChanged(music_speed_);
    return;
  }

  current_.speed = ResumeRecord::SafeSpeed(speed);
  player_->ChangePlaybackRate(current_.speed);
  ResumeRecord record = store_->Find(current_.info.work, current_.info.work_alt);
  if (record.is_valid() && record.is_in_progress()) {
    record.speed = current_.speed;
    store_->SetLocal(record, player_->GetState() != EngineBase::State::Playing);
  }
  Q_EMIT SpeedChanged(current_.speed);

}

void ResumeManager::SlowDown() { SetSpeed(NextSpeed(SpeedSteps(is_work_speed()), speed(), false)); }

void ResumeManager::SpeedUp() { SetSpeed(NextSpeed(SpeedSteps(is_work_speed()), speed(), true)); }

void ResumeManager::ResetSpeed() { SetSpeed(1.0); }

void ResumeManager::Playing() {

  // Play was pressed while asking.
  CancelPrompt();
  if (current_.is_valid()) tick_timer_->start();

}

void ResumeManager::PausedOrStopped() {

  tick_timer_->stop();
  if (current_.is_valid()) SaveCurrent(true);

}

void ResumeManager::SaveNow() {

  if (current_.is_valid()) SaveCurrent(true);
  store_->Flush();

}

void ResumeManager::SaveCurrent(const bool commit) {

  if (!current_.is_valid() || !current_.touched || pending_jump_.is_valid()) return;

  const ResumeRecord existing = store_->Find(current_.info.work, current_.info.work_alt);
  const bool has_record = existing.is_valid() && existing.is_in_progress();
  if (!has_record && current_.listened_ms < kMinListenedMsec) return;

  ResumeRecord record = CurrentRecord(existing);
  record.state = QLatin1String(ResumeRecord::kStateInProgress);

  // Nothing changed since the last save, a pause right after a save doesn't need a new clock value.
  if (has_record && existing.track == record.track && existing.pos_ms == record.pos_ms && !commit) return;

  store_->SetLocal(record, commit);

}

bool ResumeManager::NearEnd() const {

  if (current_.dur_ms <= 0) return false;
  return current_.dur_ms - current_.pos_ms <= kNearEndMsec || static_cast<double>(current_.pos_ms) >= kNearEndRatio * static_cast<double>(current_.dur_ms);

}

void ResumeManager::LeaveCurrent(const QString &next_work) {

  if (!current_.is_valid()) return;

  if (NearEnd() && next_work != current_.info.work) {
    Playlist *playlist = playlist_manager_->active();
    int next_row = -1;
    if (playlist) {
      for (int i = current_.row + 1; i < playlist->rowCount(); ++i) {
        if (resolver_.IsSameWork(playlist->item_at(i)->EffectiveMetadata(), current_.info)) {
          next_row = i;
          break;
        }
      }
    }
    const ResumeRecord existing = store_->Find(current_.info.work, current_.info.work_alt);
    if (next_row >= 0) {
      // A chapter ended and the playlist went on with something else, continue with the next chapter of the work.
      current_.info = resolver_.Resolve(playlist->item_at(next_row)->EffectiveMetadata());
      current_.pos_ms = 0;
      current_.dur_ms = 0;
      current_.touched = true;
      SaveCurrent(true);
    }
    else if ((existing.is_valid() && existing.is_in_progress()) || current_.listened_ms >= kMinListenedMsec) {
      ResumeRecord record = CurrentRecord(existing);
      record.state = QLatin1String(ResumeRecord::kStateFinished);
      qLog(Debug) << "Finished" << current_.info.work;
      store_->SetLocal(record, true);
    }
  }
  else {
    SaveCurrent(true);
  }

  current_ = Current();

}

int ResumeManager::RowOfTrack(Playlist *playlist, const WorkInfo &info, const QString &track, const QString &track_alt) const {

  ResumeRecord record;
  record.track = track;
  record.track_alt = track_alt;
  for (int i = 0; i < playlist->rowCount(); ++i) {
    const Song song = playlist->item_at(i)->EffectiveMetadata();
    if (resolver_.IsSameWork(song, info) && record.IsTrack(WorkKey::SongKey(song), WorkKey::MetaKey(song))) return i;
  }
  return -1;

}

bool ResumeManager::IsFirstRowOfWork(Playlist *playlist, const WorkInfo &info, const int row) const {

  for (int i = 0; i < row && i < playlist->rowCount(); ++i) {
    if (resolver_.IsSameWork(playlist->item_at(i)->EffectiveMetadata(), info)) return false;
  }
  return true;

}

SongList ResumeManager::AlbumSongs(const Song &song, bool *complete) const {

  if (collection_backend_) {
    const SongList songs = collection_backend_->GetAlbumSongs(song.effective_albumartist(), song.album());
    if (!songs.isEmpty()) return songs;
  }

  // Files outside of the collection, their tags can still be loading.
  *complete = false;
  SongList songs;
  const Playlist *playlist = playlist_manager_->active();
  if (playlist) {
    for (int i = 0; i < playlist->rowCount(); ++i) {
      const Song playlist_song = playlist->item_at(i)->EffectiveMetadata();
      if (playlist_song.album().compare(song.album(), Qt::CaseInsensitive) == 0) songs << playlist_song;
    }
  }
  return songs;

}

ResumeRecord ResumeManager::CurrentRecord(const ResumeRecord &existing) const {

  ResumeRecord record = existing;
  if (!existing.is_valid()) {
    record.work = current_.info.work;
    record.work_alt = current_.info.work_alt;
  }
  record.kind = current_.info.kind;
  record.track = current_.info.track;
  record.track_alt = current_.info.track_alt;
  record.pos_ms = current_.pos_ms;
  record.track_dur_ms = current_.dur_ms;
  record.speed = current_.speed;
  return record;

}
