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

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

#include <QCryptographicHash>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QMap>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimeZone>

#include "constants/timeconstants.h"
#include "core/song.h"
#include "resume/resumerecord.h"
#include "resume/workresolver.h"
#include "serversyncplan.h"

using namespace Qt::Literals::StringLiterals;

namespace ServerSyncPlan {

namespace {

constexpr char kCommentPrefix[] = "Quavel ";
// Device of the clock of records taken from the server, so the local record wins when the times are equal.
constexpr char kServerDevice[] = "00000000000000000000000000000000";
constexpr qint64 kSamePositionMsec = 1500;
constexpr qint64 kSameTimeMsec = 2000;

struct Mark {
  ServerPosition position;
  WorkInfo info;
  qint64 heard_ms = 0;
};

ResumeRecord Taken(const Mark &mark, const ResumeRecord &existing) {

  ResumeRecord record = existing;
  if (!record.is_valid()) {
    record = ResumeRecord();
    record.work = mark.info.work;
    record.work_alt = mark.info.work_alt;
    record.kind = mark.info.kind;
  }
  record.track = mark.info.track;
  record.track_alt = mark.info.track_alt;
  record.pos_ms = qBound(0LL, mark.position.position_ms, ResumeRecord::kMaxPositionMs);
  record.track_dur_ms = mark.position.song.length_nanosec() > 0 ? mark.position.song.length_nanosec() / kNsecPerMsec : 0;
  record.state = QLatin1String(ResumeRecord::kStateInProgress);
  record.t = QStringLiteral("%1-0000-%2").arg(mark.heard_ms, 13, 10, QLatin1Char('0')).arg(QLatin1String(kServerDevice));
  return record;

}

const Mark *Newest(const QList<Mark> &marks) {

  const Mark *newest = nullptr;
  for (const Mark &mark : marks) {
    if (!newest || mark.heard_ms > newest->heard_ms) newest = &mark;
  }
  return newest;

}

// The same song can be in a playlist more than once, so it's identified by its occurrence too.
using Entry = QPair<QString, int>;

QList<Entry> Entries(const QStringList &song_ids) {

  QHash<QString, int> counts;
  QList<Entry> entries;
  entries.reserve(song_ids.count());
  for (const QString &song_id : song_ids) {
    entries << Entry(song_id, ++counts[song_id]);
  }
  return entries;

}

QList<Entry> Common(const QList<Entry> &entries, const QSet<Entry> &other) {

  QList<Entry> common;
  for (const Entry &entry : entries) {
    if (other.contains(entry)) common << entry;
  }
  return common;

}

}  // namespace

QString BookmarkComment(const qint64 heard_ms, const qint64 position_ms) {
  return QLatin1String(kCommentPrefix) + QDateTime::fromMSecsSinceEpoch(heard_ms).toUTC().toString(Qt::ISODateWithMs) + " @"_L1 + QString::number(position_ms);
}

bool IsOwnBookmark(const QString &comment) {
  return comment.startsWith(QLatin1String(kCommentPrefix));
}

qint64 BookmarkHeard(const QString &comment, const qint64 position_ms, const qint64 changed_ms) {

  static const QRegularExpression regex(u"^Quavel (\\S+) @(\\d{1,13})$"_s);
  const QRegularExpressionMatch match = regex.match(comment);
  if (!match.hasMatch() || match.captured(2).toLongLong() != position_ms) return changed_ms;
  const QDateTime heard = QDateTime::fromString(match.captured(1), Qt::ISODateWithMs);
  return heard.isValid() ? heard.toMSecsSinceEpoch() : changed_ms;

}

Positions PlanPositions(const ServerPositionList &server, const QList<ResumeRecord> &records, const QMap<QString, qint64> &sent, const qint64 now_ms, const std::function<WorkInfo(const Song&)> &resolve, const std::function<QString(const ResumeRecord&)> &song_id) {

  QList<Mark> marks;
  for (const ServerPosition &position : server) {
    const WorkInfo info = resolve(position.song);
    if (!info.is_valid()) continue;
    qint64 heard_ms = qMax(0LL, position.heard_ms);
    if (heard_ms > now_ms) {
      // The clock of the server is wrong. It's taken over once, but doesn't win against what is heard here later.
      heard_ms = qMin(now_ms, sent.value(info.work, sent.value(info.work_alt, now_ms)));
    }
    marks << Mark{position, info, heard_ms};
  }

  QList<ResumeRecord> sorted_records = records;
  std::sort(sorted_records.begin(), sorted_records.end(), [](const ResumeRecord &a, const ResumeRecord &b) { return ResumeRecord::CompareClock(a.t, b.t) > 0; });

  Positions plan;
  QList<ResumeRecord> done;
  for (const ResumeRecord &record : std::as_const(sorted_records)) {
    if (!record.is_valid()) continue;
    // The same work stored with the other key, the newer record counts.
    if (std::any_of(done.cbegin(), done.cend(), [&record](const ResumeRecord &other) { return other.IsSameWork(record.work, record.work_alt); })) continue;
    done << record;

    QList<Mark> own;
    for (qsizetype i = marks.count() - 1; i >= 0; --i) {
      if (record.IsSameWork(marks[i].info.work, marks[i].info.work_alt)) own.prepend(marks.takeAt(i));
    }
    const Mark *newest = Newest(own);
    const qint64 heard_ms = ResumeRecord::ClockMilliseconds(record.t);

    if (newest && newest->heard_ms > heard_ms) {
      const bool same = record.is_in_progress() && record.IsTrack(newest->info.track, newest->info.track_alt) && qAbs(record.pos_ms - newest->position.position_ms) < kSamePositionMsec;
      if (!same) plan.take << Taken(*newest, record);
      continue;
    }

    if (!record.is_in_progress()) {
      for (const Mark &mark : std::as_const(own)) {
        if (mark.position.own) plan.remove << mark.position.song.song_id();
      }
      continue;
    }

    if ((newest && newest->heard_ms == heard_ms) || record.IsExpired(now_ms) || heard_ms <= sent.value(record.work)) continue;

    QString id;
    for (const Mark &mark : std::as_const(own)) {
      if (record.IsTrack(mark.info.track, mark.info.track_alt)) id = mark.position.song.song_id();
    }
    if (id.isEmpty()) id = song_id(record);
    if (id.isEmpty()) continue;

    plan.put << Positions::Put{record, id};
    for (const Mark &mark : std::as_const(own)) {
      if (mark.position.own && mark.position.song.song_id() != id) plan.remove << mark.position.song.song_id();
    }
  }

  while (!marks.isEmpty()) {
    const WorkInfo first = marks.first().info;
    QList<Mark> own;
    for (qsizetype i = marks.count() - 1; i >= 0; --i) {
      if (marks[i].info.work == first.work || (!first.work_alt.isEmpty() && marks[i].info.work_alt == first.work_alt)) own.prepend(marks.takeAt(i));
    }
    const ResumeRecord record = Taken(*Newest(own), ResumeRecord());
    if (!record.IsExpired(now_ms)) plan.take << record;
  }

  return plan;

}

QStringList MergePlaylist(const QStringList &base, const QStringList &mine, const QStringList &theirs) {

  if (theirs == base) return mine;
  if (mine == base || mine == theirs) return theirs;

  const QList<Entry> b = Entries(base);
  const QList<Entry> m = Entries(mine);
  const QList<Entry> t = Entries(theirs);
  const QSet<Entry> in_base(b.cbegin(), b.cend());
  const QSet<Entry> in_mine(m.cbegin(), m.cend());
  const QSet<Entry> in_theirs(t.cbegin(), t.cend());

  const bool moved = Common(m, in_base) != Common(b, in_mine);
  const QList<Entry> &order = moved ? m : t;
  const QList<Entry> &other = moved ? t : m;
  const QSet<Entry> &in_other = moved ? in_theirs : in_mine;

  // What the other side removed is dropped, what it added is inserted after the song it follows there.
  QList<Entry> result;
  for (const Entry &entry : order) {
    if (in_other.contains(entry) || !in_base.contains(entry)) result << entry;
  }
  QSet<Entry> present(result.cbegin(), result.cend());
  for (qsizetype i = 0; i < other.count(); ++i) {
    const Entry &entry = other[i];
    if (in_base.contains(entry) || present.contains(entry)) continue;
    qsizetype position = 0;
    for (qsizetype before = i - 1; before >= 0; --before) {
      if (present.contains(other[before])) {
        position = result.indexOf(other[before]) + 1;
        break;
      }
    }
    result.insert(position, entry);
    present.insert(entry);
  }

  QStringList song_ids;
  song_ids.reserve(result.count());
  for (const Entry &entry : std::as_const(result)) song_ids << entry.first;
  return song_ids;

}

bool IsInterruptedReplace(const QStringList &base, const QStringList &mine, const QStringList &current) {

  if (mine.count() <= kPlaylistPacket || base.isEmpty()) return false;
  // Not everything was added yet.
  if (current.count() >= base.count() + kPlaylistPacket && current.count() <= base.count() + mine.count() && current.first(base.count()) == base && mine.first(current.count() - base.count()) == current.sliced(base.count())) return true;
  // Everything was added, but the old songs weren't all removed.
  const qsizetype left = current.count() - mine.count();
  return left > 0 && left <= base.count() && current.sliced(left) == mine && base.first(left) == current.first(left);

}

PlaylistChange ChangePlaylist(const QStringList &current, const QStringList &target) {

  PlaylistChange change;
  if (current == target) return change;

  if (target.count() > current.count() && target.first(current.count()) == current) {
    change.type = PlaylistChange::Type::Append;
    change.song_ids = target.sliced(current.count());
    return change;
  }

  qsizetype next = 0;
  for (qsizetype i = 0; i < current.count(); ++i) {
    if (next < target.count() && current[i] == target[next]) ++next;
    else change.indexes.prepend(static_cast<int>(i));
  }
  if (next == target.count()) {
    change.type = PlaylistChange::Type::Remove;
    return change;
  }

  change.type = PlaylistChange::Type::Replace;
  change.indexes.clear();
  change.song_ids = target;
  return change;

}

QList<QPair<int, int>> MovePlaylist(QStringList current, const QStringList &target) {

  QList<QPair<int, int>> moves;
  if (current.count() != target.count()) return moves;

  const int count = static_cast<int>(target.count());
  for (int i = 0; i < count; ++i) {
    if (current[i] == target[i]) continue;
    // A song which was moved down is moved in one step, instead of moving up everything after it.
    int to = -1;
    if (i + 1 < count && current[i + 1] == target[i]) {
      int last = i + 1;
      while (last + 1 < count && current[last + 1] == target[last]) ++last;
      if (target[last] == current[i]) to = last;
    }
    if (to >= 0) {
      moves << qMakePair(i, to);
      current.move(i, to);
      continue;
    }
    const int from = static_cast<int>(current.indexOf(target[i], i + 1));
    if (from < 0) return QList<QPair<int, int>>();
    moves << qMakePair(from, i);
    current.move(from, i);
  }
  return moves;

}

QString Queue::Signature() const {
  return is_valid() ? QueueSignature(song_ids, song_ids[index], position_ms) : QString();
}

Queue CutQueue(const QStringList &song_ids, const int current, const qint64 position_ms, const qint64 time_ms) {

  Queue queue;
  if (current < 0 || current >= song_ids.count() || song_ids[current].isEmpty()) return queue;

  QStringList known;
  int index = 0;
  for (qsizetype i = 0; i < song_ids.count(); ++i) {
    if (i == current) index = static_cast<int>(known.count());
    if (!song_ids[i].isEmpty()) known << song_ids[i];
  }
  const int count = static_cast<int>(known.count());
  const int from = qBound(0, index - kMaxQueue / 2, qMax(0, count - kMaxQueue));
  queue.song_ids = known.mid(from, kMaxQueue);
  queue.index = index - from;
  queue.position_ms = qMax(0LL, position_ms);
  queue.time_ms = time_ms;
  queue.skipped = static_cast<int>(song_ids.count()) - count;
  return queue;

}

QString QueueSignature(const QStringList &song_ids, const QString &current_id, const qint64 position_ms) {
  return QString::fromLatin1(QCryptographicHash::hash((song_ids + QStringList{current_id, QString::number(position_ms / 1000)}).join(u'\n').toUtf8(), QCryptographicHash::Sha256).first(12).toHex());
}

qint64 ParseTime(const QString &text) {

  QDateTime time = QDateTime::fromString(text, Qt::ISODateWithMs);
  if (!time.isValid()) return 0;
  if (time.timeSpec() == Qt::LocalTime) time.setTimeZone(QTimeZone::utc());
  return qMax(0LL, time.toMSecsSinceEpoch());

}

int WholeStars(const float rating) {
  return rating <= 0.0F ? 0 : qBound(1, static_cast<int>(std::ceil(static_cast<double>(std::lround(rating * 10.0F)) / 2.0)), 5);
}

bool WasCounted(const qint64 played_ms, const qint64 time_ms) {
  return played_ms <= 0 || played_ms >= time_ms - kSameTimeMsec;
}

}  // namespace ServerSyncPlan
