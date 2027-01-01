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

#ifndef RESUMESYNCMODULE_H
#define RESUMESYNCMODULE_H

#include "includes/shared_ptr.h"
#include "syncmodule.h"

class ResumeStore;

// Syncs the resume positions: resume.json of the sync folder.
class ResumeSyncModule : public SyncModule {
  Q_OBJECT

 public:
  explicit ResumeSyncModule(const SharedPtr<ResumeStore> store, QObject *parent = nullptr);

  void Init(const SyncServices &services) override;
  bool enabled() const override { return true; }
  SyncTimestamp LatestTimestamp() const override;
  void DeviceIdChanged(const QString &device_id) override;
  SharedPtr<SyncJob> CreateJob() override;
  void Finish(SharedPtr<SyncJob> job, int *other_devices, QStringList *errors) override;

 private:
  SharedPtr<ResumeStore> store_;
  SyncClock *clock_;
};

#endif  // RESUMESYNCMODULE_H
