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

#ifndef TAGCHANGELIST_H
#define TAGCHANGELIST_H

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include "songref.h"
#include "synchlc.h"
#include "tagchangerules.h"

// The changed tags of one song in the tags file of a device (docs/sync-tags-format-v1.md).
struct TagChange {
  static constexpr int kMaxIds = 8;

  QStringList ids;  // Names the song in the change lists and the acknowledgements. Several when devices named it independently.
  SongRef song;
  QMap<QString, TagVersion> fields;
  // Only when reading: fields this version doesn't know, and fields that were left out because they are damaged.
  QStringList unsupported;
  QStringList damaged;

  enum class Cover { Unchanged, Set, Removed };
  Cover cover = Cover::Unchanged;
  SyncTimestamp cover_time;
};

// What a device did with the changes of the others, in its own tags-ack file.
struct TagAck {
  struct Field {
    Field() : result(TagAckResult::None) {}
    TagStamp stamp;  // The acknowledgement counts for this version only.
    TagAckResult result;
  };

  QString device_id;  // The device that offers the change.
  QString id;
  QMap<QString, Field> fields;
};

// The content of the two files, for SyncDocument.
namespace TagChangeList {

constexpr int kVersion = 1;
constexpr int kMaxRecords = 5000;
constexpr char kChangesName[] = "tags";
constexpr char kChangesFormat[] = "strawberrytag-sync-tags";
constexpr char kAcksName[] = "tags-ack";
constexpr char kAcksFormat[] = "strawberrytag-sync-tags-ack";

QJsonObject ChangesToJson(const QList<TagChange> &changes);
// device_id is the device of the file. False when the list is refused. A damaged entry is left out and counted in skipped.
bool ChangesFromJson(const QJsonObject &content, const QString &device_id, QList<TagChange> *changes, int *skipped);

QJsonObject AcksToJson(const QList<TagAck> &acks);
bool AcksFromJson(const QJsonObject &content, QList<TagAck> *acks, int *skipped);

}  // namespace TagChangeList

#endif  // TAGCHANGELIST_H
