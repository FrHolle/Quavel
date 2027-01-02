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

#ifndef RESUMEMANAGER_H
#define RESUMEMANAGER_H

#include <QObject>
#include <QList>
#include <QString>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "engine/enginebase.h"
#include "resumerecord.h"
#include "workresolver.h"

class QTimer;
class Player;
class PlaylistManager;
class Playlist;
class ResumeStore;
class CollectionBackend;

// Remembers the position of each spoken word work, so playing music in between doesn't lose it.
// Music is played, spoken word works are continued: see releases/KONZEPT-hoerpositionen.md, section 6.
class ResumeManager : public QObject {
  Q_OBJECT

 public:
  explicit ResumeManager(const SharedPtr<Player> player, const SharedPtr<PlaylistManager> playlist_manager, const SharedPtr<ResumeStore> store, const SharedPtr<CollectionBackend> collection_backend, QObject *parent = nullptr);
  ~ResumeManager() override;

  void Init();

  // Seconds rewound when continuing, by the time since the position was saved, see section 6.2.
  static qint64 RewindMsec(const qint64 paused_msec);

  // Called by Player::PlayAt() for every track that starts, returns the offset to start it at.
  quint64 TrackStarting(const Song &song, const int row, const quint64 offset_nanosec, const EngineBase::TrackChangeFlags change, bool *hold);

  static constexpr int kPromptMsec = 5000;
  bool is_prompt_active() const { return prompt_row_ >= 0; }
  const WorkResolver &resolver() const { return resolver_; }
  WorkInfo Resolve(const Song &song) { return resolver_.Resolve(song); }
  SharedPtr<ResumeStore> store() const { return store_; }

  // Plays the songs of a work at the position without asking, in a playlist that has them or in a new one.
  void PlayWork(const QString &name, const SongList &songs, const int index, const qint64 position_ms);
  // Plays the row of the playlist at the position without asking.
  void PlayRow(Playlist *playlist, const int row, const qint64 position_ms);
  // The position to continue the record at, a bit before the saved one.
  static qint64 ResumeMsec(const ResumeRecord &record);
  // Why the speed can't be changed.
  enum class SpeedLimit {
    None,
    Unsupported,  // The element for the tempo is missing.
    Radio,  // A live stream can't be played faster or slower.
    SongInWork  // A song in an audiobook is played at normal speed.
  };
  static constexpr double kMaxMusicSpeed = 2.0;
  // The speeds to choose from, music is mostly slowed down for practising, works are mostly played faster.
  static QList<double> SpeedSteps(const bool work);
  // The next speed of the steps, or the same speed when there is no slower or faster one.
  static double NextSpeed(const QList<double> &steps, const double speed, const bool faster);
  // Speed of the current spoken word work, or the speed for music.
  double speed() const;
  // Whether the speed belongs to a spoken word work, otherwise it's for music, also when nothing is playing.
  bool is_work_speed() const { return current_.is_valid(); }
  SpeedLimit speed_limit() const;
  bool can_change_speed() const { return speed_limit() == SpeedLimit::None; }
  // Treats the albums of the songs as the kind or as music, an empty mark detects them again.
  void MarkAlbums(const SongList &songs, const QString &mark);
  // The mark all albums of the songs have, or an empty string.
  QString MarkOfAlbums(const SongList &songs) const;

 Q_SIGNALS:
  // Asks whether to continue at the position, playback waits until ContinuePrompt() or RestartPrompt(), and continues by itself after kPromptMsec.
  void PromptStarted(const QString &work_title, const QString &track_title, const qint64 position_ms);
  void PromptFinished();
  // Genres or marks changed, so other albums can be works now.
  void WorksChanged();
  // The speed changed, or it's now for something else, like for music instead of a work.
  void SpeedChanged(const double speed);

 public Q_SLOTS:
  // Continues at the saved position.
  void ContinuePrompt();
  // Plays the track that was picked from its start.
  void RestartPrompt();

  // Changes the speed of the current work and remembers it, or the speed for music until quitting.
  void SetSpeed(const double speed);
  void SlowDown();
  void SpeedUp();
  void ResetSpeed();

  void ReloadSettings();
  // Commits the current position and writes the file, when quitting.
  void SaveNow();

 private Q_SLOTS:
  void Tick();
  void TryPendingJump();
  void Playing();
  void PausedOrStopped();

 private:
  struct Current {
    WorkInfo info;
    int row = -1;
    qint64 pos_ms = 0;
    qint64 dur_ms = 0;
    qint64 listened_ms = 0;
    // Listened to in the current track, so stepping through the chapters isn't taken for listening.
    qint64 track_listened_ms = 0;
    // Whether the position changed since the track started, waiting at the saved position doesn't save it again.
    bool touched = false;
    // Speed of the work, also when it has no record yet.
    double speed = 1.0;
    bool is_valid() const { return info.is_valid(); }
  };

  struct PendingJump {
    WorkInfo info;
    QString track;
    QString track_alt;
    int row = -1;
    qint64 resume_ms = 0;
    int tries = 0;
    bool ask = false;
    // The track started paused without a question, so the chapter does too.
    bool paused = false;
    bool is_valid() const { return info.is_valid(); }
  };

  // Songs of the album of the song, from the collection or else from the playlist.
  SongList AlbumSongs(const Song &song, bool *complete) const;
  // The record of the current work with its new position, keeps the key it was stored with and the fields of newer versions.
  ResumeRecord CurrentRecord(const ResumeRecord &existing) const;

  // Speed the song is played at.
  double SpeedOf(const WorkInfo &info) const;
  // Rate of the engine for the song, 0 for music at normal speed, which is played without the element for the tempo.
  double PlaybackRateOf(const Song &song);

  void StartPrompt(const int row, const Song &song, const qint64 position_ms);
  void CancelPrompt();

  // Saves the position of the current work, commit marks it as worth syncing.
  void SaveCurrent(const bool commit);
  // Leaves the current work, next_work is the work of the next track or empty for music or the end of the playlist.
  void LeaveCurrent(const QString &next_work);
  bool NearEnd() const;
  // Row of the record's track in the active playlist, -1 if it's not there.
  int RowOfTrack(Playlist *playlist, const WorkInfo &info, const QString &track, const QString &track_alt) const;
  // Whether row is the first row of the work in the playlist, which is where playing an album or a folder starts.
  bool IsFirstRowOfWork(Playlist *playlist, const WorkInfo &info, const int row) const;

 private:
  SharedPtr<Player> player_;
  SharedPtr<PlaylistManager> playlist_manager_;
  SharedPtr<ResumeStore> store_;
  SharedPtr<CollectionBackend> collection_backend_;
  QTimer *tick_timer_;
  WorkResolver resolver_;
  bool enabled_;
  bool ask_;
  bool music_normal_speed_;
  // Speed for music, never saved.
  double music_speed_;
  bool radio_playing_;
  bool restarting_;
  // The row that was picked while asking, -1 when not asking.
  int prompt_row_;
  QTimer *prompt_timer_;
  Current current_;
  PendingJump pending_jump_;
  int ticks_since_save_;
};

#endif  // RESUMEMANAGER_H
