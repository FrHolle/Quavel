/*
 * Strawberry Music Player
 * Copyright 2027, Strawberrytag contributors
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

#ifndef TITLESYNCMODULE_H
#define TITLESYNCMODULE_H

#include <array>

#include <QtGlobal>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QPair>
#include <QString>
#include <QUrl>

#include "collection/collectionbackend.h"
#include "core/song.h"
#include "includes/shared_ptr.h"
#include "syncdocument.h"
#include "syncmodule.h"
#include "syncsongs.h"
#include "titlestats.h"

// Syncs the ratings and the play counts of the songs: "titles-0" to "titles-f" in the sync folder. Both are off until they are turned on, and then
// wait for Confirm(), so the user can see first what would change.
//
// Plays are counted by what happens (CollectionBackend::SongsStatisticsEdited), not by comparing numbers: a number in the collection is only
// the result of what all devices have counted. Comparing is only for the start, for what was played while this didn't run.
class TitleSyncModule : public SyncModule {
  Q_OBJECT

 public:
  explicit TitleSyncModule(const SharedPtr<CollectionBackend> collection_backend, QObject *parent = nullptr);

  static constexpr char kRatings[] = "ratings";
  static constexpr char kPlayCounts[] = "playcounts";
  static constexpr char kSaveRatings[] = "save_synced_ratings";

  void Init(const SyncServices &services) override;
  bool enabled() const override { return ratings_ || plays_; }
  bool uses_songs() const override { return true; }
  bool StateOpened(QString *error) override;
  // The state isn't open yet, StateOpened() restores the clock.
  SyncTimestamp LatestTimestamp() const override { return SyncTimestamp(); }
  void DeviceIdChanged(const QString &device_id) override;
  SharedPtr<SyncJob> CreateJob() override;
  void Finish(SharedPtr<SyncJob> job, int *other_devices, QStringList *errors) override;

  bool ratings() const { return ratings_; }
  bool play_counts() const { return plays_; }
  bool save_ratings() const { return save_ratings_; }
  // Also saves the settings.
  void SetOptions(const bool ratings, const bool play_counts, const bool save_ratings);

  // What Confirm() would do.
  struct Preview {
    Preview() : ratings(false), plays(false), ratings_in(0), ratings_out(0), plays_in(0), plays_out(0) {}
    bool is_valid() const { return ratings || plays; }
    bool ratings;
    bool plays;
    int ratings_in;   // Songs that get another rating here.
    int ratings_out;  // Ratings from here for the other devices.
    int plays_in;
    int plays_out;
  };
  const Preview &preview() const { return preview_; }
  // Something is turned on that wasn't confirmed yet.
  bool needs_preview() const { return (ratings_ && !ratings_joined_) || (plays_ && !plays_joined_); }
  void Confirm();

  // Songs of other devices that are not used here.
  int missing() const { return missing_; }
  int ambiguous() const { return ambiguous_; }

 Q_SIGNALS:
  void StatusChanged();

 private Q_SLOTS:
  void ReadingStarted();
  void SongsSeen(const SongList &songs);
  void SongsUpdated(const QList<qint64> &ids);
  void SongsStatisticsEdited(const SongList &songs, const CollectionBackend::StatisticsChange change);
  void SongsRatingChanged(const SongList &songs);
  void SongsSynced(const SongList &songs);

 private:
  // What the collection has.
  struct Local {
    Local() : collection_id(-1), rating(0.0F), playcount(0), skipcount(0), last_played(0) {}
    int collection_id;
    QUrl url;
    float rating;
    qint64 playcount;
    qint64 skipcount;
    qint64 last_played;
  };

  // What this device publishes, and what the collection had last, as far as this module knows.
  struct Own {
    Own() : rating_known(false), plays_known(false), seen_collection_id(-1), seen_rating(0.0F), seen_playcount(0), seen_skipcount(0), seen_last_played(0) {}
    bool rating_known;
    TitleStats::Rating rating;
    bool plays_known;
    TitleStats::Plays plays;
    int seen_collection_id;
    float seen_rating;
    qint64 seen_playcount;
    qint64 seen_skipcount;
    qint64 seen_last_played;
  };

  struct Remote {
    Remote() : desktop(false) {}
    bool desktop;
    TitleStats::Record record;
  };

  // The records of the other devices for one song.
  struct Matched {
    QList<TitleStats::Rating> ratings;
    QList<TitleStats::Plays> plays;
    QList<TitleStats::Plays> desktop_plays;
  };

  struct PendingEdit {
    SongList songs;
    bool rating = false;
    CollectionBackend::StatisticsChange change = CollectionBackend::StatisticsChange::Played;
  };

  bool ratings_active() const { return ratings_ && ratings_joined_; }
  bool plays_active() const { return plays_ && plays_joined_; }
  bool IsListening() const;

  static Local MakeLocal(const Song &song);
  // Takes in the whole collection after it was read.
  void EnsureProcessed();
  void ApplyEdit(const PendingEdit &edit);
  void EditPlays(const Song &song, const CollectionBackend::StatisticsChange change);
  void EditRating(const Song &song);

  TitleStats::Rating MergedRating(const qint64 id) const;
  TitleStats::Totals MergedPlays(const qint64 id) const;
  // A newer epoch of another device: what was counted here before doesn't count anymore.
  bool AdoptEpoch(const qint64 id, Own *own) const;
  static qint64 KnownCounts(const QList<TitleStats::Plays> &plays, const SyncTimestamp &epoch, const bool skips);

  void TakeInLocal(const qint64 id, const bool from_file);
  void Project(const qint64 id);
  void ProjectAll();
  void SendUpdates();

  void RebuildMatches();
  void UpdatePreview();
  void SaveOwn(const qint64 id, const Own &own);
  void StoreRemote(const QString &device_id, const Remote &remote);
  void MoveOwnToDevice(const QString &old_device_id);
  void MarkDirty(const qint64 id);
  void MarkAllDirty();
  void ScheduleWrite();
  void RestoreClock();
  bool IsUsable(const SyncTimestamp &time) const;

 private:
  SharedPtr<CollectionBackend> collection_backend_;
  SyncServices services_;
  bool ratings_;
  bool plays_;
  bool save_ratings_;
  // Confirmed once. What this device has published stays in its files when it's turned off later, so the others don't lose it.
  bool ratings_joined_;
  bool plays_joined_;
  bool loaded_;
  bool processed_;
  QHash<qint64, Own> own_;      // By the id of SyncSongs.
  QHash<qint64, Local> local_;  // The same, only songs in the collection.
  QHash<QString, QHash<QString, Remote>> remote_;  // By device id and uid.
  QHash<qint64, Matched> matched_;
  QList<PendingEdit> pending_edits_;
  QList<CollectionBackend::SyncedStatistics> updates_;
  Preview preview_;
  int missing_;
  int ambiguous_;
  SyncDocument::FileStamps stamps_;
  // A file is written when its generation is newer than the written one.
  std::array<int, TitleStats::kFileCount> generations_;
  std::array<int, TitleStats::kFileCount> written_;
  std::array<SyncDocument, TitleStats::kFileCount> documents_;
  std::array<int, TitleStats::kFileCount> document_generations_;
  QElapsedTimer last_write_;
};

#endif  // TITLESYNCMODULE_H
