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

#include <QJsonArray>
#include <QJsonValue>

#include "tagchangelist.h"

using namespace Qt::Literals::StringLiterals;

namespace TagChangeList {

namespace {

bool IsFieldName(const QString &name) {
  return !name.isEmpty() && name.length() <= 64 && std::all_of(name.begin(), name.end(), [](const QChar c) { return (c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9') || c == u'_'; });
}

// An ID has the same form as a device ID: 32 lowercase hex digits.
bool IsId(const QString &id) {
  return SyncClock::IsValidDeviceId(id);
}

bool ReadValue(const QString &field, const QJsonValue &json, QStringList *value) {

  if (!json.isArray()) return false;
  const QJsonArray array = json.toArray();
  if (array.count() > TagFieldValue::kMaxValues) return false;
  QStringList values;
  for (const QJsonValue &entry : array) {
    if (!entry.isString()) return false;
    values << entry.toString();
  }
  *value = TagFieldValue::Normalize(field, values);
  return TagFieldValue::IsValid(field, *value);

}

bool ReadVersion(const QString &field, const QJsonObject &json, const QString &device_id, TagVersion *version) {

  version->device_id = device_id;
  version->stamp = TagStamp::FromJson(json["v"_L1]);
  // The device that offers the version made at least one change in it.
  if (!version->stamp.Time(device_id).is_valid()) return false;
  if (!ReadValue(field, json["new"_L1], &version->value)) return false;
  const QJsonArray old = json["old"_L1].toArray();
  for (const QJsonValue &entry : old) {
    if (version->old.count() == TagFieldState::kMaxOld) break;
    QStringList value;
    if (!ReadValue(field, entry, &value)) return false;
    version->old << value;
  }
  return true;

}

bool ReadChange(const QJsonObject &json, const QString &device_id, TagChange *change) {

  const QJsonArray ids = json["id"_L1].toArray();
  for (const QJsonValue &id : ids) {
    if (!IsId(id.toString())) return false;
    if (change->ids.contains(id.toString())) continue;
    if (change->ids.count() == TagChange::kMaxIds) return false;
    change->ids << id.toString();
  }
  change->song = SongRef::FromJson(json["song"_L1].toObject());
  if (change->ids.isEmpty() || !change->song.is_valid()) return false;

  const QJsonObject fields = json["fields"_L1].toObject();
  for (auto it = fields.begin(); it != fields.end(); ++it) {
    if (!IsFieldName(it.key())) return false;
    if (!TagFieldValue::IsKnownField(it.key())) {
      change->unsupported << it.key();
      continue;
    }
    TagVersion version;
    if (ReadVersion(it.key(), it.value().toObject(), device_id, &version)) change->fields.insert(it.key(), version);
    else change->damaged << it.key();
  }

  const QJsonObject cover = json["cover"_L1].toObject();
  const QString cover_change = cover["change"_L1].toString();
  const SyncTimestamp cover_time = SyncTimestamp::FromString(cover["t"_L1].toString());
  if (cover_time.is_valid() && cover_time.device() == device_id && (cover_change == "set"_L1 || cover_change == "removed"_L1)) {
    change->cover = cover_change == "set"_L1 ? TagChange::Cover::Set : TagChange::Cover::Removed;
    change->cover_time = cover_time;
  }
  return true;

}

QString AckResultName(const TagAckResult result) {

  switch (result) {
    case TagAckResult::Applied:
      return u"applied"_s;
    case TagAckResult::Superseded:
      return u"superseded"_s;
    case TagAckResult::Declined:
      return u"declined"_s;
    case TagAckResult::None:
      break;
  }
  return QString();

}

TagAckResult AckResultFromName(const QString &name) {

  for (const TagAckResult result : {TagAckResult::Applied, TagAckResult::Superseded, TagAckResult::Declined}) {
    if (AckResultName(result) == name) return result;
  }
  return TagAckResult::None;

}

bool ReadAck(const QJsonObject &json, TagAck *ack) {

  ack->device_id = json["device"_L1].toString();
  ack->id = json["id"_L1].toString();
  if (!SyncClock::IsValidDeviceId(ack->device_id) || !IsId(ack->id)) return false;
  const QJsonObject fields = json["fields"_L1].toObject();
  for (auto it = fields.begin(); it != fields.end(); ++it) {
    const QJsonObject object = it.value().toObject();
    TagAck::Field field;
    field.stamp = TagStamp::FromJson(object["v"_L1]);
    field.result = AckResultFromName(object["result"_L1].toString());
    // A result that isn't known is no acknowledgement: the change stays in the list.
    if (IsFieldName(it.key()) && !field.stamp.is_empty() && field.result != TagAckResult::None) ack->fields.insert(it.key(), field);
  }
  return true;

}

}  // namespace

QJsonObject ChangesToJson(const QList<TagChange> &changes) {

  QJsonArray records;
  for (const TagChange &change : changes) {
    QJsonObject fields;
    for (auto it = change.fields.begin(); it != change.fields.end(); ++it) {
      QJsonObject field;
      field["new"_L1] = QJsonArray::fromStringList(it->value);
      if (!it->old.isEmpty()) {
        QJsonArray old;
        for (const QStringList &value : it->old) old << QJsonArray::fromStringList(value);
        field["old"_L1] = old;
      }
      field["v"_L1] = it->stamp.ToJson();
      fields[it.key()] = field;
    }
    QJsonObject record;
    record["id"_L1] = QJsonArray::fromStringList(change.ids.mid(0, TagChange::kMaxIds));
    record["song"_L1] = change.song.ToJson();
    record["fields"_L1] = fields;
    if (change.cover != TagChange::Cover::Unchanged) {
      record["cover"_L1] = QJsonObject{{"change"_L1, change.cover == TagChange::Cover::Set ? u"set"_s : u"removed"_s}, {"t"_L1, change.cover_time.ToString()}};
    }
    records << record;
  }
  return QJsonObject{{"records"_L1, records}};

}

bool ChangesFromJson(const QJsonObject &content, const QString &device_id, QList<TagChange> *changes, int *skipped) {

  const QJsonValue value = content["records"_L1];
  const QJsonArray records = value.toArray();
  if (!value.isArray() || records.count() > kMaxRecords) return false;
  *skipped = 0;
  for (const QJsonValue &record : records) {
    TagChange change;
    if (ReadChange(record.toObject(), device_id, &change)) *changes << change;
    else ++*skipped;
  }
  return true;

}

QJsonObject AcksToJson(const QList<TagAck> &acks) {

  QJsonArray records;
  for (const TagAck &ack : acks) {
    QJsonObject fields;
    for (auto it = ack.fields.begin(); it != ack.fields.end(); ++it) {
      if (it->result == TagAckResult::None) continue;
      fields[it.key()] = QJsonObject{{"v"_L1, it->stamp.ToJson()}, {"result"_L1, AckResultName(it->result)}};
    }
    if (!fields.isEmpty()) records << QJsonObject{{"device"_L1, ack.device_id}, {"id"_L1, ack.id}, {"fields"_L1, fields}};
  }
  return QJsonObject{{"records"_L1, records}};

}

bool AcksFromJson(const QJsonObject &content, QList<TagAck> *acks, int *skipped) {

  const QJsonValue value = content["records"_L1];
  const QJsonArray records = value.toArray();
  if (!value.isArray()) return false;
  *skipped = 0;
  for (const QJsonValue &record : records) {
    TagAck ack;
    if (ReadAck(record.toObject(), &ack)) *acks << ack;
    else ++*skipped;
  }
  return true;

}

}  // namespace TagChangeList
