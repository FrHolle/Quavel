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
#include <cmath>

#include <QJsonValue>

#include "titlestats.h"

using namespace Qt::Literals::StringLiterals;

namespace TitleStats {

namespace {

bool ReadCount(const QJsonObject &object, const QString &name, qint64 *count) {

  const QJsonValue value = object[name];
  if (value.isUndefined()) return true;
  const qint64 number = value.toInteger(-1);
  if (number < 0) return false;
  *count = std::min(number, kMaxCount);
  return true;

}

}  // namespace

QString FileName(const int index) { return u"titles-"_s + QString::number(index, 16); }

int FileIndex(const QString &uid) {

  if (uid.length() != 32 || !std::all_of(uid.cbegin(), uid.cend(), [](const QChar c) { return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f'); })) return -1;
  return uid.left(1).toInt(nullptr, 16);

}

bool Plays::is_empty(const QString &device_id) const {
  return base == 0 && count == 0 && skip_base == 0 && skip_count == 0 && last_played == 0 && (!epoch.is_valid() || epoch.device() != device_id);
}

QJsonObject Record::ToJson() const {

  QJsonObject object;
  object["id"_L1] = uid;
  object["song"_L1] = song.ToJson();
  if (rating.is_set()) {
    QJsonObject rating_object;
    // Not the digits that come from the float.
    rating_object["v"_L1] = rating.value > 0.0F ? QJsonValue(std::round(static_cast<double>(rating.value) * 1000.0) / 1000.0) : QJsonValue(QJsonValue::Null);
    rating_object["t"_L1] = rating.time.ToString();
    object["rating"_L1] = rating_object;
  }
  if (has_plays) {
    QJsonObject plays_object;
    plays_object["epoch"_L1] = plays.epoch.is_valid() ? plays.epoch.ToString() : u""_s;
    plays_object["base"_L1] = plays.base;
    plays_object["n"_L1] = plays.count;
    plays_object["skip_base"_L1] = plays.skip_base;
    plays_object["skips"_L1] = plays.skip_count;
    plays_object["last"_L1] = plays.last_played;
    object["plays"_L1] = plays_object;
  }
  return object;

}

Record Record::FromJson(const QJsonObject &object) {

  Record record;
  record.uid = object["id"_L1].toString();
  record.song = SongRef::FromJson(object["song"_L1].toObject());
  if (!record.is_valid()) return Record();

  const QJsonObject rating_object = object["rating"_L1].toObject();
  const QJsonValue value = rating_object["v"_L1];
  const SyncTimestamp time = SyncTimestamp::FromString(rating_object["t"_L1].toString());
  if (time.is_valid() && (value.isNull() || (value.isDouble() && value.toDouble() >= 0.0 && value.toDouble() <= 1.0))) {
    record.rating.value = static_cast<float>(value.toDouble(0.0));
    record.rating.time = time;
  }

  if (object["plays"_L1].isObject()) {
    const QJsonObject plays_object = object["plays"_L1].toObject();
    Plays plays;
    const QString epoch = plays_object["epoch"_L1].toString();
    plays.epoch = SyncTimestamp::FromString(epoch);
    if ((epoch.isEmpty() || plays.epoch.is_valid()) &&
        ReadCount(plays_object, u"base"_s, &plays.base) && ReadCount(plays_object, u"n"_s, &plays.count) &&
        ReadCount(plays_object, u"skip_base"_s, &plays.skip_base) && ReadCount(plays_object, u"skips"_s, &plays.skip_count)) {
      plays.last_played = std::max(0LL, static_cast<long long>(plays_object["last"_L1].toInteger(0)));
      record.plays = plays;
      record.has_plays = true;
    }
  }
  return record;

}

bool SameRating(const float a, const float b) {
  return std::abs(std::max(a, 0.0F) - std::max(b, 0.0F)) < 0.0006F;
}

Rating MergeRatings(const QList<Rating> &ratings) {

  Rating best;
  for (const Rating &rating : ratings) {
    if (!rating.is_set()) continue;
    if (best.is_set() && best.is_old() && rating.is_old() && !SameRating(best.value, rating.value)) {
      if (rating.value > best.value) best = rating;
    }
    else if (!best.is_set() || rating.time > best.time) {
      best = rating;
    }
  }
  return best;

}

Totals MergePlays(const QList<Plays> &plays) {

  Totals totals;
  for (const Plays &device : plays) {
    if (device.epoch > totals.epoch) totals.epoch = device.epoch;
  }
  qint64 base = 0;
  qint64 skip_base = 0;
  for (const Plays &device : plays) {
    if (device.epoch != totals.epoch) continue;
    base = std::max(base, device.base);
    skip_base = std::max(skip_base, device.skip_base);
    totals.plays += device.count;
    totals.skips += device.skip_count;
    totals.last_played = std::max(totals.last_played, device.last_played);
  }
  totals.plays = std::min(totals.plays + base, kMaxCount);
  totals.skips = std::min(totals.skips + skip_base, kMaxCount);
  return totals;

}

}  // namespace TitleStats
