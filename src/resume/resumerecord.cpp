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

#include "resumerecord.h"

#include <algorithm>
#include <cmath>

#include <QStringList>

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr qint64 kMsecPerDay = 24LL * 60 * 60 * 1000;

struct ClockParts {
  qint64 ms = 0;
  qint64 counter = 0;
  QString device;
};

ClockParts ParseClock(const QString &t) {

  ClockParts parts;
  const QStringList fields = t.split(u'-');
  if (fields.count() < 3) return parts;
  bool ok = false;
  parts.ms = fields[0].toLongLong(&ok);
  if (!ok) parts.ms = 0;
  parts.counter = fields[1].toLongLong(&ok);
  if (!ok) parts.counter = 0;
  parts.device = fields.mid(2).join(u'-');
  return parts;

}

}  // namespace

QJsonObject ResumeRecord::ToJson() const {

  QJsonObject json = extra;
  json["work"_L1] = work;
  json["kind"_L1] = kind;
  json["track"_L1] = track;
  json["pos_ms"_L1] = pos_ms;
  json["track_dur_ms"_L1] = track_dur_ms;
  json["speed"_L1] = speed;
  json["state"_L1] = state;
  json["pinned"_L1] = pinned;
  json["t"_L1] = t;
  return json;

}

double ResumeRecord::SafeSpeed(const double speed) {

  // Like on Android, where the player throws on 0, negative values and NaN.
  if (!std::isfinite(speed)) return 1.0;
  return std::clamp(speed, kMinSpeed, kMaxSpeed);

}

ResumeRecord ResumeRecord::FromJson(const QJsonObject &json) {

  ResumeRecord record;
  record.work = json["work"_L1].toString();
  record.kind = json["kind"_L1].toString();
  record.track = json["track"_L1].toString();
  record.pos_ms = std::clamp(json["pos_ms"_L1].toInteger(), static_cast<qint64>(0), kMaxPositionMs);
  record.track_dur_ms = std::clamp(json["track_dur_ms"_L1].toInteger(), static_cast<qint64>(0), kMaxPositionMs);
  record.speed = SafeSpeed(json["speed"_L1].toDouble(1.0));
  record.state = json["state"_L1].toString(QLatin1String(kStateInProgress));
  record.pinned = json["pinned"_L1].toBool(false);
  record.t = json["t"_L1].toString();
  record.extra = json;
  for (const char *key : {"work", "kind", "track", "pos_ms", "track_dur_ms", "speed", "state", "pinned", "t"}) {
    record.extra.remove(QLatin1String(key));
  }
  return record;

}

qint64 ResumeRecord::ClockMilliseconds(const QString &t) {
  return ParseClock(t).ms;
}

int ResumeRecord::CompareClock(const QString &a, const QString &b) {

  const ClockParts pa = ParseClock(a);
  const ClockParts pb = ParseClock(b);
  if (pa.ms != pb.ms) return pa.ms < pb.ms ? -1 : 1;
  if (pa.counter != pb.counter) return pa.counter < pb.counter ? -1 : 1;
  // The larger device id wins a tie, like in KONZEPT-cloud-sync.md, section 6.4.
  return pa.device.compare(pb.device);

}

int ResumeRecord::ExpiryDays(const QString &kind) {

  if (kind == QLatin1String(kKindPodcast)) return 90;
  if (kind == QLatin1String(kKindDrama)) return 180;
  return 365;

}

bool ResumeRecord::IsExpired(const qint64 now_ms) const {

  if (!is_in_progress()) return true;
  if (pinned) return false;
  return now_ms - ClockMilliseconds(t) > ExpiryDays(kind) * kMsecPerDay;

}

bool ResumeRecord::IsDroppable(const qint64 now_ms, const int grace_days) const {

  const qint64 age_ms = now_ms - ClockMilliseconds(t);
  if (!is_in_progress()) {
    // Finished, cleared and removed records are kept for the grace period, so they still win against an older record in progress from another device.
    return age_ms > grace_days * kMsecPerDay;
  }
  if (pinned) return false;
  return age_ms > (ExpiryDays(kind) + grace_days) * kMsecPerDay;

}

bool operator==(const ResumeRecord &a, const ResumeRecord &b) {
  return a.work == b.work && a.kind == b.kind && a.track == b.track && a.pos_ms == b.pos_ms && a.track_dur_ms == b.track_dur_ms && qFuzzyCompare(a.speed, b.speed) && a.state == b.state && a.pinned == b.pinned && a.t == b.t && a.extra == b.extra;
}
