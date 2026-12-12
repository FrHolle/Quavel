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

#include <algorithm>

#include <QByteArray>
#include <QDateTime>
#include <QRandomGenerator>
#include <QString>

#include "synchlc.h"

using namespace Qt::Literals::StringLiterals;

SyncTimestamp SyncTimestamp::FromString(const QString &text) {

  // "<ms>-<counter>-<device>", the device ID contains no '-'.
  const qsizetype first = text.indexOf(u'-');
  const qsizetype second = first < 0 ? -1 : text.indexOf(u'-', first + 1);
  if (first <= 0 || second <= first + 1 || second == text.length() - 1) return SyncTimestamp();
  if (text.indexOf(u'-', second + 1) >= 0) return SyncTimestamp();

  bool ok_ms = false;
  bool ok_counter = false;
  const qint64 ms = text.left(first).toLongLong(&ok_ms);
  const QString counter_text = text.mid(first + 1, second - first - 1);
  const int counter = counter_text.toInt(&ok_counter);
  const QString device = text.mid(second + 1);
  if (!ok_ms || !ok_counter || counter_text.length() < 4 || counter_text.length() > 9 || !SyncClock::IsValidDeviceId(device)) return SyncTimestamp();

  SyncTimestamp timestamp(ms, counter, device);
  return timestamp.is_valid() ? timestamp : SyncTimestamp();

}

QString SyncTimestamp::ToString() const {

  if (!is_valid()) return QString();
  return QStringLiteral("%1-%2-%3").arg(ms_, 13, 10, QChar(u'0')).arg(counter_, 4, 10, QChar(u'0')).arg(device_);

}

int SyncTimestamp::Compare(const SyncTimestamp &a, const SyncTimestamp &b) {

  const bool a_valid = a.is_valid();
  const bool b_valid = b.is_valid();
  if (!a_valid || !b_valid) return a_valid == b_valid ? 0 : (a_valid ? 1 : -1);
  if (a.ms_ != b.ms_) return a.ms_ < b.ms_ ? -1 : 1;
  if (a.counter_ != b.counter_) return a.counter_ < b.counter_ ? -1 : 1;
  const int device = a.device_.compare(b.device_);
  return device < 0 ? -1 : (device > 0 ? 1 : 0);

}

SyncClock::SyncClock(const QString &device_id, WallClock wall_clock)
    : device_id_(device_id),
      wall_clock_(std::move(wall_clock)),
      last_ms_(0),
      last_counter_(0) {}

qint64 SyncClock::WallMs() const {
  return wall_clock_ ? wall_clock_() : QDateTime::currentMSecsSinceEpoch();
}

SyncTimestamp SyncClock::Now() {

  const qint64 wall = WallMs();
  if (wall > last_ms_) {
    last_ms_ = wall;
    last_counter_ = 0;
  }
  else {
    ++last_counter_;
  }
  return SyncTimestamp(last_ms_, last_counter_, device_id_);

}

bool SyncClock::Observe(const SyncTimestamp &timestamp) {

  if (!timestamp.is_valid()) return false;
  if (timestamp.ms() > WallMs() + kMaxDriftMs) return false;

  if (timestamp.ms() > last_ms_) {
    last_ms_ = timestamp.ms();
    last_counter_ = timestamp.counter();
  }
  else if (timestamp.ms() == last_ms_) {
    last_counter_ = std::max(last_counter_, timestamp.counter());
  }
  return true;

}

void SyncClock::Restore(const SyncTimestamp &last) {

  if (!last.is_valid()) return;
  if (SyncTimestamp::Compare(last, Last()) > 0) {
    last_ms_ = last.ms();
    last_counter_ = last.counter();
  }

}

QString SyncClock::NewDeviceId() {

  QByteArray bytes(16, '\0');
  QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(bytes.data()), 4);
  return QString::fromLatin1(bytes.toHex());

}

bool SyncClock::IsValidDeviceId(const QString &device_id) {

  if (device_id.length() != 32) return false;
  return std::all_of(device_id.cbegin(), device_id.cend(), [](const QChar c) { return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f'); });

}
