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

#ifndef TITLESTATS_H
#define TITLESTATS_H

#include <QtGlobal>
#include <QJsonObject>
#include <QList>
#include <QString>

#include "songref.h"
#include "synchlc.h"

// Ratings and play counts in the sync folder (docs/sync-format-v1.md, "Ratings and play counts"): what one device says about a song, and the
// rules for what follows from all devices together. Both apps have to come to the same results.
namespace TitleStats {

constexpr char kFormat[] = "strawberrytag-sync-titles";
constexpr int kVersion = 1;
constexpr qint64 kMaxCount = 1000000000;
constexpr int kFileCount = 16;

// "titles-0" to "titles-f".
QString FileName(const int index);
// By the first hex digit of the uid, -1 when it's damaged.
int FileIndex(const QString &uid);

// The newest one of all devices wins.
struct Rating {
  Rating() : value(0.0F) {}
  bool is_set() const { return time.is_valid(); }
  // A rating from before the sync was turned on, nobody knows when it was made. Every other one wins against it.
  bool is_old() const { return time.ms() == kOldMs; }
  static constexpr qint64 kOldMs = 1;
  static SyncTimestamp OldTime(const QString &device_id) { return SyncTimestamp(kOldMs, 0, device_id); }

  float value;  // 0 is not rated. With a time it was removed on purpose.
  SyncTimestamp time;
};

// What one device has counted. Only the devices with the newest epoch count, a reset starts a new one.
struct Plays {
  Plays() : base(0), count(0), skip_base(0), skip_count(0), last_played(0) {}
  // Whether there is something in it that other devices need, for the device that wrote it.
  bool is_empty(const QString &device_id) const;

  SyncTimestamp epoch;  // Invalid for the first one.
  qint64 base;          // From before the sync was turned on. The highest one of all devices counts.
  qint64 count;         // Since then, only goes up. Those of all devices are added.
  qint64 skip_base;
  qint64 skip_count;
  qint64 last_played;   // In seconds, 0 for never.
};

struct Record {
  Record() : has_plays(false) {}
  bool is_valid() const { return FileIndex(uid) != -1 && song.is_valid(); }
  QJsonObject ToJson() const;
  // Invalid when it's damaged. A damaged rating or play count is left out.
  static Record FromJson(const QJsonObject &object);

  QString uid;
  SongRef song;
  Rating rating;
  bool has_plays;
  Plays plays;
};

struct Totals {
  Totals() : plays(0), skips(0), last_played(0) {}
  SyncTimestamp epoch;
  qint64 plays;
  qint64 skips;
  qint64 last_played;
};

bool SameRating(const float a, const float b);
Rating MergeRatings(const QList<Rating> &ratings);
Totals MergePlays(const QList<Plays> &plays);

}  // namespace TitleStats

#endif  // TITLESTATS_H
