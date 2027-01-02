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

#ifndef SERVERSYNCPLAN_H
#define SERVERSYNCPLAN_H

#include <functional>

#include <QtGlobal>
#include <QHash>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include "core/song.h"
#include "resume/resumerecord.h"
#include "resume/workresolver.h"

// The decisions of the sync with the own server, without network and files, so they can be tested.
// The same rules are in the package server.sync of the Android app.
namespace ServerSyncPlan {

// Comment of the bookmarks set by Quavel. The server only knows when a bookmark was saved, so a position sent late would look new without the time it was listened to.
// The same format as on Android: "Quavel 2027-01-02T03:04:05.678Z @123456".
QString BookmarkComment(const qint64 heard_ms, const qint64 position_ms);
bool IsOwnBookmark(const QString &comment);
// When the position was listened to. The time of the server counts when another program changed the position since.
qint64 BookmarkHeard(const QString &comment, const qint64 position_ms, const qint64 changed_ms);

// A position stored on the server.
struct ServerPosition {
  Song song;
  qint64 position_ms = 0;
  qint64 heard_ms = 0;
  bool own = false;
};
using ServerPositionList = QList<ServerPosition>;

struct Positions {
  struct Put {
    ResumeRecord record;
    QString song_id;
  };
  // Records to take over from the server.
  QList<ResumeRecord> take;
  QList<Put> put;
  // Songs whose own position is removed from the server.
  QStringList remove;
  bool is_empty() const { return take.isEmpty() && put.isEmpty() && remove.isEmpty(); }
};

// sent has the time of the last synced position for each work. If it's not older than the local record, the position was removed elsewhere, it isn't created again then.
Positions PlanPositions(const ServerPositionList &server, const QList<ResumeRecord> &records, const QMap<QString, qint64> &sent, const qint64 now_ms, const std::function<WorkInfo(const Song&)> &resolve, const std::function<QString(const ResumeRecord&)> &song_id);

// Applies the own changes from base to mine on the current state, additions and removals of both sides are kept, the own order counts if both sides changed it.
QStringList MergePlaylist(const QStringList &base, const QStringList &mine, const QStringList &theirs);

// Songs in one request, some servers limit the number.
constexpr int kPlaylistPacket = 200;

// Whether replacing the songs of a long playlist was interrupted, so the new ones are there behind the old ones.
bool IsInterruptedReplace(const QStringList &base, const QStringList &mine, const QStringList &current);

// The smallest change that makes target from current.
struct PlaylistChange {
  enum class Type { None, Append, Remove, Replace } type = Type::None;
  // The songs to add, or the whole playlist.
  QStringList song_ids;
  // In descending order, so the remaining ones stay valid when they're removed in parts.
  QList<int> indexes;
};
PlaylistChange ChangePlaylist(const QStringList &current, const QStringList &target);

// Moves (from, to) which reorder current to target, both have the same songs.
QList<QPair<int, int>> MovePlaylist(QStringList current, const QStringList &target);

// Part of the queue for the server, only its own songs.
constexpr int kMaxQueue = 500;
struct Queue {
  QStringList song_ids;
  int index = -1;
  qint64 position_ms = 0;
  qint64 time_ms = 0;
  // Songs which aren't from the server.
  int skipped = 0;
  bool is_valid() const { return index >= 0 && index < song_ids.count(); }
  QString Signature() const;
};
// song_ids has an empty string for everything that isn't from the server, the result is invalid if the current song isn't.
Queue CutQueue(const QStringList &song_ids, const int current, const qint64 position_ms, const qint64 time_ms);
// Recognizes the queue this device has sent, the name of the program is the same on all devices.
QString QueueSignature(const QStringList &song_ids, const QString &current_id, const qint64 position_ms);

// Milliseconds since the epoch, 0 if the time is missing or invalid, without a time zone it's UTC.
qint64 ParseTime(const QString &text);

// Whole stars for servers without half stars, rounded up.
int WholeStars(const float rating);

// A scrobble without an answer can have arrived. Without a time from the server (0) it's taken as counted, one missing play is better than a double one.
bool WasCounted(const qint64 played_ms, const qint64 time_ms);

}  // namespace ServerSyncPlan

#endif  // SERVERSYNCPLAN_H
