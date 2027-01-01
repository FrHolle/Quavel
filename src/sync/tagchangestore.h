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

#ifndef TAGCHANGESTORE_H
#define TAGCHANGESTORE_H

#include <optional>

#include <QtGlobal>
#include <QHash>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include "synchlc.h"
#include "syncsongs.h"
#include "syncstate.h"
#include "tagchangelist.h"
#include "tagchangerules.h"

// What this device knows about changed tags, in tables of SyncState: the state of every field that was changed on any device, and the names the
// songs have in the change lists. The same as TagChangeStore.kt of the Android app. Only used in the main thread.
class TagChangeStore {
 public:
  TagChangeStore(SyncState *state, SyncSongs *songs, SyncClock *clock);

  struct SongInfo {
    QStringList ids;  // Names of the song in the change lists.
    QStringList keys;   // Keys and files from the changes, in addition to the ones of SyncSongs.
    QStringList files;
    TagChange::Cover cover = TagChange::Cover::Unchanged;  // Changed here.
    SyncTimestamp cover_time;
    TagStamp cover_seen;  // The changed covers of other devices that don't have to be shown anymore.
  };

  // Creates the tables and reads them.
  bool Load(QString *error);

  TagChangeRules rules() const;
  TagFieldState state(const qint64 id, const QString &field) const { return fields_.value(id).value(field); }
  void SetState(const qint64 id, const QString &field, const TagFieldState &state);
  SongInfo info(const qint64 id) const { return infos_.value(id); }
  // The song that is known under one of the names, -1 when there is none.
  qint64 IdFor(const TagChange &change) const;
  // The song has these names from now on. Call it only after the user or the rules decided something for it.
  void AddNames(const qint64 id, const TagChange &change);
  // A change that was made on this device. An old value is missing when it couldn't be read.
  struct Edit {
    QString field;
    std::optional<QStringList> before;
    QStringList after;
  };
  void AddEdits(const qint64 id, const QList<Edit> &edits, const QStringList &keys = QStringList(), const TagChange::Cover cover = TagChange::Cover::Unchanged);
  void SetCoverSeen(const qint64 id, const SyncTimestamp &time);

  // Versions that were taken back after they were written. The device they are from may have removed them from its list already.
  QList<TagVersion> reopened(const qint64 id, const QString &field) const { return reopened_.value(id).value(field); }
  QStringList reopened_fields(const qint64 id) const { return reopened_.value(id).keys(); }
  QList<qint64> reopened_ids() const { return reopened_.keys(); }
  void Reopen(const qint64 id, const QString &field, const QList<TagVersion> &versions);

  // The timestamp for a new change of this device.
  SyncTimestamp Now();

  // What this device offers, the oldest changes when not all fit in a file. waiting is the number of songs that are left out.
  QList<TagChange> OwnChanges(int *waiting = nullptr, const qsizetype max_bytes = kMaxBytes) const;
  // The changes are in the folder.
  void SetWritten(const QList<TagChange> &changes);
  // What this device did with the changes of another one.
  QList<TagAck> Acks(const QString &device_id, const QList<TagChange> &changes) const;
  // Removes own versions that all devices have acknowledged, or at least one and they are old. acks has all devices that take part.
  // Returns whether something was removed.
  bool CleanUp(const QHash<QString, QList<TagAck>> &acks);
  // What is in the folder is still offered by the old device id there, only the rest is a change of the new one.
  void SetDeviceId(const QString &device_id);

 private:
  // A file may have 8 MiB, there is room left for the head and the encryption.
  static constexpr qsizetype kMaxBytes = 7 * 1024 * 1024;

  void SaveInfo(const qint64 id, const SongInfo &info);
  void SaveReopened(const qint64 id, const QString &field, const QList<TagVersion> &versions);

 private:
  Q_DISABLE_COPY(TagChangeStore)
  SyncState *state_;
  SyncSongs *songs_;
  SyncClock *clock_;
  QHash<qint64, QMap<QString, TagFieldState>> fields_;
  QHash<qint64, SongInfo> infos_;
  QHash<qint64, QMap<QString, QList<TagVersion>>> reopened_;
  QHash<QString, qint64> by_name_;
  // The last change of this device, and the last one that is in the folder.
  SyncTimestamp last_;
  SyncTimestamp written_;
};

#endif  // TAGCHANGESTORE_H
