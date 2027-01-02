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

#include <QTimer>

#include "collection/collectionbackend.h"
#include "syncsongtracker.h"

namespace {

// Request ID for CollectionBackend::GetAllSongsAsync(), other users of the signal ignore it.
constexpr int kRequestId = 0x53594e43;
// A scan reports a moved file as deleted and added, in any order. Both are processed together, the deleted ones first.
constexpr int kProcessDelayMsec = 5000;
// So the user interface doesn't stop while a large collection is read.
constexpr qsizetype kSongsAtOnce = 500;

}  // namespace

SyncSongTracker::SyncSongTracker(SyncSongs *songs, SyncState *state, const SharedPtr<CollectionBackend> collection_backend, QObject *parent)
    : QObject(parent),
      songs_(songs),
      state_(state),
      collection_backend_(collection_backend),
      timer_(new QTimer(this)),
      process_delay_msec_(kProcessDelayMsec),
      active_(false),
      ready_(false),
      reading_(false),
      scan_pos_(0) {

  timer_->setSingleShot(true);
  QObject::connect(timer_, &QTimer::timeout, this, &SyncSongTracker::Process);

}

void SyncSongTracker::Start() {

  if (active_) return;
  active_ = true;
  QObject::connect(&*collection_backend_, &CollectionBackend::GotSongs, this, &SyncSongTracker::GotSongs);
  QObject::connect(&*collection_backend_, &CollectionBackend::SongsAdded, this, &SyncSongTracker::SongsChanged);
  QObject::connect(&*collection_backend_, &CollectionBackend::SongsChanged, this, &SyncSongTracker::SongsChanged);
  QObject::connect(&*collection_backend_, &CollectionBackend::SongsDeleted, this, &SyncSongTracker::SongsDeleted);
  QObject::connect(&*collection_backend_, &CollectionBackend::DatabaseReset, this, &SyncSongTracker::ReadCollection);
  ReadCollection();

}

void SyncSongTracker::Stop() {

  if (!active_) return;
  active_ = false;
  ready_ = false;
  reading_ = false;
  QObject::disconnect(&*collection_backend_, nullptr, this, nullptr);
  timer_->stop();
  scan_.clear();
  scan_pos_ = 0;
  changed_.clear();
  deleted_.clear();

}

void SyncSongTracker::ReadCollection() {

  ready_ = false;
  reading_ = true;
  scan_.clear();
  scan_pos_ = 0;
  // The collection is read after these changes.
  changed_.clear();
  deleted_.clear();
  Q_EMIT ReadingStarted();
  collection_backend_->GetAllSongsAsync(kRequestId);

}

void SyncSongTracker::GotSongs(const SongList &songs, const int id) {

  if (id != kRequestId || !reading_) return;
  reading_ = false;
  scan_.clear();
  for (const Song &song : songs) {
    if (!song.unavailable()) scan_ << song;
  }
  scan_pos_ = 0;
  {
    SyncState::Transaction transaction(*state_);
    songs_->RemoveAllExcept(scan_);
    transaction.Commit();
  }
  timer_->start(0);

}

void SyncSongTracker::SongsChanged(const SongList &songs) {

  for (const Song &song : songs) {
    if (song.unavailable()) {
      changed_.remove(song.id());
      deleted_.insert(song.id(), song);
    }
    else {
      // Changed twice, for example new tags and then a new file name: the state in between connects the two.
      if (ready_ && changed_.contains(song.id()) && songs_->HasCollectionId(song.id())) songs_->Observe(changed_.value(song.id()), nullptr, !deleted_.contains(song.id()));
      // A song that was deleted before is still removed first, the id can be used for another one now.
      changed_.insert(song.id(), song);
    }
  }
  // While the collection is being processed, the timer runs anyway.
  if (ready_) timer_->start(process_delay_msec_);

}

void SyncSongTracker::SongsDeleted(const SongList &songs) {

  for (const Song &song : songs) {
    changed_.remove(song.id());
    deleted_.insert(song.id(), song);
  }
  if (ready_) timer_->start(process_delay_msec_);

}

void SyncSongTracker::Process() {

  if (!active_ || reading_) return;

  QList<qint64> updated;
  SongList seen;
  {
    SyncState::Transaction transaction(*state_);
    if (scan_pos_ < scan_.count()) {
      const qsizetype end = std::min(scan_.count(), scan_pos_ + kSongsAtOnce);
      for (; scan_pos_ < end; ++scan_pos_) {
        bool changed = false;
        const qint64 id = songs_->Observe(scan_[scan_pos_], &changed);
        seen << scan_[scan_pos_];
        if (changed) updated << id;
      }
    }
    else {
      for (const Song &song : std::as_const(deleted_)) songs_->Remove(song);
      deleted_.clear();
      for (const Song &song : std::as_const(changed_)) {
        const bool was_missing = songs_->IdOf(song) == -1;
        bool changed = false;
        const qint64 id = songs_->Observe(song, &changed, true);
        seen << song;
        if (id != -1 && (changed || was_missing)) updated << id;
      }
      changed_.clear();
    }
    transaction.Commit();
  }

  const bool scan_finished = !ready_ && scan_pos_ >= scan_.count();
  if (scan_finished) {
    ready_ = true;
    scan_.clear();
    scan_pos_ = 0;
  }
  if (!updated.isEmpty()) Q_EMIT SongsUpdated(updated);
  if (!seen.isEmpty()) Q_EMIT SongsSeen(seen);
  if (scan_finished) Q_EMIT Ready();
  // The rest of the collection, or what changed while it was processed.
  if (!ready_) timer_->start(0);
  else if ((!changed_.isEmpty() || !deleted_.isEmpty()) && !timer_->isActive()) timer_->start(process_delay_msec_);

}

qint64 SyncSongTracker::IdFor(const Song &song) {

  if (!active_ || song.source() != Song::Source::Collection || song.id() == -1) return -1;
  const qint64 id = songs_->IdOf(song);
  return id != -1 ? id : songs_->Observe(song);

}
