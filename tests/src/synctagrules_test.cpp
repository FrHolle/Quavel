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

#include "gtest_include.h"

#include <algorithm>
#include <optional>
#include <random>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include "sync/tagchangelist.h"
#include "sync/tagchangerules.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=returning-void-expression

// Android has the same tests in TagChangeRulesTest.kt.

namespace {

using Result = TagDecision::Result;
using Reason = TagDecision::Reason;

constexpr qint64 kStart = 1798761600000;

QString DeviceId(const QString &letter) {
  return letter.repeated(32);
}

SyncTimestamp Time(const QString &letter, const qint64 number) {
  return number > 0 ? SyncTimestamp(kStart + number, 0, DeviceId(letter)) : SyncTimestamp();
}

TagStamp Stamp(const QJsonValue &json) {
  TagStamp stamp;
  const QJsonObject object = json.toObject();
  for (auto it = object.begin(); it != object.end(); ++it) stamp.Add(Time(it.key(), it.value().toInteger()));
  return stamp;
}

QStringList Strings(const QJsonValue &json) {
  QStringList list;
  const QJsonArray array = json.toArray();
  for (const QJsonValue &value : array) list << value.toString();
  return list;
}

QJsonObject Cases() {
  QFile file(QStringLiteral(STRAWBERRYTAG_SYNC_DATA_DIR) + "/tag-rules.json"_L1);
  EXPECT_TRUE(file.open(QIODevice::ReadOnly));
  return QJsonDocument::fromJson(file.readAll()).object();
}

QString ResultName(const Result result) {
  switch (result) {
    case Result::Nothing: return u"nothing"_s;
    case Result::Merge: return u"merge"_s;
    case Result::Successor: return u"successor"_s;
    case Result::Conflict: return u"conflict"_s;
  }
  return QString();
}

QString ReasonName(const Reason reason) {
  switch (reason) {
    case Reason::None: return QString();
    case Reason::Independent: return u"independent"_s;
    case Reason::ChangedOutside: return u"changed_outside"_s;
    case Reason::UnknownStart: return u"unknown_start"_s;
    case Reason::Untrusted: return u"untrusted"_s;
  }
  return QString();
}

QString AckName(const TagAckResult result) {
  switch (result) {
    case TagAckResult::None: return QString();
    case TagAckResult::Applied: return u"applied"_s;
    case TagAckResult::Superseded: return u"superseded"_s;
    case TagAckResult::Declined: return u"declined"_s;
  }
  return QString();
}

TagVersion Version(const QString &letter, const QStringList &value, const QList<QStringList> &old, const TagStamp &stamp) {
  TagVersion version;
  version.device_id = DeviceId(letter);
  version.value = value;
  version.old = old;
  version.stamp = stamp;
  return version;
}

TagStamp Stamp(const QList<SyncTimestamp> &times) {
  TagStamp stamp;
  for (const SyncTimestamp &time : times) stamp.Add(time);
  return stamp;
}

bool SameVersion(const TagVersion &a, const TagVersion &b) {
  return a.device_id == b.device_id && a.value == b.value && a.old == b.old && a.stamp == b.stamp;
}

const QStringList kA = QStringList() << u"A"_s;
const QStringList kB = QStringList() << u"B"_s;
const QStringList kC = QStringList() << u"C"_s;

}  // namespace

TEST(TagFieldValueTest, SharedCases) {

  const QJsonArray cases = Cases()["values"_L1].toArray();
  ASSERT_FALSE(cases.isEmpty());
  for (const QJsonValue &entry : cases) {
    const QJsonObject object = entry.toObject();
    const QString field = object["field"_L1].toString();
    const QStringList values = TagFieldValue::Normalize(field, Strings(object["in"_L1]));
    const std::string name = QJsonDocument(object).toJson(QJsonDocument::Compact).toStdString();
    EXPECT_EQ(Strings(object["out"_L1]), values) << name;
    EXPECT_EQ(object["valid"_L1].toBool(), TagFieldValue::IsValid(field, values)) << name;
    EXPECT_EQ(values, TagFieldValue::Normalize(field, values)) << name;
  }

}

TEST(TagFieldValueTest, Limits) {

  const QString umlaut = u"\u00e4"_s;  // Two bytes.
  EXPECT_TRUE(TagFieldValue::IsValid(u"title"_s, QStringList() << umlaut.repeated(8192)));
  EXPECT_FALSE(TagFieldValue::IsValid(u"title"_s, QStringList() << umlaut.repeated(8192) << u"a"_s));
  EXPECT_TRUE(TagFieldValue::IsValid(u"lyrics"_s, QStringList() << umlaut.repeated(512 * 1024)));
  EXPECT_FALSE(TagFieldValue::IsValid(u"lyrics"_s, QStringList() << umlaut.repeated(512 * 1024) + u'a'));
  EXPECT_TRUE(TagFieldValue::IsValid(u"genre"_s, QStringList(64, u"a"_s)));
  EXPECT_FALSE(TagFieldValue::IsValid(u"genre"_s, QStringList(65, u"a"_s)));
  EXPECT_FALSE(TagFieldValue::IsValid(u"title"_s, QStringList() << QString(QChar(0xD83C))));
  EXPECT_FALSE(TagFieldValue::IsValid(u"title"_s, QStringList() << QString(QChar(0xDFB5)) + QChar(0xD83C)));

}

TEST(TagChangeRulesTest, SharedCases) {

  const QJsonArray cases = Cases()["decisions"_L1].toArray();
  ASSERT_FALSE(cases.isEmpty());
  for (const QJsonValue &entry : cases) {
    const QJsonObject object = entry.toObject();
    const std::string name = object["case"_L1].toString().toStdString();
    const QJsonObject state_object = object["state"_L1].toObject();
    TagFieldState state;
    state.known = Strings(state_object["known"_L1]);
    state.stamp = Stamp(state_object["stamp"_L1]);
    const QJsonArray declined = state_object["declined"_L1].toArray();
    for (const QJsonValue &stamp : declined) state.declined << Stamp(stamp);
    QList<TagVersion> versions;
    const QJsonArray version_array = object["versions"_L1].toArray();
    for (const QJsonValue &value : version_array) {
      QList<QStringList> old;
      const QJsonArray old_array = value["old"_L1].toArray();
      for (const QJsonValue &old_value : old_array) old << Strings(old_value);
      versions << Version(value["device"_L1].toString(), Strings(value["value"_L1]), old, Stamp(value["v"_L1]));
    }

    const TagChangeRules rules(DeviceId(u"a"_s), Time(u"a"_s, object["last"_L1].toInteger()));
    const QStringList file = Strings(object["file"_L1]);
    const TagDecision decision = rules.Decide(state, file, versions);
    EXPECT_EQ(object["result"_L1].toString(), ResultName(decision.result)) << name;
    EXPECT_EQ(object["reason"_L1].toString(), ReasonName(decision.reason)) << name;
    EXPECT_EQ(Strings(object["value"_L1]), decision.value) << name;
    EXPECT_TRUE(Stamp(object["stamp"_L1]) == decision.stamp) << name;
    const QJsonArray acks = object["acks"_L1].toArray();
    ASSERT_EQ(acks.count(), versions.count()) << name;
    for (qsizetype i = 0; i < acks.count(); ++i) EXPECT_EQ(acks[i].toString(), AckName(rules.Ack(state, versions[i]))) << name;

    // The order of the devices changes nothing.
    std::reverse(versions.begin(), versions.end());
    const TagDecision reversed = rules.Decide(state, file, versions);
    EXPECT_EQ(decision.result, reversed.result) << name;
    EXPECT_EQ(decision.reason, reversed.reason) << name;
    EXPECT_TRUE(decision.stamp == reversed.stamp) << name;

    // Once applied, nothing is left to do.
    if (decision.result == Result::Merge || decision.result == Result::Successor) {
      const TagFieldState applied = rules.Applied(state, file, decision);
      EXPECT_EQ(Result::Nothing, rules.Decide(applied, decision.value, versions).result) << name;
    }
    if (decision.result == Result::Conflict) {
      const SyncTimestamp time = Time(u"a"_s, 200);
      const TagFieldState edited = rules.Edited(state, file, file, time, decision.versions);
      EXPECT_EQ(Result::Nothing, TagChangeRules(DeviceId(u"a"_s), time).Decide(edited, file, versions).result) << name;
      const TagFieldState not_wanted = rules.Declined(state, decision.versions);
      EXPECT_EQ(Result::Nothing, rules.Decide(not_wanted, file, versions).result) << name;
    }
  }

}

// A conflict is decided on one device and is a normal change for the other one.
TEST(TagChangeRulesTest, DecidedForAll) {

  const SyncTimestamp a1 = Time(u"a"_s, 1);
  const SyncTimestamp a2 = Time(u"a"_s, 2);
  const SyncTimestamp b1 = Time(u"b"_s, 1);
  const TagChangeRules rules_a(DeviceId(u"a"_s), a2);
  const TagChangeRules rules_b(DeviceId(u"b"_s), b1);
  TagFieldState a = rules_a.Edited(TagFieldState(), kA, kB, a1);
  TagFieldState b = rules_b.Edited(TagFieldState(), kA, kC, b1);

  const TagDecision conflict = rules_a.Decide(a, kB, QList<TagVersion>() << rules_b.OwnVersion(b));
  ASSERT_EQ(Result::Conflict, conflict.result);
  a = rules_a.Edited(a, kB, kB, a2, conflict.versions);
  EXPECT_TRUE(a.stamp == Stamp({a2, b1}));
  EXPECT_EQ(QList<QStringList>() << kA << kC, a.old);

  const TagDecision successor = rules_b.Decide(b, kC, QList<TagVersion>() << rules_a.OwnVersion(a));
  ASSERT_EQ(Result::Successor, successor.result);
  b = rules_b.Applied(b, kC, successor);
  EXPECT_EQ(kB, b.known);
  EXPECT_FALSE(b.own);
  EXPECT_EQ(TagAckResult::Applied, rules_b.Ack(b, rules_a.OwnVersion(a)));

}

TEST(TagChangeRulesTest, Undo) {

  const SyncTimestamp a1 = Time(u"a"_s, 1);
  const SyncTimestamp a2 = Time(u"a"_s, 2);
  const TagVersion remote = Version(u"b"_s, kB, QList<QStringList>() << kA, Stamp({Time(u"b"_s, 1)}));
  const TagChangeRules rules(DeviceId(u"a"_s), a1);

  // A value of another device is open again, without a new change.
  const TagFieldState before;
  const TagFieldState after = rules.Applied(before, kA, rules.Decide(before, kA, QList<TagVersion>() << remote));
  const TagFieldState undone = rules.Undone(before, after, kA, a2);
  EXPECT_TRUE(undone.stamp.is_empty());
  EXPECT_EQ(Result::Successor, rules.Decide(undone, kA, QList<TagVersion>() << remote).result);

  // An own value may be on other devices already.
  const TagFieldState edited = rules.Edited(before, kA, kC, a1);
  const TagFieldState back = rules.Undone(before, edited, kA, a2);
  EXPECT_TRUE(back.own);
  EXPECT_EQ(kA, back.known);
  EXPECT_TRUE(back.stamp == Stamp({a2}));
  EXPECT_EQ(QList<QStringList>() << kC, back.old);

}

TEST(TagChangeRulesTest, OldValues) {

  const TagChangeRules rules(DeviceId(u"a"_s), Time(u"a"_s, 100));
  TagFieldState state;
  QStringList file = QStringList() << u"0"_s;
  for (int i = 1; i <= 12; ++i) {
    const QStringList value = QStringList() << QString::number(i);
    state = rules.Edited(state, file, value, Time(u"a"_s, i));
    file = value;
  }
  ASSERT_EQ(TagFieldState::kMaxOld, state.old.count());
  EXPECT_EQ(QStringList() << u"0"_s, state.old.first());
  EXPECT_EQ(QStringList() << u"5"_s, state.old[1]);
  EXPECT_EQ(QStringList() << u"11"_s, state.old.last());

  // Without the old value, there is nothing to compare with on the other devices.
  EXPECT_TRUE(rules.Edited(TagFieldState(), std::nullopt, kA, Time(u"a"_s, 1)).old.isEmpty());

}

TEST(TagChangeListTest, SharedCases) {

  const QJsonObject cases = Cases();
  const QString device = DeviceId(u"b"_s);
  const QJsonArray records = cases["records"_L1].toArray();
  ASSERT_FALSE(records.isEmpty());
  for (const QJsonValue &entry : records) {
    const std::string name = entry["case"_L1].toString().toStdString();
    QList<TagChange> changes;
    int skipped = -1;
    ASSERT_TRUE(TagChangeList::ChangesFromJson(QJsonObject{{"records"_L1, QJsonArray{entry["record"_L1]}}}, device, &changes, &skipped)) << name;
    if (entry["fields"_L1].isNull()) {
      EXPECT_TRUE(changes.isEmpty()) << name;
      EXPECT_EQ(1, skipped) << name;
      continue;
    }
    ASSERT_EQ(1, changes.count()) << name;
    EXPECT_EQ(0, skipped) << name;
    EXPECT_EQ(Strings(entry["fields"_L1]), QStringList(changes.first().fields.keys())) << name;
    EXPECT_EQ(Strings(entry["unsupported"_L1]), changes.first().unsupported) << name;
    EXPECT_EQ(Strings(entry["damaged"_L1]), changes.first().damaged) << name;
  }

  // Read and written again, it's the same.
  const QJsonObject complete = cases["complete"_L1].toObject();
  QList<TagChange> changes;
  int skipped = -1;
  ASSERT_TRUE(TagChangeList::ChangesFromJson(complete, device, &changes, &skipped));
  EXPECT_EQ(complete, TagChangeList::ChangesToJson(changes));
  ASSERT_EQ(1, changes.count());
  EXPECT_EQ(TagChange::Cover::Set, changes.first().cover);
  EXPECT_EQ(QStringList() << u"Rock"_s << u"Pop"_s, changes.first().fields[u"genre"_s].value);

}

TEST(TagChangeListTest, Limits) {

  const QString device = DeviceId(u"b"_s);
  const QJsonObject record = Cases()["complete"_L1]["records"_L1][0].toObject();
  QJsonArray records;
  for (int i = 0; i < TagChangeList::kMaxRecords; ++i) records << record;
  QList<TagChange> changes;
  int skipped = 0;
  EXPECT_TRUE(TagChangeList::ChangesFromJson(QJsonObject{{"records"_L1, records}}, device, &changes, &skipped));
  records << record;
  EXPECT_FALSE(TagChangeList::ChangesFromJson(QJsonObject{{"records"_L1, records}}, device, &changes, &skipped));
  EXPECT_FALSE(TagChangeList::ChangesFromJson(QJsonObject(), device, &changes, &skipped));
  EXPECT_FALSE(TagChangeList::ChangesFromJson(QJsonObject{{"records"_L1, 1}}, device, &changes, &skipped));

  TagStamp stamp;
  for (int i = 0; i < TagStamp::kMaxDevices; ++i) stamp.Add(SyncTimestamp(kStart, 0, u"%1"_s.arg(i, 32, 16, QChar(u'0'))));
  EXPECT_TRUE(TagStamp::FromJson(stamp.ToJson()) == stamp);
  stamp.Add(Time(u"a"_s, 1));
  EXPECT_TRUE(TagStamp::FromJson(stamp.ToJson()).is_empty());

}

TEST(TagChangeListTest, Acks) {

  TagAck ack;
  ack.device_id = DeviceId(u"b"_s);
  ack.id = u"1"_s.repeated(32);
  for (const auto &[name, result] : {std::pair(u"title"_s, TagAckResult::Applied), std::pair(u"genre"_s, TagAckResult::Declined), std::pair(u"album"_s, TagAckResult::Superseded)}) {
    TagAck::Field field;
    field.stamp = Stamp({Time(u"b"_s, 1)});
    field.result = result;
    ack.fields.insert(name, field);
  }
  const QJsonObject json = TagChangeList::AcksToJson(QList<TagAck>() << ack << TagAck());
  ASSERT_EQ(1, json["records"_L1].toArray().count());

  QList<TagAck> acks;
  int skipped = -1;
  ASSERT_TRUE(TagChangeList::AcksFromJson(json, &acks, &skipped));
  EXPECT_EQ(0, skipped);
  EXPECT_EQ(json, TagChangeList::AcksToJson(acks));
  EXPECT_EQ(3, acks.first().fields.count());

  // A result of a later version is no acknowledgement.
  QJsonObject record = json["records"_L1][0].toObject();
  record["fields"_L1] = QJsonObject{{"title"_L1, QJsonObject{{"v"_L1, Stamp({Time(u"b"_s, 1)}).ToJson()}, {"result"_L1, u"later"_s}}}};
  acks.clear();
  ASSERT_TRUE(TagChangeList::AcksFromJson(QJsonObject{{"records"_L1, QJsonArray{record, 1}}}, &acks, &skipped));
  EXPECT_EQ(1, skipped);
  ASSERT_EQ(1, acks.count());
  EXPECT_TRUE(acks.first().fields.isEmpty());

}

// One field of one song on several devices that change it, read the lists late, decline, undo, clean up, are restored from a backup, and have
// wrong clocks. Every change has a number. The simulation knows all changes that led to a value, independently of the stamps.
namespace {

class Simulation {
 public:
  explicit Simulation(const quint32 seed) : random_(seed), next_change_(1) {

    const int count = Number(2, 4);
    for (int i = 0; i < count; ++i) {
      Device device;
      device.publisher = i;
      device.file = Value(0);
      device.clock = Number(0, 1000000);
      devices_ << device;
      publishers_ << Publisher{NewId(), {Offer()}};
    }

  }

  void Run() {

    const int steps = Number(3, 40);
    for (int i = 0; i < steps && !::testing::Test::HasFailure(); ++i) {
      Device &device = devices_[Number(0, static_cast<int>(devices_.count()) - 1)];
      const int action = Number(0, 99);
      if (action < 30) {
        Save(&device, Value(Number(0, 3)), QList<Offer>());
      }
      else if (action < 36) {
        device.file = QStringList() << u"outside %1"_s.arg(Number(0, 2));
      }
      else if (action < 44) {
        Undo(&device);
      }
      else if (action < 52) {
        CleanUp(&device);
      }
      else if (action < 55) {
        Restore(&device);
      }
      else {
        Sync(&device, false);
      }
      Publish(&device);
    }

    // Everybody reads everything and decides, until nothing is left.
    bool changed = true;
    for (int round = 0; changed; ++round) {
      ASSERT_LT(round, 6);
      changed = false;
      for (Device &device : devices_) {
        changed = Sync(&device, true) || changed;
        Publish(&device);
      }
    }

    // Who didn't decline, lose data or change the file outside has the same value as the others.
    QSet<QStringList> values;
    bool any_change = false;
    for (const Device &device : std::as_const(devices_)) {
      any_change = any_change || !device.state.stamp.is_empty();
      if (!device.declined && !device.restored && !device.state.stamp.is_empty() && device.file == device.state.known) values << device.file;
    }
    EXPECT_TRUE(!any_change || values.count() <= 1);

  }

 private:
  struct Offer {
    std::optional<TagVersion> version;
    QSet<int> changes;
    int change = 0;
  };
  struct Publisher {
    QString id;
    QList<Offer> offers;  // All there ever were, the devices read them late.
  };
  struct Content {
    QStringList file;
    TagFieldState state;
    QSet<int> changes = QSet<int>() << 0;
    int change = 0;
  };
  struct Device : Content {
    int publisher = 0;
    qint64 clock = 0;
    SyncTimestamp last;
    QMap<int, qsizetype> read;  // By publisher.
    TagFieldState acked;        // What the others know of this device.
    std::optional<Content> before;
    QStringList saved;
    QList<Offer> taken;  // Copies of the versions of the last save, they may be cleaned up before it's undone.
    QList<Offer> kept;
    QList<Content> backups;
    bool declined = false;
    bool restored = false;
  };

  int Number(const int from, const int to) { return std::uniform_int_distribution<int>(from, to)(random_); }
  QString NewId() { return u"%1"_s.arg(++ids_, 32, 16, QChar(u'0')); }
  static QStringList Value(const int number) { return QStringList() << u"value %1"_s.arg(number); }
  TagChangeRules Rules(const Device &device) const { return TagChangeRules(publishers_[device.publisher].id, device.last); }

  SyncTimestamp Now(Device *device) {
    device->clock += Number(1, 50);
    device->last = SyncTimestamp(kStart + device->clock, 0, publishers_[device->publisher].id);
    return device->last;
  }

  void Publish(Device *device) {
    Offer offer;
    if (device->state.own) {
      offer.version = Rules(*device).OwnVersion(device->state);
      offer.changes = device->changes;
      offer.change = device->change;
    }
    publishers_[device->publisher].offers << offer;
  }

  void Remember(Device *device, const QList<Offer> &taken) {
    device->before = static_cast<const Content&>(*device);
    device->taken = taken;
    device->backups << static_cast<const Content&>(*device);
  }

  void Save(Device *device, const QStringList &value, const QList<Offer> &seen) {
    Remember(device, seen);
    const TagChangeRules rules = Rules(*device);
    QList<TagVersion> versions;
    for (const Offer &offer : seen) {
      versions << *offer.version;
      device->changes += offer.changes;
    }
    device->state = rules.Edited(device->state, device->file, value, Now(device), versions);
    device->file = value;
    device->change = next_change_++;
    device->changes << device->change;
    device->saved = value;
  }

  void Undo(Device *device) {
    if (!device->before || device->file != device->saved) return;
    const Content before = *device->before;
    const TagChangeRules rules = Rules(*device);
    const bool own = before.state.stamp.Time(publishers_[device->publisher].id) != device->state.stamp.Time(publishers_[device->publisher].id);
    device->state = rules.Undone(before.state, device->state, before.file, Now(device));
    device->file = before.file;
    if (own) {
      device->change = next_change_++;
      device->changes << device->change;
    }
    else {
      device->change = before.change;
      device->changes = before.changes;
      device->kept << device->taken;
    }
    device->before.reset();
  }

  // The own version is no longer needed when all others decided about it.
  void CleanUp(Device *device) {
    if (!device->state.own) return;
    const TagVersion version = Rules(*device).OwnVersion(device->state);
    for (const Publisher &publisher : std::as_const(publishers_)) {
      if (publisher.id == version.device_id) continue;
      const auto it = std::find_if(devices_.begin(), devices_.end(), [this, &publisher](const Device &other) { return publishers_[other.publisher].id == publisher.id; });
      if (it == devices_.end() || TagChangeRules(publisher.id, it->last).Ack(it->acked, version) == TagAckResult::None) return;
    }
    device->state.own = false;
  }

  // The profile is older than the files, and the folder of the old device ID stays.
  void Restore(Device *device) {
    if (!device->backups.isEmpty() && Number(0, 1) == 1) {
      const Content backup = device->backups[Number(0, static_cast<int>(device->backups.count()) - 1)];
      device->state = backup.state;
      device->change = backup.change;
      device->changes = backup.changes;
    }
    device->state.own = false;
    device->publisher = static_cast<int>(publishers_.count());
    publishers_ << Publisher{NewId(), {Offer()}};
    device->last = SyncTimestamp();
    device->acked = TagFieldState();
    device->before.reset();
    device->restored = true;
  }

  bool Sync(Device *device, const bool all) {

    const TagChangeRules rules = Rules(*device);
    QList<Offer> offers = device->kept;
    for (int i = 0; i < publishers_.count(); ++i) {
      if (i == device->publisher) continue;
      const qsizetype latest = publishers_[i].offers.count() - 1;
      const qsizetype index = all ? latest : Number(static_cast<int>(device->read.value(i)), static_cast<int>(latest));
      device->read[i] = index;
      if (publishers_[i].offers[index].version) offers << publishers_[i].offers[index];
    }
    QList<TagVersion> versions;
    for (const Offer &offer : std::as_const(offers)) versions << *offer.version;

    const TagDecision decision = rules.Decide(device->state, device->file, versions);
    if (decision.result == Result::Nothing) {
      device->acked = device->state;
      return false;
    }
    QList<Offer> counting;
    for (const Offer &offer : std::as_const(offers)) {
      if (std::any_of(decision.versions.begin(), decision.versions.end(), [&offer](const TagVersion &version) { return SameVersion(version, *offer.version); })) counting << offer;
    }
    EXPECT_GE(counting.count(), 1);

    const int choice = all || decision.result == Result::Merge ? 0 : Number(0, 9);
    if (choice >= 8) return false;  // Later.
    if (choice >= 6) {
      device->state = rules.Declined(device->state, decision.versions);
      device->declined = true;
      EXPECT_EQ(Result::Nothing, rules.Decide(device->state, device->file, versions).result);
    }
    else if (decision.result == Result::Conflict) {
      QList<QStringList> values = QList<QStringList>() << device->file;
      for (const TagVersion &version : decision.versions) values << version.value;
      Save(device, values[Number(0, static_cast<int>(values.count()) - 1)], counting);
      TagStamp stamp = decision.stamp;
      stamp.Add(device->last);
      EXPECT_TRUE(stamp == device->state.stamp);
    }
    else {
      QSet<int> changes;
      bool was_old = false;
      for (const Offer &offer : std::as_const(counting)) {
        changes += offer.changes;
        was_old = was_old || offer.version->old.contains(device->file);
      }
      if (decision.result == Result::Successor) {
        // Nothing is lost: the new value was made by someone who knew the one that is here.
        EXPECT_TRUE(device->state.stamp.is_empty() ? was_old : device->file == device->state.known && changes.contains(device->change));
        Remember(device, counting);
        device->saved = decision.value;
      }
      device->state = rules.Applied(device->state, device->file, decision);
      device->file = decision.value;
      device->change = counting.first().change;
      device->changes += changes;
    }
    device->acked = device->state;
    return true;

  }

 private:
  std::mt19937 random_;
  int ids_ = 0;
  int next_change_;
  QList<Device> devices_;
  QList<Publisher> publishers_;
};

}  // namespace

TEST(TagChangeRulesTest, Simulation) {

  bool ok = false;
  const int runs = qEnvironmentVariableIntValue("TAG_CHANGE_RUNS", &ok);
  for (int seed = 0; seed < (ok ? runs : 10000); ++seed) {
    Simulation(static_cast<quint32>(seed)).Run();
    ASSERT_FALSE(HasFailure()) << "seed " << seed;
  }

}
