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
#include <utility>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPair>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

#include "core/logging.h"
#include "tagchangestore.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr char kStateDevice[] = "tags/device";
constexpr char kStateLast[] = "tags/last";
constexpr char kStateWritten[] = "tags/written";
constexpr qint64 kDayMs = 24LL * 60 * 60 * 1000;
constexpr qint64 kKeepMs = 90 * kDayMs;
constexpr qint64 kKeepCoverMs = 30 * kDayMs;

QJsonArray ToJson(const QStringList &list) { return QJsonArray::fromStringList(list); }

QStringList ToStrings(const QJsonValue &value) {
  QStringList list;
  const QJsonArray array = value.toArray();
  for (const QJsonValue &entry : array) list << entry.toString();
  return list;
}

QJsonArray ToJson(const QList<QStringList> &lists) {
  QJsonArray array;
  for (const QStringList &list : lists) array << ToJson(list);
  return array;
}

QList<QStringList> ToLists(const QJsonValue &value) {
  QList<QStringList> lists;
  const QJsonArray array = value.toArray();
  for (const QJsonValue &entry : array) lists << ToStrings(entry);
  return lists;
}

QString ToText(const QJsonObject &object) { return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)); }
QJsonObject FromText(const QVariant &text) { return QJsonDocument::fromJson(text.toString().toUtf8()).object(); }
QString TimeText(const SyncTimestamp &time) { return time.is_valid() ? time.ToString() : QString(); }

QString StateToText(const TagFieldState &state) {
  QJsonArray declined;
  for (const TagStamp &stamp : state.declined) declined << stamp.ToJson();
  return ToText({{"known"_L1, ToJson(state.known)}, {"old"_L1, ToJson(state.old)}, {"v"_L1, state.stamp.ToJson()}, {"declined"_L1, declined}, {"own"_L1, state.own}});
}

TagFieldState StateFromText(const QVariant &text) {
  const QJsonObject object = FromText(text);
  TagFieldState state;
  state.known = ToStrings(object["known"_L1]);
  state.old = ToLists(object["old"_L1]);
  state.stamp = TagStamp::FromJson(object["v"_L1]);
  const QJsonArray declined = object["declined"_L1].toArray();
  for (const QJsonValue &stamp : declined) state.declined << TagStamp::FromJson(stamp);
  state.own = object["own"_L1].toBool();
  return state;
}

QString InfoToText(const TagChangeStore::SongInfo &info) {
  return ToText({{"ids"_L1, ToJson(info.ids)}, {"k"_L1, ToJson(info.keys)}, {"f"_L1, ToJson(info.files)}, {"cover"_L1, static_cast<int>(info.cover)},
                 {"cover_time"_L1, TimeText(info.cover_time)}, {"cover_seen"_L1, info.cover_seen.ToJson()}});
}

TagChangeStore::SongInfo InfoFromText(const QVariant &text) {
  const QJsonObject object = FromText(text);
  TagChangeStore::SongInfo info;
  info.ids = ToStrings(object["ids"_L1]);
  info.keys = ToStrings(object["k"_L1]);
  info.files = ToStrings(object["f"_L1]);
  info.cover_time = SyncTimestamp::FromString(object["cover_time"_L1].toString());
  if (info.cover_time.is_valid()) info.cover = object["cover"_L1].toInt() == static_cast<int>(TagChange::Cover::Removed) ? TagChange::Cover::Removed : TagChange::Cover::Set;
  info.cover_seen = TagStamp::FromJson(object["cover_seen"_L1]);
  return info;
}

bool Exec(QSqlQuery *q) {
  if (q->exec()) return true;
  qLog(Error) << "Sync tag changes:" << q->lastError().text();
  return false;
}

}  // namespace

TagChangeStore::TagChangeStore(SyncState *state, SyncSongs *songs, SyncClock *clock) : state_(state), songs_(songs), clock_(clock) {}

bool TagChangeStore::Load(QString *error) {

  if (!state_->EnsureSchema(u"tags"_s, {{
        u"CREATE TABLE tags_fields (song_id INTEGER NOT NULL, field TEXT NOT NULL, state TEXT NOT NULL, PRIMARY KEY (song_id, field)) WITHOUT ROWID"_s,
        u"CREATE TABLE tags_songs (song_id INTEGER PRIMARY KEY, info TEXT NOT NULL)"_s,
        u"CREATE TABLE tags_reopened (song_id INTEGER NOT NULL, field TEXT NOT NULL, versions TEXT NOT NULL, PRIMARY KEY (song_id, field)) WITHOUT ROWID"_s
      }}, error)) {
    return false;
  }

  fields_.clear();
  infos_.clear();
  reopened_.clear();
  by_name_.clear();

  QSqlQuery q(state_->db());
  q.setForwardOnly(true);
  const auto select = [&q, error](const QString &sql) {
    if (q.exec(sql)) return true;
    if (error) *error = q.lastError().text();
    return false;
  };
  if (!select(u"SELECT song_id, field, state FROM tags_fields"_s)) return false;
  while (q.next()) fields_[q.value(0).toLongLong()].insert(q.value(1).toString(), StateFromText(q.value(2)));
  if (!select(u"SELECT song_id, info FROM tags_songs"_s)) return false;
  while (q.next()) {
    const qint64 id = q.value(0).toLongLong();
    const SongInfo info = InfoFromText(q.value(1));
    for (const QString &name : info.ids) by_name_.insert(name, id);
    infos_.insert(id, info);
  }
  if (!select(u"SELECT song_id, field, versions FROM tags_reopened"_s)) return false;
  while (q.next()) {
    QList<TagVersion> versions;
    const QJsonArray array = FromText(q.value(2))["versions"_L1].toArray();
    for (const QJsonValue &value : array) {
      TagVersion version;
      version.device_id = value["device"_L1].toString();
      version.value = ToStrings(value["new"_L1]);
      version.old = ToLists(value["old"_L1]);
      version.stamp = TagStamp::FromJson(value["v"_L1]);
      if (!version.stamp.is_empty()) versions << version;
    }
    reopened_[q.value(0).toLongLong()].insert(q.value(1).toString(), versions);
  }

  last_ = SyncTimestamp::FromString(state_->Value(QLatin1String(kStateLast)));
  written_ = SyncTimestamp::FromString(state_->Value(QLatin1String(kStateWritten)));
  // The device can have got a new id while this was turned off.
  SetDeviceId(clock_->device_id());
  if (last_.is_valid()) clock_->Restore(last_);
  return true;

}

TagChangeRules TagChangeStore::rules() const { return TagChangeRules(clock_->device_id(), last_); }

SyncTimestamp TagChangeStore::Now() {

  last_ = clock_->Now();
  state_->SetValue(QLatin1String(kStateLast), last_.ToString());
  return last_;

}

void TagChangeStore::SetState(const qint64 id, const QString &field, const TagFieldState &state) {

  fields_[id].insert(field, state);
  QSqlQuery &q = state_->Prepared(u"INSERT OR REPLACE INTO tags_fields (song_id, field, state) VALUES (?, ?, ?)"_s);
  q.addBindValue(id);
  q.addBindValue(field);
  q.addBindValue(StateToText(state));
  Exec(&q);

  // Versions that are decided now don't have to be kept.
  const QList<TagVersion> versions = reopened(id, field);
  if (versions.isEmpty()) return;
  QList<TagVersion> open;
  const TagChangeRules current_rules = rules();
  for (const TagVersion &version : versions) {
    if (current_rules.Ack(state, version) == TagAckResult::None) open << version;
  }
  if (open.count() != versions.count()) SaveReopened(id, field, open);

}

void TagChangeStore::Reopen(const qint64 id, const QString &field, const QList<TagVersion> &versions) {
  SaveReopened(id, field, reopened(id, field) + versions);
}

void TagChangeStore::SaveReopened(const qint64 id, const QString &field, const QList<TagVersion> &versions) {

  if (versions.isEmpty()) {
    reopened_[id].remove(field);
    if (reopened_[id].isEmpty()) reopened_.remove(id);
    QSqlQuery &q = state_->Prepared(u"DELETE FROM tags_reopened WHERE song_id = ? AND field = ?"_s);
    q.addBindValue(id);
    q.addBindValue(field);
    Exec(&q);
    return;
  }

  reopened_[id].insert(field, versions);
  QJsonArray array;
  for (const TagVersion &version : versions) {
    array << QJsonObject{{"device"_L1, version.device_id}, {"new"_L1, ToJson(version.value)}, {"old"_L1, ToJson(version.old)}, {"v"_L1, version.stamp.ToJson()}};
  }
  QSqlQuery &q = state_->Prepared(u"INSERT OR REPLACE INTO tags_reopened (song_id, field, versions) VALUES (?, ?, ?)"_s);
  q.addBindValue(id);
  q.addBindValue(field);
  q.addBindValue(ToText({{"versions"_L1, array}}));
  Exec(&q);

}

void TagChangeStore::SaveInfo(const qint64 id, const SongInfo &info) {

  infos_.insert(id, info);
  for (const QString &name : info.ids) by_name_.insert(name, id);
  QSqlQuery &q = state_->Prepared(u"INSERT OR REPLACE INTO tags_songs (song_id, info) VALUES (?, ?)"_s);
  q.addBindValue(id);
  q.addBindValue(InfoToText(info));
  Exec(&q);

}

qint64 TagChangeStore::IdFor(const TagChange &change) const {

  for (const QString &name : change.ids) {
    const qint64 id = by_name_.value(name, -1);
    if (id != -1) return id;
  }
  return -1;

}

void TagChangeStore::AddNames(const qint64 id, const TagChange &change) {

  SongInfo info = infos_.value(id);
  const qsizetype count = info.ids.count();
  for (const QString &name : change.ids) {
    // A name belongs to one song only.
    if (info.ids.count() < TagChange::kMaxIds && !by_name_.contains(name)) info.ids << name;
  }
  if (info.ids.count() != count) SaveInfo(id, info);

}

void TagChangeStore::AddEdits(const qint64 id, const QList<Edit> &edits, const QStringList &keys, const TagChange::Cover cover) {

  for (const Edit &edit : edits) {
    const TagFieldState old_state = state(id, edit.field);
    TagFieldState new_state = old_state;
    if (TagFieldValue::IsValid(edit.field, edit.after)) {
      new_state = rules().Edited(old_state, edit.before && TagFieldValue::IsValid(edit.field, *edit.before) ? edit.before : std::nullopt, edit.after, Now());
    }
    else {
      // It can't be transferred. The value from before isn't here anymore, so it isn't offered either.
      if (!old_state.own) continue;
      new_state.own = false;
    }
    SetState(id, edit.field, new_state);
  }

  SongInfo info = infos_.value(id);
  if (info.ids.isEmpty()) info.ids << QUuid::createUuid().toString(QUuid::Id128);
  info.keys = keys + info.keys;
  info.keys.removeDuplicates();
  info.keys = info.keys.mid(0, SongRef::kMaxKeys);
  if (cover != TagChange::Cover::Unchanged) {
    info.cover = cover;
    info.cover_time = Now();
  }
  SaveInfo(id, info);

}

void TagChangeStore::SetCoverSeen(const qint64 id, const SyncTimestamp &time) {
  SongInfo info = infos_.value(id);
  info.cover_seen.Add(time);
  SaveInfo(id, info);
}

QList<TagChange> TagChangeStore::OwnChanges(int *waiting, const qsizetype max_bytes) const {

  const QString device_id = clock_->device_id();
  const TagChangeRules current_rules = rules();
  QList<QPair<SyncTimestamp, TagChange>> all;
  for (auto it = infos_.constBegin(); it != infos_.constEnd(); ++it) {
    const SongInfo &info = it.value();
    const SyncSongs::Entry entry = songs_->entry(it.key());
    if (!entry.is_valid() || info.ids.isEmpty()) continue;
    TagChange change;
    change.ids = info.ids;
    change.song = entry.ref;
    change.song.AddEarlier(info.keys, info.files);
    change.cover = info.cover;
    change.cover_time = info.cover_time;
    SyncTimestamp oldest = info.cover_time;
    const QMap<QString, TagFieldState> states = fields_.value(it.key());
    for (auto field = states.constBegin(); field != states.constEnd(); ++field) {
      if (!field.value().own) continue;
      change.fields.insert(field.key(), current_rules.OwnVersion(field.value()));
      const SyncTimestamp time = field.value().stamp.Time(device_id);
      if (time.is_valid() && (!oldest.is_valid() || time < oldest)) oldest = time;
    }
    if (!change.fields.isEmpty() || change.cover != TagChange::Cover::Unchanged) all << qMakePair(oldest, change);
  }
  std::sort(all.begin(), all.end(), [](const auto &a, const auto &b) { return a.first < b.first; });

  QList<TagChange> changes;
  qsizetype bytes = 0;
  for (const auto &entry : std::as_const(all)) {
    bytes += QJsonDocument(TagChangeList::ChangesToJson(QList<TagChange>() << entry.second)).toJson(QJsonDocument::Compact).size();
    if (bytes > max_bytes || changes.count() >= TagChangeList::kMaxRecords) break;
    changes << entry.second;
  }
  if (waiting) *waiting = static_cast<int>(all.count() - changes.count());
  std::sort(changes.begin(), changes.end(), [](const TagChange &a, const TagChange &b) { return a.ids.first() < b.ids.first(); });
  return changes;

}

void TagChangeStore::SetWritten(const QList<TagChange> &changes) {

  SyncTimestamp newest = written_;
  for (const TagChange &change : changes) {
    if (change.cover_time > newest) newest = change.cover_time;
    for (const TagVersion &version : change.fields) {
      const SyncTimestamp time = version.stamp.Time(clock_->device_id());
      if (time > newest) newest = time;
    }
  }
  if (newest == written_) return;
  written_ = newest;
  state_->SetValue(QLatin1String(kStateWritten), newest.ToString());

}

QList<TagAck> TagChangeStore::Acks(const QString &device_id, const QList<TagChange> &changes) const {

  const TagChangeRules current_rules = rules();
  QList<TagAck> acks;
  for (const TagChange &change : changes) {
    const qint64 id = IdFor(change);
    if (id == -1) continue;
    TagAck ack;
    ack.device_id = device_id;
    ack.id = change.ids.first();
    for (auto it = change.fields.constBegin(); it != change.fields.constEnd(); ++it) {
      TagAck::Field field;
      field.stamp = it.value().stamp;
      field.result = current_rules.Ack(state(id, it.key()), it.value());
      if (field.result != TagAckResult::None) ack.fields.insert(it.key(), field);
    }
    if (!ack.fields.isEmpty()) acks << ack;
  }
  return acks;

}

bool TagChangeStore::CleanUp(const QHash<QString, QList<TagAck>> &acks) {

  // By name and field the version each device has acknowledged.
  QList<QHash<QPair<QString, QString>, TagStamp>> acked;
  for (const QList<TagAck> &list : acks) {
    QHash<QPair<QString, QString>, TagStamp> stamps;
    for (const TagAck &ack : list) {
      if (ack.device_id != clock_->device_id()) continue;
      for (auto it = ack.fields.constBegin(); it != ack.fields.constEnd(); ++it) stamps.insert(qMakePair(ack.id, it.key()), it.value().stamp);
    }
    acked << stamps;
  }

  bool changed = false;
  SyncState::Transaction transaction(*state_);
  const QList<qint64> ids = infos_.keys();
  for (const qint64 id : ids) {
    SongInfo info = infos_.value(id);
    const QMap<QString, TagFieldState> states = fields_.value(id);
    for (auto it = states.constBegin(); it != states.constEnd(); ++it) {
      if (!it.value().own) continue;
      const TagFieldState &state = it.value();
      const auto count = std::count_if(acked.constBegin(), acked.constEnd(), [&info, &it, &state](const QHash<QPair<QString, QString>, TagStamp> &stamps) {
        return std::any_of(info.ids.constBegin(), info.ids.constEnd(), [&stamps, &it, &state](const QString &name) {
          const auto stamp = stamps.constFind(qMakePair(name, it.key()));
          return stamp != stamps.constEnd() && *stamp == state.stamp;
        });
      });
      const SyncTimestamp time = state.stamp.Time(clock_->device_id());
      const bool old = time.is_valid() && clock_->WallMs() - time.ms() > kKeepMs;
      if (count == 0 || (count != acked.count() && !old)) continue;
      TagFieldState done = state;
      done.own = false;
      SetState(id, it.key(), done);
      changed = true;
    }
    if (info.cover != TagChange::Cover::Unchanged && clock_->WallMs() - info.cover_time.ms() > kKeepCoverMs) {
      info.cover = TagChange::Cover::Unchanged;
      info.cover_time = SyncTimestamp();
      SaveInfo(id, info);
      changed = true;
    }
  }
  transaction.Commit();
  return changed;

}

void TagChangeStore::SetDeviceId(const QString &device_id) {

  const QString old_device_id = state_->Value(QLatin1String(kStateDevice));
  if (old_device_id == device_id) return;

  SyncState::Transaction transaction(*state_);
  if (!old_device_id.isEmpty()) {
    const SyncTimestamp written = written_;
    const auto is_written = [&written](const SyncTimestamp &time) { return !time.is_valid() || !(time > written); };
    last_ = SyncTimestamp();
    written_ = SyncTimestamp();
    state_->SetValue(QLatin1String(kStateLast), QString());
    state_->SetValue(QLatin1String(kStateWritten), QString());
    const QList<qint64> ids = fields_.keys();
    for (const qint64 id : ids) {
      const QMap<QString, TagFieldState> states = fields_.value(id);
      for (auto it = states.constBegin(); it != states.constEnd(); ++it) {
        if (!it.value().own) continue;
        TagFieldState state = it.value();
        if (is_written(state.stamp.Time(old_device_id))) state.own = false;
        else state.stamp.Add(Now());
        SetState(id, it.key(), state);
      }
    }
    const QList<qint64> info_ids = infos_.keys();
    for (const qint64 id : info_ids) {
      SongInfo info = infos_.value(id);
      if (info.cover == TagChange::Cover::Unchanged) continue;
      if (is_written(info.cover_time)) {
        info.cover = TagChange::Cover::Unchanged;
        info.cover_time = SyncTimestamp();
      }
      else {
        info.cover_time = Now();
      }
      SaveInfo(id, info);
    }
  }
  state_->SetValue(QLatin1String(kStateDevice), device_id);
  transaction.Commit();

}
