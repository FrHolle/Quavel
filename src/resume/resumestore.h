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

#ifndef RESUMESTORE_H
#define RESUMESTORE_H

#include <functional>

#include <QObject>
#include <QMap>
#include <QList>
#include <QString>

#include "resumerecord.h"

class QTimer;

// Keeps the resume positions of spoken word works in a small JSON file of its own, not in the collection database, which an installed Strawberrytag shares with Strawberry.
// Also the interface for the sync: Records(), ApplyRemote(), SetClock() and RecordCommitted().
class ResumeStore : public QObject {
  Q_OBJECT

 public:
  // An empty filename uses hoerpositionen.json in the application data directory.
  explicit ResumeStore(const QString &filename = QString(), QObject *parent = nullptr);
  ~ResumeStore() override;

  static constexpr int kMaxOpenRecords = 500;
  static constexpr int kGraceDays = 30;

  QString filename() const { return filename_; }

  void Load();
  // Writes pending changes to the file now.
  void Flush();

  // All records, also the hidden ones that are kept for last writer wins.
  QList<ResumeRecord> Records() const { return records_.values(); }
  // Records in progress that aren't expired, newest first, for the "continue listening" list.
  QList<ResumeRecord> Visible() const;
  // The record of the work, or an invalid record if there's none.
  ResumeRecord Get(const QString &work) const { return records_.value(work); }

  // The newest record of the work, also when another device stored it with the other key, or an invalid record if there's none.
  ResumeRecord Find(const QString &work, const QString &work_alt) const;

  // Stores a local change with a new clock value.
  // commit is true for the moments worth syncing (pause, stop, leaving the work), false for the regular saves while playing.
  ResumeRecord SetLocal(ResumeRecord record, const bool commit);
  // Applies a record from another device, last writer wins, returns true if it was taken.
  // A record too far ahead of the clock is not taken, and replaced when it's already stored.
  bool ApplyRemote(const ResumeRecord &record);

  // Clock for new local records, the sync replaces the local clock with its hybrid logical clock.
  void SetClock(const std::function<QString()> &clock) { clock_ = clock; }
  // Device id of the local clock: 32 random hex digits, made once, kept on the device and never synced.
  void SetDeviceId(const QString &device_id) { device_id_ = device_id; }
  QString device_id() const { return device_id_; }
  static QString NewDeviceId();
  // Clock used for "now" when expiring, replaceable for tests.
  void SetNow(const std::function<qint64()> &now) { now_ = now; }

  // The position before a jump inside a work or starting over, to go back to it, kept on the device and never synced.
  void SetPrevious(const ResumeRecord &record);
  ResumeRecord Previous(const QString &work) const { return previous_.value(work); }

  // Drops records past their expiry plus the grace period, and the oldest unpinned records over kMaxOpenRecords.
  void Prune();

 Q_SIGNALS:
  void RecordCommitted(const ResumeRecord &record);
  void Changed();

 private:
  QString LocalClock();
  // Whether the clock of record is more than SyncClock::kMaxDriftMs ahead of now.
  bool IsClockAhead(const ResumeRecord &record) const;
  void ScheduleSave(const bool soon);

 private:
  QString filename_;
  QString device_id_;
  QMap<QString, ResumeRecord> records_;
  QMap<QString, ResumeRecord> previous_;
  std::function<QString()> clock_;
  std::function<qint64()> now_;
  qint64 last_clock_ms_;
  int clock_counter_;
  bool dirty_;
  QTimer *save_timer_;
};

#endif  // RESUMESTORE_H
