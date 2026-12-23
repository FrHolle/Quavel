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

#ifndef RESUMERECORD_H
#define RESUMERECORD_H

#include <QtGlobal>
#include <QString>
#include <QJsonObject>

// Resume position ("Lesezeichen") of one spoken word work: an audiobook, a radio play or a podcast episode.
// The fields and their JSON names follow releases/KONZEPT-hoerpositionen.md, section 5, and are the same on desktop and Android.
struct ResumeRecord {
  // Kind of the work, decides the expiry period.
  static constexpr char kKindAudiobook[] = "audiobook";
  static constexpr char kKindDrama[] = "drama";
  static constexpr char kKindPodcast[] = "podcast";

  static constexpr char kStateInProgress[] = "in_progress";
  static constexpr char kStateFinished[] = "finished";
  static constexpr char kStateCleared[] = "cleared";
  static constexpr char kStateRemoved[] = "removed";

  QString work;
  QString kind;
  QString track;
  // The keys made from the tags, when work or track are made from MusicBrainz IDs, so devices that don't read the IDs find the record too.
  QString work_alt;
  QString track_alt;
  qint64 pos_ms = 0;
  qint64 track_dur_ms = 0;
  double speed = 1.0;

  // Playback speed limits, an invalid speed from a damaged file or a sync becomes 1.
  static constexpr double kMinSpeed = 0.25;
  static constexpr double kMaxSpeed = 4.0;
  static double SafeSpeed(const double speed);
  // Positions and lengths are limited to this, so they can be converted to nanoseconds.
  static constexpr qint64 kMaxPositionMs = 1000LL * 1000 * 1000 * 1000;
  QString state;
  bool pinned = false;
  // Hybrid logical clock "<milliseconds>-<counter>-<device>", decides last writer wins.
  QString t;
  // Fields of newer versions, kept and written again unchanged.
  QJsonObject extra;

  bool is_valid() const { return !work.isEmpty() && !t.isEmpty(); }
  bool is_in_progress() const { return state == QLatin1String(kStateInProgress); }

  // Whether both records are for the same work, also when one device made the key from the tags and the other from the MusicBrainz ID.
  bool IsSameWork(const QString &other_work, const QString &other_work_alt) const;
  bool IsTrack(const QString &other_track, const QString &other_track_alt) const;

  QJsonObject ToJson() const;
  static ResumeRecord FromJson(const QJsonObject &json);

  // Milliseconds since the epoch of the clock value, 0 if it can't be parsed.
  static qint64 ClockMilliseconds(const QString &t);
  // Compares two clock values: negative if a is older than b, 0 if equal, positive if a is newer.
  static int CompareClock(const QString &a, const QString &b);

  // Expiry period in days for an untouched record of the kind, see section 7.2.
  static int ExpiryDays(const QString &kind);
  static int DefaultExpiryDays(const QString &kind);
  // Sets the period of a kind on this device, 0 is never.
  static void SetExpiryDays(const QString &kind, const int days);
  // Whether the record no longer shows in the "continue listening" list.
  // Finished, cleared and removed records are hidden right away, pinned ones in progress never expire.
  bool IsExpired(const qint64 now_ms) const;
  // Whether the record may be dropped from the store, which is the expiry plus a grace period, so another device with a wrong clock can't lose it.
  bool IsDroppable(const qint64 now_ms, const int grace_days) const;
};

bool operator==(const ResumeRecord &a, const ResumeRecord &b);

#endif  // RESUMERECORD_H
