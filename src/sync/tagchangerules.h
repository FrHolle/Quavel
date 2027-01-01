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

#ifndef TAGCHANGERULES_H
#define TAGCHANGERULES_H

#include <optional>

#include <QtGlobal>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include "synchlc.h"

// The rules for tag changes of several devices, for one field of one song (docs/sync-tags-format-v1.md). They don't read or write anything.
// Android has the same rules in TagChangeRules.kt, both are checked with tests/data/sync/tag-rules.json.

// Which changes are in a value: the last one of each device. A value replaces another one only when its stamp contains the other stamp.
// Only timestamps of the same device are compared, so a wrong clock changes nothing.
class TagStamp {
 public:
  static constexpr int kMaxDevices = 64;

  bool is_empty() const { return times_.isEmpty(); }
  qsizetype count() const { return times_.count(); }
  // Invalid when no change of the device is included.
  SyncTimestamp Time(const QString &device_id) const { return times_.value(device_id); }
  QList<SyncTimestamp> Times() const { return times_.values(); }

  // Only moves forward.
  void Add(const SyncTimestamp &time);
  void Add(const TagStamp &other);
  void Remove(const QString &device_id) { times_.remove(device_id); }

  // True also for an equal one.
  bool Contains(const TagStamp &other) const;
  bool operator==(const TagStamp &other) const { return times_ == other.times_; }
  bool operator!=(const TagStamp &other) const { return !(*this == other); }

  QJsonObject ToJson() const;
  // Empty when something in it is damaged.
  static TagStamp FromJson(const QJsonValue &value);

 private:
  QMap<QString, SyncTimestamp> times_;
};

// The values of a field as they are compared and transferred, always a list. An empty list is a field that isn't there.
namespace TagFieldValue {

constexpr int kMaxValues = 64;
constexpr int kMaxBytes = 16 * 1024;
constexpr int kMaxLyricsBytes = 1024 * 1024;

bool IsKnownField(const QString &field);
// Differences that don't count: Unicode form, line ends and spaces around the text. Year and position are reduced to the numbers.
QStringList Normalize(const QString &field, const QStringList &values);
// Whether normalized values can be written to the sync folder or taken from it.
bool IsValid(const QString &field, const QStringList &values);

}  // namespace TagFieldValue

// A value of a field as a device offers it. All values are normalized.
struct TagVersion {
  QString device_id;
  QStringList value;
  // The values it replaced, the original one first. Only for devices that have no stamp for the field yet. Empty when unknown.
  QList<QStringList> old;
  TagStamp stamp;
};

// What this device remembers about a field. It's kept after the change lists are cleaned up, otherwise later changes can't be told apart.
struct TagFieldState {
  TagFieldState() : own(false) {}

  static constexpr int kMaxOld = 8;

  QStringList known;  // The value this program wrote or saw last. Only valid with a stamp.
  QList<QStringList> old;
  TagStamp stamp;            // Empty when the field was never changed on any device.
  QList<TagStamp> declined;  // Versions that were not wanted on this device.
  bool own;                  // This device offers the known value to the others.
};

struct TagDecision {
  TagDecision() : result(Result::Nothing), reason(Reason::None) {}

  enum class Result {
    Nothing,    // Everything is known already.
    Merge,      // The file has the value already, only the stamps are joined.
    Successor,  // Can be taken over, nothing is lost.
    Conflict,   // Only the user can decide.
  };
  enum class Reason {
    None,
    Independent,     // Changed on several devices without knowing of each other.
    ChangedOutside,  // The file has a value that this program didn't write.
    UnknownStart,    // Changed elsewhere from another value than the one here.
    Untrusted,       // The list claims to include a change of this device that was never made.
  };

  Result result;
  Reason reason;               // Only for Conflict.
  QStringList value;           // For Merge and Successor.
  QList<TagVersion> versions;  // The versions that count.
  TagStamp stamp;              // Everything included after applying the decision, or after the user decided for all devices.
};

enum class TagAckResult {
  None,        // Not decided yet.
  Applied,     // The value is here.
  Superseded,  // Replaced by a later one.
  Declined,
};

class TagChangeRules {
 public:
  // own_last is the last timestamp this device made, invalid when it made none.
  TagChangeRules(const QString &own_device_id, const SyncTimestamp &own_last) : own_device_id_(own_device_id), own_last_(own_last) {}

  // file_value is the value that is in the file now.
  TagDecision Decide(const TagFieldState &state, const QStringList &file_value, const QList<TagVersion> &versions) const;

  // After a Merge, or after the value of a Successor was written.
  TagFieldState Applied(const TagFieldState &state, const QStringList &file_value, const TagDecision &decision) const;
  // After the user changed the field here, or decided a conflict for all devices: then seen are the versions of the conflict.
  // old_value is the value that was in the file before, without a value when it couldn't be read.
  TagFieldState Edited(const TagFieldState &state, const std::optional<QStringList> &old_value, const QStringList &new_value, const SyncTimestamp &time, const QList<TagVersion> &seen = QList<TagVersion>()) const;
  // The user doesn't want these versions on this device.
  TagFieldState Declined(const TagFieldState &state, const QList<TagVersion> &versions) const;
  // After saving was undone. before is the state from before saving, after the one from after it, file_value the value that is back in the file.
  // A value of another device is open again. A value of this device may be on others already, so going back is a new change.
  TagFieldState Undone(const TagFieldState &before, const TagFieldState &after, const QStringList &file_value, const SyncTimestamp &time) const;

  TagAckResult Ack(const TagFieldState &state, const TagVersion &version) const;

  // For state.own.
  TagVersion OwnVersion(const TagFieldState &state) const;

 private:
  // The stamp without changes of this device that it never made.
  TagStamp TrustedStamp(const TagStamp &stamp) const;
  static bool IsIncluded(const TagFieldState &state, const TagStamp &stamp, const QStringList &value);
  static bool IsDeclined(const TagFieldState &state, const TagStamp &stamp);
  static void DropIncludedDeclined(TagFieldState *state);
  static QList<QStringList> OldValues(const QList<QStringList> &values, const QStringList &current);

 private:
  QString own_device_id_;
  SyncTimestamp own_last_;
};

#endif  // TAGCHANGERULES_H
