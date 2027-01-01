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

#include <algorithm>
#include <memory>
#include <utility>

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include "core/logging.h"
#include "core/settings.h"
#include "resumesync.h"
#include "syncfolder.h"
#include "syncsongtracker.h"
#include "syncstate.h"
#include "titlesyncmodule.h"

using namespace Qt::Literals::StringLiterals;
using TitleStats::kFileCount;
using TitleStats::Plays;
using TitleStats::Rating;
using TitleStats::Record;
using TitleStats::Totals;
using StatisticsChange = CollectionBackend::StatisticsChange;

namespace {

constexpr int kWriteDelayMsec = 60 * 1000;
// Every song that was played changes a file, which the sync program then transfers.
constexpr qint64 kWriteIntervalMsec = 5 * 60 * 1000;

constexpr char kStateDevice[] = "titles/device";
constexpr char kStateRatingsJoined[] = "titles/ratings_joined";
constexpr char kStatePlaysJoined[] = "titles/plays_joined";

class TitleSyncJob : public SyncJob {
 public:
  struct File {
    File() : index(0), generation(0), changed(false) {}
    int index;
    int generation;
    bool changed;
    SyncDocument document;
  };

  TitleSyncJob(const QList<File> &files, const SyncDocument::FileStamps &file_stamps) : files_(files), stamps(file_stamps), device_count(0) {}

  bool Run(const SyncFolder &folder, const Context &context, QString *error) override {
    QStringList names;
    for (int i = 0; i < kFileCount; ++i) names << TitleStats::FileName(i);
    others = SyncDocument::ReadOthers(folder, context.device_id, context.identity, names, QLatin1String(TitleStats::kFormat), TitleStats::kVersion, &stamps);
    device_count = static_cast<int>(folder.OtherDevices(context.device_id).count());
    return Write(folder, context, error);
  }

  bool RunOnQuit(const SyncFolder &folder, const Context &context, QString *error) override { return Write(folder, context, error); }

 private:
  bool Write(const SyncFolder &folder, const Context &context, QString *error) {
    for (const File &file : std::as_const(files_)) {
      const bool exists = folder.HasDeviceFile(context.device_id, file.document.name);
      if (exists ? !file.changed : file.document.content["records"_L1].toArray().isEmpty()) continue;
      const SyncDocument::WriteResult result = file.document.WriteOwn(folder, context.device_id, context.identity, context.app, error);
      if (result == SyncDocument::WriteResult::Error) return false;
      if (result == SyncDocument::WriteResult::Copied) {
        profile_copied = true;
        return true;
      }
      if (result == SyncDocument::WriteResult::Written) wrote = true;
    }
    for (const File &file : std::as_const(files_)) written.insert(file.index, file.generation);
    return true;
  }

 private:
  QList<File> files_;

 public:
  SyncDocument::FileStamps stamps;
  QList<SyncDocument::RemoteFile> others;
  QHash<int, int> written;
  int device_count;
  bool wrote = false;
};

bool Exec(QSqlQuery *q) {
  if (q->exec()) return true;
  qLog(Error) << "Sync ratings and play counts:" << q->lastError().text();
  return false;
}

}  // namespace

TitleSyncModule::TitleSyncModule(const SharedPtr<CollectionBackend> collection_backend, QObject *parent)
    : SyncModule(parent),
      collection_backend_(collection_backend),
      ratings_(false),
      plays_(false),
      save_ratings_(false),
      ratings_joined_(false),
      plays_joined_(false),
      loaded_(false),
      processed_(false),
      missing_(0),
      ambiguous_(0) {

  generations_.fill(1);
  written_.fill(0);
  document_generations_.fill(0);

}

void TitleSyncModule::Init(const SyncServices &services) {

  services_ = services;

  Settings s;
  s.beginGroup(ResumeSync::kSettingsGroup);
  ratings_ = s.value(kRatings, false).toBool();
  plays_ = s.value(kPlayCounts, false).toBool();
  save_ratings_ = s.value(kSaveRatings, false).toBool();
  s.endGroup();

  QObject::connect(services_.song_tracker, &SyncSongTracker::ReadingStarted, this, &TitleSyncModule::ReadingStarted);
  QObject::connect(services_.song_tracker, &SyncSongTracker::SongsSeen, this, &TitleSyncModule::SongsSeen);
  QObject::connect(services_.song_tracker, &SyncSongTracker::SongsUpdated, this, &TitleSyncModule::SongsUpdated);
  QObject::connect(services_.song_tracker, &SyncSongTracker::Ready, this, &TitleSyncModule::EnsureProcessed);
  QObject::connect(&*collection_backend_, &CollectionBackend::SongsStatisticsEdited, this, &TitleSyncModule::SongsStatisticsEdited);
  QObject::connect(&*collection_backend_, &CollectionBackend::SongsRatingChanged, this, &TitleSyncModule::SongsRatingChanged);
  QObject::connect(&*collection_backend_, &CollectionBackend::SongsSynced, this, &TitleSyncModule::SongsSynced);

}

void TitleSyncModule::SetOptions(const bool ratings, const bool play_counts, const bool save_ratings) {

  Settings s;
  s.beginGroup(ResumeSync::kSettingsGroup);
  s.setValue(kRatings, ratings);
  s.setValue(kPlayCounts, play_counts);
  s.setValue(kSaveRatings, save_ratings);
  s.endGroup();

  save_ratings_ = save_ratings;
  if (ratings == ratings_ && play_counts == plays_) return;
  ratings_ = ratings;
  plays_ = play_counts;
  preview_ = Preview();
  if (!enabled() || !services_.song_tracker->ready()) {
    // The collection is read again when it's needed.
    processed_ = false;
    local_.clear();
    pending_edits_.clear();
  }
  else if (processed_) {
    // What was changed while it was off.
    {
      SyncState::Transaction transaction(*services_.state);
      const QList<qint64> ids = local_.keys();
      for (const qint64 id : ids) TakeInLocal(id, false);
      transaction.Commit();
    }
    SendUpdates();
  }
  Q_EMIT EnabledChanged();
  Q_EMIT StatusChanged();

}

bool TitleSyncModule::StateOpened(QString *error) {

  if (loaded_) return true;

  if (!services_.state->EnsureSchema(u"titles"_s, {{
        u"CREATE TABLE titles_own (song_id INTEGER PRIMARY KEY, rating_known INTEGER NOT NULL, rating REAL NOT NULL, rating_time TEXT NOT NULL, plays_known INTEGER NOT NULL, epoch TEXT NOT NULL, base INTEGER NOT NULL, count INTEGER NOT NULL, skip_base INTEGER NOT NULL, skip_count INTEGER NOT NULL, last_played INTEGER NOT NULL, seen_collection_id INTEGER NOT NULL, seen_rating REAL NOT NULL, seen_playcount INTEGER NOT NULL, seen_skipcount INTEGER NOT NULL, seen_last_played INTEGER NOT NULL)"_s,
        u"CREATE TABLE titles_remote (device TEXT NOT NULL, uid TEXT NOT NULL, desktop INTEGER NOT NULL, record TEXT NOT NULL, PRIMARY KEY (device, uid)) WITHOUT ROWID"_s,
        // What the collection had before other devices changed something.
        u"CREATE TABLE titles_backup (song_id INTEGER PRIMARY KEY, rating REAL NOT NULL, playcount INTEGER NOT NULL, skipcount INTEGER NOT NULL, last_played INTEGER NOT NULL)"_s
      }}, error)) {
    return false;
  }

  own_.clear();
  remote_.clear();
  QSqlQuery q(services_.state->db());
  q.setForwardOnly(true);
  if (!q.exec(u"SELECT song_id, rating_known, rating, rating_time, plays_known, epoch, base, count, skip_base, skip_count, last_played, seen_collection_id, seen_rating, seen_playcount, seen_skipcount, seen_last_played FROM titles_own"_s)) {
    if (error) *error = q.lastError().text();
    return false;
  }
  while (q.next()) {
    Own own;
    own.rating_known = q.value(1).toBool();
    own.rating.value = q.value(2).toFloat();
    own.rating.time = SyncTimestamp::FromString(q.value(3).toString());
    own.plays_known = q.value(4).toBool();
    own.plays.epoch = SyncTimestamp::FromString(q.value(5).toString());
    own.plays.base = q.value(6).toLongLong();
    own.plays.count = q.value(7).toLongLong();
    own.plays.skip_base = q.value(8).toLongLong();
    own.plays.skip_count = q.value(9).toLongLong();
    own.plays.last_played = q.value(10).toLongLong();
    own.seen_collection_id = q.value(11).toInt();
    own.seen_rating = q.value(12).toFloat();
    own.seen_playcount = q.value(13).toLongLong();
    own.seen_skipcount = q.value(14).toLongLong();
    own.seen_last_played = q.value(15).toLongLong();
    own_.insert(q.value(0).toLongLong(), own);
  }
  if (!q.exec(u"SELECT device, desktop, record FROM titles_remote"_s)) {
    if (error) *error = q.lastError().text();
    return false;
  }
  while (q.next()) {
    Remote remote;
    remote.desktop = q.value(1).toBool();
    remote.record = Record::FromJson(QJsonDocument::fromJson(q.value(2).toString().toUtf8()).object());
    if (remote.record.is_valid()) remote_[q.value(0).toString()].insert(remote.record.uid, remote);
  }

  ratings_joined_ = services_.state->Value(QLatin1String(kStateRatingsJoined)) == "1"_L1;
  plays_joined_ = services_.state->Value(QLatin1String(kStatePlaysJoined)) == "1"_L1;

  const QString device_id = services_.clock->device_id();
  const QString state_device_id = services_.state->Value(QLatin1String(kStateDevice));
  if (state_device_id != device_id) {
    // The device got a new id while this was turned off.
    if (!state_device_id.isEmpty()) {
      MoveOwnToDevice(state_device_id);
      services_.state->ForgetSeqs(u"titles-"_s);
    }
    services_.state->SetValue(QLatin1String(kStateDevice), device_id);
  }

  RestoreClock();
  loaded_ = true;
  return true;

}

void TitleSyncModule::RestoreClock() {

  SyncTimestamp latest;
  const auto check = [this, &latest](const SyncTimestamp &time) {
    if (IsUsable(time) && time > latest) latest = time;
  };
  for (const Own &own : std::as_const(own_)) {
    check(own.rating.time);
    check(own.plays.epoch);
  }
  for (const QHash<QString, Remote> &records : std::as_const(remote_)) {
    for (const Remote &remote : records) {
      check(remote.record.rating.time);
      check(remote.record.plays.epoch);
    }
  }
  if (latest.is_valid()) services_.clock->Restore(SyncTimestamp(latest.ms(), latest.counter(), services_.clock->device_id()));

}

// A device with a wrong clock must not win forever. It counts when its time has come.
bool TitleSyncModule::IsUsable(const SyncTimestamp &time) const {
  return time.is_valid() && time.ms() <= services_.clock->WallMs() + SyncClock::kMaxDriftMs;
}

void TitleSyncModule::DeviceIdChanged(const QString &device_id) {

  if (!loaded_) return;
  const QString old_device_id = services_.state->Value(QLatin1String(kStateDevice));
  if (old_device_id == device_id) return;
  MoveOwnToDevice(old_device_id);
  services_.state->SetValue(QLatin1String(kStateDevice), device_id);
  stamps_.clear();
  MarkAllDirty();
  RebuildMatches();

}

// The files of the old device id stay in the folder, and this device counts on with its new one. Until they are read, what this device knows is used.
void TitleSyncModule::MoveOwnToDevice(const QString &old_device_id) {

  SyncState::Transaction transaction(*services_.state);
  const QList<qint64> ids = own_.keys();
  for (const qint64 id : ids) {
    Own own = own_.value(id);
    const SyncSongs::Entry entry = services_.songs->entry(id);
    if (entry.is_valid() && (own.rating.is_set() || !own.plays.is_empty(old_device_id))) {
      Remote remote;
      remote.desktop = true;
      remote.record.uid = entry.uid;
      remote.record.song = entry.ref;
      remote.record.rating = own.rating;
      remote.record.has_plays = own.plays_known;
      remote.record.plays = own.plays;
      StoreRemote(old_device_id, remote);
    }
    const SyncTimestamp epoch = own.plays.epoch;
    own.rating = Rating();
    own.plays = Plays();
    own.plays.epoch = epoch;
    SaveOwn(id, own);
  }
  transaction.Commit();

}

void TitleSyncModule::StoreRemote(const QString &device_id, const Remote &remote) {

  remote_[device_id].insert(remote.record.uid, remote);
  QSqlQuery &q = services_.state->Prepared(u"INSERT OR REPLACE INTO titles_remote (device, uid, desktop, record) VALUES (?, ?, ?, ?)"_s);
  q.addBindValue(device_id);
  q.addBindValue(remote.record.uid);
  q.addBindValue(remote.desktop ? 1 : 0);
  q.addBindValue(QString::fromUtf8(QJsonDocument(remote.record.ToJson()).toJson(QJsonDocument::Compact)));
  Exec(&q);

}

void TitleSyncModule::SaveOwn(const qint64 id, const Own &own) {

  own_.insert(id, own);
  const auto time_text = [](const SyncTimestamp &time) { return time.is_valid() ? time.ToString() : u""_s; };
  QSqlQuery &q = services_.state->Prepared(u"INSERT OR REPLACE INTO titles_own (song_id, rating_known, rating, rating_time, plays_known, epoch, base, count, skip_base, skip_count, last_played, seen_collection_id, seen_rating, seen_playcount, seen_skipcount, seen_last_played) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"_s);
  q.addBindValue(id);
  q.addBindValue(own.rating_known ? 1 : 0);
  q.addBindValue(own.rating.value);
  q.addBindValue(time_text(own.rating.time));
  q.addBindValue(own.plays_known ? 1 : 0);
  q.addBindValue(time_text(own.plays.epoch));
  q.addBindValue(own.plays.base);
  q.addBindValue(own.plays.count);
  q.addBindValue(own.plays.skip_base);
  q.addBindValue(own.plays.skip_count);
  q.addBindValue(own.plays.last_played);
  q.addBindValue(own.seen_collection_id);
  q.addBindValue(own.seen_rating);
  q.addBindValue(own.seen_playcount);
  q.addBindValue(own.seen_skipcount);
  q.addBindValue(own.seen_last_played);
  Exec(&q);

}

void TitleSyncModule::MarkDirty(const qint64 id) {

  const int index = TitleStats::FileIndex(services_.songs->entry(id).uid);
  if (index != -1) ++generations_[static_cast<size_t>(index)];

}

void TitleSyncModule::MarkAllDirty() {
  for (int &generation : generations_) ++generation;
}

void TitleSyncModule::ScheduleWrite() {

  const qint64 since_last = last_write_.isValid() ? last_write_.elapsed() : kWriteIntervalMsec;
  Q_EMIT Changed(static_cast<int>(std::max(static_cast<qint64>(kWriteDelayMsec), kWriteIntervalMsec - since_last)));

}

TitleSyncModule::Local TitleSyncModule::MakeLocal(const Song &song) {

  Local local;
  local.collection_id = song.id();
  local.url = song.url();
  local.rating = std::max(song.rating(), 0.0F);
  local.playcount = song.playcount();
  local.skipcount = song.skipcount();
  local.last_played = std::max(song.lastplayed(), static_cast<qint64>(0));
  return local;

}

void TitleSyncModule::ReadingStarted() {

  processed_ = false;
  local_.clear();
  pending_edits_.clear();

}

void TitleSyncModule::SongsSeen(const SongList &songs) {

  if (!loaded_ || !enabled()) return;
  QList<qint64> ids;
  for (const Song &song : songs) {
    const qint64 id = services_.songs->IdOf(song);
    if (id == -1) continue;
    local_.insert(id, MakeLocal(song));
    ids << id;
  }
  // The rest is done for all songs together after the collection was read.
  if (!processed_) return;

  {
    SyncState::Transaction transaction(*services_.state);
    for (const qint64 id : std::as_const(ids)) TakeInLocal(id, true);
    transaction.Commit();
  }
  SendUpdates();

}

void TitleSyncModule::SongsUpdated(const QList<qint64> &ids) {

  // A song that got other keys, or that is new, can fit to other records now.
  if (!processed_ || !enabled()) return;
  RebuildMatches();
  for (const qint64 id : ids) MarkDirty(id);
  ProjectAll();
  ScheduleWrite();

}

void TitleSyncModule::EnsureProcessed() {

  if (processed_ || !loaded_ || !enabled() || !services_.song_tracker->ready()) return;
  processed_ = true;
  RebuildMatches();
  {
    SyncState::Transaction transaction(*services_.state);
    const QList<qint64> ids = local_.keys();
    for (const qint64 id : ids) TakeInLocal(id, false);
    transaction.Commit();
  }
  SendUpdates();
  const QList<PendingEdit> edits = std::exchange(pending_edits_, QList<PendingEdit>());
  for (const PendingEdit &edit : edits) ApplyEdit(edit);

}

bool TitleSyncModule::IsListening() const {
  // What happens before the collection is read is found by comparing.
  return loaded_ && enabled() && services_.song_tracker->active() && !services_.song_tracker->reading();
}

void TitleSyncModule::SongsStatisticsEdited(const SongList &songs, const StatisticsChange change) {

  if (!IsListening()) return;
  PendingEdit edit;
  edit.songs = songs;
  edit.change = change;
  ApplyEdit(edit);

}

void TitleSyncModule::SongsRatingChanged(const SongList &songs) {

  if (!IsListening()) return;
  PendingEdit edit;
  edit.songs = songs;
  edit.rating = true;
  ApplyEdit(edit);

}

void TitleSyncModule::ApplyEdit(const PendingEdit &edit) {

  if (!processed_) {
    pending_edits_ << edit;
    return;
  }
  {
    SyncState::Transaction transaction(*services_.state);
    for (const Song &song : edit.songs) {
      if (edit.rating) EditRating(song);
      else EditPlays(song, edit.change);
    }
    transaction.Commit();
  }
  SendUpdates();
  if (ratings_joined_ || plays_joined_) ScheduleWrite();

}

void TitleSyncModule::EditPlays(const Song &song, const StatisticsChange change) {

  const qint64 id = services_.song_tracker->IdFor(song);
  if (id == -1) return;
  local_.insert(id, MakeLocal(song));
  if (!plays_active()) return;

  const Local local = local_.value(id);
  Own own = own_.value(id);
  const bool adopted = AdoptEpoch(id, &own);
  if (adopted || !own.plays_known) {
    own.plays_known = true;
    own_.insert(id, own);
  }
  const Totals totals = MergedPlays(id);
  switch (change) {
    case StatisticsChange::Played:
      ++own.plays.count;
      own.plays.last_played = std::max(own.plays.last_played, local.last_played);
      break;
    case StatisticsChange::Skipped:
      ++own.plays.skip_count;
      break;
    case StatisticsChange::Reset:
      own.plays = Plays();
      own.plays.epoch = services_.clock->Now();
      break;
    case StatisticsChange::PlayCountSet:
      own.plays = Plays();
      own.plays.epoch = services_.clock->Now();
      own.plays.base = local.playcount;
      own.plays.skip_base = totals.skips;
      own.plays.last_played = totals.last_played;
      break;
    case StatisticsChange::LastPlayedSet:
      own.plays.last_played = std::max(own.plays.last_played, local.last_played);
      break;
  }
  own.seen_collection_id = local.collection_id;
  SaveOwn(id, own);
  MarkDirty(id);
  Project(id);

}

void TitleSyncModule::EditRating(const Song &song) {

  const qint64 id = services_.song_tracker->IdFor(song);
  if (id == -1) return;
  local_.insert(id, MakeLocal(song));
  if (!ratings_active()) return;

  Own own = own_.value(id);
  own.rating_known = true;
  own.rating.value = local_.value(id).rating;
  own.rating.time = services_.clock->Now();
  own.seen_collection_id = song.id();
  SaveOwn(id, own);
  MarkDirty(id);
  Project(id);

}

void TitleSyncModule::SongsSynced(const SongList &songs) {

  if (!processed_ || !enabled() || !services_.song_tracker->ready()) return;
  for (const Song &song : songs) {
    const qint64 id = services_.songs->IdOf(song);
    if (id == -1) continue;
    local_.insert(id, MakeLocal(song));
    // When the song was played just before the update, the update has overwritten it in the collection.
    Project(id);
  }
  SendUpdates();

}

Rating TitleSyncModule::MergedRating(const qint64 id) const {

  QList<Rating> ratings = matched_.value(id).ratings;
  ratings << own_.value(id).rating;
  return TitleStats::MergeRatings(ratings);

}

Totals TitleSyncModule::MergedPlays(const qint64 id) const {

  QList<Plays> plays = matched_.value(id).plays;
  plays << own_.value(id).plays;
  return TitleStats::MergePlays(plays);

}

bool TitleSyncModule::AdoptEpoch(const qint64 id, Own *own) const {

  const SyncTimestamp epoch = TitleStats::MergePlays(matched_.value(id).plays).epoch;
  if (!(epoch > own->plays.epoch)) return false;
  own->plays = Plays();
  own->plays.epoch = epoch;
  return true;

}

qint64 TitleSyncModule::KnownCounts(const QList<Plays> &plays, const SyncTimestamp &epoch, const bool skips) {

  qint64 sum = 0;
  for (const Plays &device : plays) {
    if (device.epoch == epoch) sum += skips ? device.skip_count : device.count;
  }
  return sum;

}

// Compares the collection with what it had last. from_file is for a song that was read from its file: its numbers can be the totals that
// another computer has saved there, so they only fill empty ones.
void TitleSyncModule::TakeInLocal(const qint64 id, const bool from_file) {

  if (!local_.contains(id) || (!ratings_active() && !plays_active())) return;
  const Local local = local_.value(id);
  Own own = own_.value(id);
  const bool file = from_file || (own.seen_collection_id != -1 && own.seen_collection_id != local.collection_id);
  bool dirty = false;
  bool save = own.seen_collection_id != local.collection_id;
  own.seen_collection_id = local.collection_id;

  if (ratings_active()) {
    if (!own.rating_known || file) {
      if (local.rating > 0.0F && !MergedRating(id).is_set()) {
        own.rating.value = local.rating;
        own.rating.time = Rating::OldTime(services_.clock->device_id());
        dirty = true;
      }
    }
    else if (local.rating > 0.0F && !TitleStats::SameRating(local.rating, own.seen_rating)) {
      own.rating.value = local.rating;
      own.rating.time = services_.clock->Now();
      dirty = true;
    }
    if (!own.rating_known) {
      own.rating_known = true;
      save = true;
    }
  }

  if (plays_active()) {
    if (AdoptEpoch(id, &own)) dirty = true;
    const Totals totals = MergedPlays(id);
    if (!own.plays_known || (file && !totals.epoch.is_valid() && totals.plays == 0)) {
      if (!own.plays.epoch.is_valid() && (local.playcount > 0 || local.skipcount > 0 || local.last_played > 0)) {
        const QList<Plays> others = matched_.value(id).plays;
        own.plays.base = std::max(static_cast<qint64>(0), local.playcount - KnownCounts(others, own.plays.epoch, false));
        own.plays.skip_base = std::max(static_cast<qint64>(0), local.skipcount - KnownCounts(others, own.plays.epoch, true));
        own.plays.last_played = std::max(own.plays.last_played, local.last_played);
        dirty = true;
      }
    }
    else if (!file) {
      if (local.playcount > own.seen_playcount) {
        own.plays.count += local.playcount - own.seen_playcount;
        dirty = true;
      }
      if (local.skipcount > own.seen_skipcount) {
        own.plays.skip_count += local.skipcount - own.seen_skipcount;
        dirty = true;
      }
      if (local.last_played > own.seen_last_played) {
        own.plays.last_played = std::max(own.plays.last_played, local.last_played);
        dirty = true;
      }
    }
    if (!own.plays_known) {
      own.plays_known = true;
      save = true;
    }
  }

  if (save || dirty) SaveOwn(id, own);
  if (dirty) MarkDirty(id);
  Project(id);

}

// Brings the collection to what all devices together have.
void TitleSyncModule::Project(const qint64 id) {

  if (!local_.contains(id) || !services_.songs->entry(id).is_present()) return;
  const Local local = local_.value(id);
  Own own = own_.value(id);
  CollectionBackend::SyncedStatistics update;
  update.id = local.collection_id;
  update.url = local.url;
  bool save = false;

  if (ratings_active() && own.rating_known) {
    const Rating rating = MergedRating(id);
    if (!TitleStats::SameRating(local.rating, rating.value)) {
      update.set_rating = true;
      update.save_rating = save_ratings_;
      update.rating = rating.value > 0.0F ? rating.value : -1.0F;
    }
    if (!TitleStats::SameRating(own.seen_rating, rating.value)) {
      own.seen_rating = rating.value;
      save = true;
    }
  }
  if (plays_active() && own.plays_known) {
    if (AdoptEpoch(id, &own)) {
      own_.insert(id, own);
      MarkDirty(id);
      save = true;
    }
    const Totals totals = MergedPlays(id);
    if (local.playcount != totals.plays || local.skipcount != totals.skips || local.last_played != totals.last_played) {
      update.set_plays = true;
      update.playcount = static_cast<uint>(totals.plays);
      update.skipcount = static_cast<uint>(totals.skips);
      update.lastplayed = totals.last_played > 0 ? totals.last_played : -1;
    }
    if (own.seen_playcount != totals.plays || own.seen_skipcount != totals.skips || own.seen_last_played != totals.last_played) {
      own.seen_playcount = totals.plays;
      own.seen_skipcount = totals.skips;
      own.seen_last_played = totals.last_played;
      save = true;
    }
  }

  // Saved before the collection is updated: after a crash in between, the collection is behind and is updated at the next start. The other
  // way round its higher count would be taken for new plays.
  if (save) SaveOwn(id, own);
  if (update.set_rating || update.set_plays) updates_ << update;

}

void TitleSyncModule::ProjectAll() {

  {
    SyncState::Transaction transaction(*services_.state);
    const QList<qint64> ids = local_.keys();
    for (const qint64 id : ids) Project(id);
    transaction.Commit();
  }
  SendUpdates();

}

// After the transaction is committed.
void TitleSyncModule::SendUpdates() {

  if (updates_.isEmpty()) return;
  collection_backend_->UpdateSyncedStatisticsAsync(std::exchange(updates_, QList<CollectionBackend::SyncedStatistics>()));

}

void TitleSyncModule::RebuildMatches() {

  matched_.clear();
  missing_ = 0;
  ambiguous_ = 0;
  for (const QHash<QString, Remote> &records : std::as_const(remote_)) {
    for (const Remote &remote : records) {
      const SongRefIndex::Match match = services_.songs->Find(remote.record.song);
      if (match.result == SongRefIndex::Result::Missing) {
        ++missing_;
        continue;
      }
      if (match.result == SongRefIndex::Result::Ambiguous) {
        ++ambiguous_;
        continue;
      }
      Matched &matched = matched_[match.id];
      if (IsUsable(remote.record.rating.time)) matched.ratings << remote.record.rating;
      if (remote.record.has_plays && (!remote.record.plays.epoch.is_valid() || IsUsable(remote.record.plays.epoch))) {
        matched.plays << remote.record.plays;
        if (remote.desktop) matched.desktop_plays << remote.record.plays;
      }
    }
  }

}

SharedPtr<SyncJob> TitleSyncModule::CreateJob() {

  EnsureProcessed();

  QList<TitleSyncJob::File> files;
  if (processed_ && (ratings_joined_ || plays_joined_)) {
    std::array<QJsonArray, kFileCount> records;
    std::array<bool, kFileCount> build;
    for (size_t i = 0; i < kFileCount; ++i) build[i] = document_generations_[i] != generations_[i];
    if (std::any_of(build.begin(), build.end(), [](const bool b) { return b; })) {
      QList<qint64> ids = own_.keys();
      std::sort(ids.begin(), ids.end());
      const QString device_id = services_.clock->device_id();
      for (const qint64 id : std::as_const(ids)) {
        const SyncSongs::Entry entry = services_.songs->entry(id);
        const int index = TitleStats::FileIndex(entry.uid);
        if (index == -1 || !build[static_cast<size_t>(index)]) continue;
        const Own &own = *own_.constFind(id);
        Record record;
        record.uid = entry.uid;
        record.song = entry.ref;
        if (ratings_joined_) record.rating = own.rating;
        record.has_plays = plays_joined_ && !own.plays.is_empty(device_id);
        record.plays = own.plays;
        if (record.rating.is_set() || record.has_plays) records[static_cast<size_t>(index)] << record.ToJson();
      }
    }
    SyncState::Transaction transaction(*services_.state);
    for (size_t i = 0; i < kFileCount; ++i) {
      if (build[i]) {
        SyncDocument &document = documents_[i];
        document.name = TitleStats::FileName(static_cast<int>(i));
        document.format = QLatin1String(TitleStats::kFormat);
        document.content = QJsonObject();
        document.content["kind"_L1] = u"desktop"_s;
        document.content["records"_L1] = records[i];
        document.seq = services_.state->ReserveSeq(document.name, SyncDocument::ContentHash(document.content));
        if (document.seq == -1) continue;
        document_generations_[i] = generations_[i];
      }
      TitleSyncJob::File file;
      file.index = static_cast<int>(i);
      file.generation = document_generations_[i];
      file.changed = written_[i] != file.generation;
      file.document = documents_[i];
      files << file;
    }
    // Without the seq the files would look like those of a copied profile next time.
    if (!transaction.Commit()) {
      files.clear();
      document_generations_.fill(0);
    }
  }
  return std::make_shared<TitleSyncJob>(files, stamps_);

}

void TitleSyncModule::Finish(SharedPtr<SyncJob> job, int *other_devices, QStringList *errors) {

  const TitleSyncJob &title_job = static_cast<const TitleSyncJob&>(*job);
  *other_devices = std::max(*other_devices, title_job.device_count);
  if (!loaded_ || !enabled()) return;

  for (auto it = title_job.written.constBegin(); it != title_job.written.constEnd(); ++it) written_[static_cast<size_t>(it.key())] = it.value();
  if (title_job.wrote) last_write_.start();
  stamps_ = title_job.stamps;

  bool changed = false;
  QStringList file_errors;
  {
    SyncState::Transaction transaction(*services_.state);
    for (const SyncDocument::RemoteFile &file : title_job.others) {
      if (!file.error.isEmpty()) {
        file_errors << file.error;
        continue;
      }
      const int index = file.document.name.right(1).toInt(nullptr, 16);
      changed = true;
      // Records that are not in the file anymore are kept, missing never means deleted.
      const bool desktop = file.document.content["kind"_L1].toString() == "desktop"_L1;
      const QJsonArray array = file.document.content["records"_L1].toArray();
      for (const QJsonValue &value : array) {
        Remote remote;
        remote.desktop = desktop;
        remote.record = Record::FromJson(value.toObject());
        if (!remote.record.is_valid() || TitleStats::FileIndex(remote.record.uid) != index) continue;
        services_.clock->Observe(remote.record.rating.time);
        services_.clock->Observe(remote.record.plays.epoch);
        StoreRemote(file.device_id, remote);
      }
    }
    transaction.Commit();
  }
  if (!file_errors.isEmpty()) {
    *errors << QCoreApplication::translate("ResumeSync", "Could not read the ratings and play counts of other devices: %1").arg(file_errors.first());
  }

  if (processed_) {
    if (changed) {
      RebuildMatches();
      ProjectAll();
    }
    UpdatePreview();
  }
  Q_EMIT StatusChanged();

}

void TitleSyncModule::UpdatePreview() {

  preview_ = Preview();
  preview_.ratings = ratings_ && !ratings_joined_;
  preview_.plays = plays_ && !plays_joined_;
  if (!preview_.is_valid()) return;

  for (auto it = local_.constBegin(); it != local_.constEnd(); ++it) {
    const Local &local = it.value();
    const Matched matched = matched_.value(it.key());
    if (preview_.ratings) {
      QList<Rating> ratings = matched.ratings;
      if (local.rating > 0.0F) {
        ++preview_.ratings_out;
        Rating own;
        own.value = local.rating;
        own.time = Rating::OldTime(services_.clock->device_id());
        ratings << own;
      }
      if (!TitleStats::SameRating(TitleStats::MergeRatings(ratings).value, local.rating)) ++preview_.ratings_in;
    }
    if (preview_.plays) {
      if (local.playcount > 0) ++preview_.plays_out;
      QList<Plays> plays = matched.plays;
      Plays own;
      own.base = std::max(static_cast<qint64>(0), local.playcount - KnownCounts(matched.desktop_plays, SyncTimestamp(), false));
      plays << own;
      if (TitleStats::MergePlays(plays).plays != local.playcount) ++preview_.plays_in;
    }
  }

}

void TitleSyncModule::Confirm() {

  if (!processed_ || !preview_.is_valid()) return;
  const bool join_ratings = preview_.ratings && ratings_;
  const bool join_plays = preview_.plays && plays_;
  preview_ = Preview();
  {
    SyncState::Transaction transaction(*services_.state);
    for (auto it = local_.constBegin(); it != local_.constEnd(); ++it) {
      const qint64 id = it.key();
      const Local &local = it.value();
      QSqlQuery q(services_.state->db());
      q.prepare(u"INSERT OR IGNORE INTO titles_backup (song_id, rating, playcount, skipcount, last_played) VALUES (?, ?, ?, ?, ?)"_s);
      q.addBindValue(id);
      q.addBindValue(local.rating);
      q.addBindValue(local.playcount);
      q.addBindValue(local.skipcount);
      q.addBindValue(local.last_played);
      Exec(&q);

      Own own = own_.value(id);
      own.seen_collection_id = local.collection_id;
      if (join_ratings) {
        own.rating_known = true;
        own.seen_rating = local.rating;
        if (local.rating > 0.0F) {
          own.rating.value = local.rating;
          own.rating.time = Rating::OldTime(services_.clock->device_id());
        }
      }
      if (join_plays) {
        own.plays_known = true;
        own.seen_playcount = local.playcount;
        own.seen_skipcount = local.skipcount;
        own.seen_last_played = local.last_played;
        // What other desktops have counted can be in the numbers here already, collections are often copies. What a phone has counted can't.
        const QList<Plays> desktops = matched_.value(id).desktop_plays;
        own.plays.base = std::max(static_cast<qint64>(0), local.playcount - KnownCounts(desktops, SyncTimestamp(), false));
        own.plays.skip_base = std::max(static_cast<qint64>(0), local.skipcount - KnownCounts(desktops, SyncTimestamp(), true));
        own.plays.last_played = local.last_played;
      }
      SaveOwn(id, own);
    }
    if (join_ratings) {
      services_.state->SetValue(QLatin1String(kStateRatingsJoined), u"1"_s);
      ratings_joined_ = true;
    }
    if (join_plays) {
      services_.state->SetValue(QLatin1String(kStatePlaysJoined), u"1"_s);
      plays_joined_ = true;
    }
    transaction.Commit();
  }
  MarkAllDirty();
  ProjectAll();
  Q_EMIT StatusChanged();
  Q_EMIT Changed(0);

}
