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

#ifndef SYNCHLC_H
#define SYNCHLC_H

#include <functional>

#include <QtGlobal>
#include <QString>

// A hybrid logical clock timestamp of the sync format (docs/sync-format-v1.md): physical milliseconds since the epoch, a logical counter
// and the device ID as tie breaker. Written as "<ms, 13 digits>-<counter, at least 4 digits>-<device>", the same format as ResumeStore's local clock.
// Timestamps are compared field by field, not as strings.
class SyncTimestamp {
 public:
  SyncTimestamp() : ms_(0), counter_(0) {}
  SyncTimestamp(const qint64 ms, const int counter, const QString &device) : ms_(ms), counter_(counter), device_(device) {}

  static SyncTimestamp FromString(const QString &text);
  QString ToString() const;

  bool is_valid() const { return ms_ > 0 && counter_ >= 0 && counter_ <= kMaxCounter && !device_.isEmpty(); }
  qint64 ms() const { return ms_; }
  int counter() const { return counter_; }
  const QString &device() const { return device_; }

  // -1, 0 or 1. An invalid timestamp is older than every valid one.
  static int Compare(const SyncTimestamp &a, const SyncTimestamp &b);
  bool operator<(const SyncTimestamp &other) const { return Compare(*this, other) < 0; }
  bool operator>(const SyncTimestamp &other) const { return Compare(*this, other) > 0; }
  bool operator==(const SyncTimestamp &other) const { return Compare(*this, other) == 0; }
  bool operator!=(const SyncTimestamp &other) const { return Compare(*this, other) != 0; }

  static constexpr int kMaxCounter = 999999999;

 private:
  qint64 ms_;
  int counter_;
  QString device_;
};

// The clock of one device. Now() returns strictly increasing timestamps, Observe() moves the clock past a timestamp read from another device.
// A timestamp more than kMaxDriftMs ahead of the wall clock is not taken over, so one device with a wrong clock can't move all others into
// the future and keep winning every conflict there.
class SyncClock {
 public:
  using WallClock = std::function<qint64()>;

  explicit SyncClock(const QString &device_id, WallClock wall_clock = WallClock());

  const QString &device_id() const { return device_id_; }

  SyncTimestamp Now();
  // Returns false when timestamp is too far ahead of the wall clock and was not taken over.
  bool Observe(const SyncTimestamp &timestamp);
  // The latest timestamp issued or observed.
  SyncTimestamp Last() const { return SyncTimestamp(last_ms_, last_counter_, device_id_); }
  void Restore(const SyncTimestamp &last);

  qint64 WallMs() const;

  static constexpr qint64 kMaxDriftMs = 24LL * 60 * 60 * 1000;

  // A new random device ID: 128 bits as 32 lowercase hex digits.
  static QString NewDeviceId();
  static bool IsValidDeviceId(const QString &device_id);

 private:
  QString device_id_;
  WallClock wall_clock_;
  qint64 last_ms_;
  int last_counter_;
};

#endif  // SYNCHLC_H
