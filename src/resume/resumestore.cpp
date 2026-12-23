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

#include "resumestore.h"

#include <algorithm>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QUuid>

#include "core/logging.h"
#include "core/standardpaths.h"
#include "sync/synchlc.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr int kFormatVersion = 1;
// Regular saves while playing are written at most once a minute, commits after a short moment.
constexpr int kSaveDelaySoonMsec = 2000;
constexpr int kSaveDelayLaterMsec = 60000;

bool NewerFirst(const ResumeRecord &a, const ResumeRecord &b) {
  const int compare = ResumeRecord::CompareClock(a.t, b.t);
  if (compare != 0) return compare > 0;
  return a.work < b.work;
}

}  // namespace

ResumeStore::ResumeStore(const QString &filename, QObject *parent)
    : QObject(parent),
      filename_(filename),
      device_id_(NewDeviceId()),
      now_([]() { return QDateTime::currentMSecsSinceEpoch(); }),
      last_clock_ms_(0),
      clock_counter_(0),
      dirty_(false),
      save_timer_(new QTimer(this)) {

  if (filename_.isEmpty()) {
    filename_ = StandardPaths::WritableLocation(StandardPaths::StandardLocation::AppLocalDataLocation) + u"/hoerpositionen.json"_s;
  }

  clock_ = [this]() { return LocalClock(); };

  save_timer_->setSingleShot(true);
  QObject::connect(save_timer_, &QTimer::timeout, this, &ResumeStore::Flush);

}

ResumeStore::~ResumeStore() {
  Flush();
}

QString ResumeStore::LocalClock() {

  // Same format as the hybrid logical clock of the sync, which replaces this clock when it's set up.
  const qint64 now_ms = now_();
  if (now_ms > last_clock_ms_) {
    last_clock_ms_ = now_ms;
    clock_counter_ = 0;
  }
  else {
    ++clock_counter_;
  }
  return QStringLiteral("%1-%2-%3").arg(last_clock_ms_, 13, 10, QChar(u'0')).arg(clock_counter_, 4, 10, QChar(u'0')).arg(device_id_);

}

QString ResumeStore::NewDeviceId() {
  return QUuid::createUuid().toString(QUuid::Id128);
}

void ResumeStore::Load() {

  QFile file(filename_);
  if (!file.exists()) return;
  if (!file.open(QIODevice::ReadOnly)) {
    qLog(Error) << "Could not open" << filename_ << file.errorString();
    return;
  }

  QJsonParseError error;
  const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
  file.close();
  if (error.error != QJsonParseError::NoError || !document.isObject()) {
    qLog(Error) << "Could not read" << filename_ << error.errorString();
    return;
  }

  records_.clear();
  const QJsonArray array = document.object()["records"_L1].toArray();
  for (const QJsonValue &value : array) {
    const ResumeRecord record = ResumeRecord::FromJson(value.toObject());
    if (!record.is_valid()) continue;
    const ResumeRecord existing = records_.value(record.work);
    if (!existing.is_valid() || ResumeRecord::CompareClock(record.t, existing.t) > 0) {
      records_.insert(record.work, record);
    }
    if (!IsClockAhead(record)) last_clock_ms_ = std::max(last_clock_ms_, ResumeRecord::ClockMilliseconds(record.t));
  }

  previous_.clear();
  const QJsonArray previous_array = document.object()["previous"_L1].toArray();
  for (const QJsonValue &value : previous_array) {
    const ResumeRecord record = ResumeRecord::FromJson(value.toObject());
    if (record.is_valid()) previous_.insert(record.work, record);
  }

  Prune();
  Q_EMIT Changed();

}

void ResumeStore::Flush() {

  save_timer_->stop();
  if (!dirty_) return;

  QJsonArray array;
  QList<ResumeRecord> records = records_.values();
  std::sort(records.begin(), records.end(), NewerFirst);
  for (const ResumeRecord &record : std::as_const(records)) {
    array.append(record.ToJson());
  }
  QJsonObject object;
  object["version"_L1] = kFormatVersion;
  object["records"_L1] = array;
  if (!previous_.isEmpty()) {
    QJsonArray previous_array;
    for (const ResumeRecord &record : std::as_const(previous_)) {
      previous_array.append(record.ToJson());
    }
    object["previous"_L1] = previous_array;
  }

  QDir().mkpath(QFileInfo(filename_).absolutePath());
  QSaveFile file(filename_);
  if (!file.open(QIODevice::WriteOnly)) {
    qLog(Error) << "Could not write" << filename_ << file.errorString();
    return;
  }
  file.write(QJsonDocument(object).toJson(QJsonDocument::Compact));
  if (!file.commit()) {
    qLog(Error) << "Could not write" << filename_ << file.errorString();
    return;
  }
  dirty_ = false;

}

QList<ResumeRecord> ResumeStore::Visible() const {

  const qint64 now_ms = now_();
  QList<ResumeRecord> records = records_.values();
  std::sort(records.begin(), records.end(), NewerFirst);
  QList<ResumeRecord> visible;
  QSet<QString> works;
  QSet<QString> alts;
  for (const ResumeRecord &record : std::as_const(records)) {
    // A newer record of the same work with the other key replaces this one, also when it's finished.
    const bool replaced = alts.contains(record.work) || (!record.work_alt.isEmpty() && works.contains(record.work_alt));
    works << record.work;
    if (!record.work_alt.isEmpty()) alts << record.work_alt;
    if (!replaced && !record.IsExpired(now_ms)) visible << record;
  }
  return visible;

}

ResumeRecord ResumeStore::Find(const QString &work, const QString &work_alt) const {

  ResumeRecord found;
  for (const ResumeRecord &record : records_) {
    if (record.IsSameWork(work, work_alt) && (!found.is_valid() || NewerFirst(record, found))) found = record;
  }
  return found;

}

ResumeRecord ResumeStore::SetLocal(ResumeRecord record, const bool commit) {

  if (record.work.isEmpty()) return record;
  if (record.state.isEmpty()) record.state = QLatin1String(ResumeRecord::kStateInProgress);
  record.t = clock_();
  records_.insert(record.work, record);
  if (!record.is_in_progress()) previous_.remove(record.work);
  dirty_ = true;
  if (commit) Prune();
  ScheduleSave(commit);
  Q_EMIT Changed();
  if (commit) Q_EMIT RecordCommitted(record);
  return record;

}

void ResumeStore::SetPrevious(const ResumeRecord &record) {

  if (!record.is_valid()) return;
  previous_.insert(record.work, record);
  dirty_ = true;
  ScheduleSave(true);
  Q_EMIT Changed();

}

bool ResumeStore::IsClockAhead(const ResumeRecord &record) const {
  return ResumeRecord::ClockMilliseconds(record.t) > now_() + SyncClock::kMaxDriftMs;
}

bool ResumeStore::ApplyRemote(const ResumeRecord &record) {

  if (!record.is_valid() || IsClockAhead(record)) return false;
  const ResumeRecord existing = records_.value(record.work);
  if (existing.is_valid() && !IsClockAhead(existing) && ResumeRecord::CompareClock(record.t, existing.t) <= 0) return false;
  records_.insert(record.work, record);
  dirty_ = true;
  ScheduleSave(true);
  Q_EMIT Changed();
  return true;

}

void ResumeStore::Prune() {

  const qint64 now_ms = now_();
  bool changed = false;

  for (auto it = records_.begin(); it != records_.end();) {
    if (it.value().IsDroppable(now_ms, kGraceDays)) {
      it = records_.erase(it);
      changed = true;
    }
    else {
      ++it;
    }
  }

  QList<ResumeRecord> open;
  for (const ResumeRecord &record : std::as_const(records_)) {
    if (record.is_in_progress() && !record.pinned) open << record;
  }
  if (open.count() > kMaxOpenRecords) {
    std::sort(open.begin(), open.end(), NewerFirst);
    for (qsizetype i = kMaxOpenRecords; i < open.count(); ++i) {
      records_.remove(open[i].work);
    }
    changed = true;
  }

  for (auto it = previous_.begin(); it != previous_.end();) {
    if (records_.value(it.key()).is_in_progress()) {
      ++it;
    }
    else {
      it = previous_.erase(it);
      changed = true;
    }
  }

  if (changed) {
    dirty_ = true;
    ScheduleSave(true);
  }

}

void ResumeStore::ScheduleSave(const bool soon) {

  const int delay = soon ? kSaveDelaySoonMsec : kSaveDelayLaterMsec;
  if (save_timer_->isActive() && save_timer_->remainingTime() <= delay) return;
  save_timer_->start(delay);

}
