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
#include <memory>

#include <QCoreApplication>
#include <QList>

#include "core/logging.h"
#include "resume/resumerecord.h"
#include "resume/resumestore.h"
#include "resumesyncmodule.h"

namespace {

// After a local commit (pause, stop, leaving a work), so pausing and continuing quickly writes the file once.
constexpr int kSyncDelayMsec = 10000;

class ResumeSyncJob : public SyncJob {
 public:
  explicit ResumeSyncJob(const QList<ResumeRecord> &records) : records_(records) {}

  bool Run(const SyncFolder &folder, const Context &context, QString *error) override {
    devices = folder.ReadOtherDevices(context.device_id, context.identity);
    return RunOnQuit(folder, context, error);
  }

  bool RunOnQuit(const SyncFolder &folder, const Context &context, QString *error) override {
    return folder.WriteOwnDevice(context.device_id, records_, context.identity, context.app, nullptr, error);
  }

  QList<SyncFolder::DeviceRecords> devices;

 private:
  QList<ResumeRecord> records_;
};

}  // namespace

ResumeSyncModule::ResumeSyncModule(const SharedPtr<ResumeStore> store, QObject *parent) : SyncModule(parent), store_(store), clock_(nullptr) {}

void ResumeSyncModule::Init(const SyncServices &services) {

  clock_ = services.clock;
  // The hybrid logical clock replaces the local clock of the store.
  store_->SetClock([this]() { return clock_->Now().ToString(); });
  QObject::connect(&*store_, &ResumeStore::RecordCommitted, this, [this]() { Q_EMIT Changed(kSyncDelayMsec); });

}

SyncTimestamp ResumeSyncModule::LatestTimestamp() const {

  SyncTimestamp latest;
  const QList<ResumeRecord> records = store_->Records();
  for (const ResumeRecord &record : records) {
    const SyncTimestamp t = SyncTimestamp::FromString(record.t);
    if (t.is_valid() && t.ms() <= clock_->WallMs() + SyncClock::kMaxDriftMs && t > latest) latest = t;
  }
  return latest;

}

void ResumeSyncModule::DeviceIdChanged(const QString &device_id) {
  store_->SetDeviceId(device_id);
}

SharedPtr<SyncJob> ResumeSyncModule::CreateJob() {
  return std::make_shared<ResumeSyncJob>(store_->Records());
}

void ResumeSyncModule::Finish(SharedPtr<SyncJob> job, int *other_devices, QStringList *errors) {

  const ResumeSyncJob &resume_job = static_cast<const ResumeSyncJob&>(*job);
  const qint64 now_ms = clock_->WallMs();
  int applied = 0;
  QStringList device_errors;
  for (const SyncFolder::DeviceRecords &device : resume_job.devices) {
    if (!device.error.isEmpty()) {
      device_errors << device.error;
      continue;
    }
    for (const ResumeRecord &record : device.records) {
      if (record.IsDroppable(now_ms, ResumeStore::kGraceDays)) continue;
      if (!clock_->Observe(SyncTimestamp::FromString(record.t))) {
        qLog(Warning) << "Resume sync: the clock of device" << device.device_id << "is more than a day ahead, a position was not taken over";
        continue;
      }
      if (store_->ApplyRemote(record)) ++applied;
    }
  }
  if (applied > 0) {
    qLog(Debug) << "Resume sync: took over" << applied << "resume positions";
    store_->Flush();
  }
  *other_devices = std::max(*other_devices, static_cast<int>(resume_job.devices.count()));
  if (!device_errors.isEmpty()) {
    *errors << QCoreApplication::translate("ResumeSync", "Could not read the positions of %n device(s): %1", nullptr, static_cast<int>(device_errors.count())).arg(device_errors.first());
  }

}
