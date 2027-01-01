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

#ifndef SYNCMODULE_H
#define SYNCMODULE_H

#include <QObject>
#include <QByteArray>
#include <QString>
#include <QStringList>

#include "includes/shared_ptr.h"
#include "syncfolder.h"
#include "synchlc.h"

class SyncState;
class SyncSongs;
class SyncSongTracker;

// One sync run of a content. Made in the main thread with a copy of everything it needs, Run() reads and writes the files in a worker thread.
class SyncJob {
 public:
  SyncJob() : profile_copied(false) {}
  virtual ~SyncJob() = default;

  struct Context {
    QString device_id;
    QByteArray identity;  // Empty for a folder without encryption.
    QString app;
  };

  // The folder is opened and its key was checked. Returns false with an error when nothing could be synced.
  virtual bool Run(const SyncFolder &folder, const Context &context, QString *error) = 0;
  // Only writes the own files, when quitting. Runs in the main thread.
  virtual bool RunOnQuit(const SyncFolder &folder, const Context &context, QString *error) = 0;

  // Set by Run() for SyncDocument::WriteResult::Copied: the device gets a new device id.
  bool profile_copied;

 private:
  Q_DISABLE_COPY(SyncJob)
};

// What ResumeSync has for all modules.
struct SyncServices {
  SyncServices() : clock(nullptr), state(nullptr), songs(nullptr), song_tracker(nullptr) {}
  // The clock of this device, the same for all contents. It's set up after all modules returned their LatestTimestamp().
  SyncClock *clock;
  // Only open and up to date for a module that uses them, see SyncModule::uses_songs().
  SyncState *state;
  SyncSongs *songs;
  SyncSongTracker *song_tracker;
};

// A content that is synced through the sync folder, for example the resume positions. ResumeSync runs the modules that are turned on.
// All functions are called in the main thread.
class SyncModule : public QObject {
  Q_OBJECT

 public:
  explicit SyncModule(QObject *parent = nullptr) : QObject(parent) {}

  // Called once before the first sync. The services live as long as the module.
  virtual void Init(const SyncServices &services) = 0;
  virtual bool enabled() const = 0;
  // Whether the content refers to songs (SongRef), or keeps something in SyncState. The module is then only run when the state is open and the
  // whole collection was read, StateOpened() is called before.
  virtual bool uses_songs() const { return false; }
  // For creating the tables of the module, they are there already when the sync was turned off in between. Returns false with an error.
  virtual bool StateOpened(QString *error) { Q_UNUSED(error) return true; }
  // The newest own or observed timestamp the module has saved, the clock continues after it.
  virtual SyncTimestamp LatestTimestamp() const = 0;
  // The device got a new device id, and SyncState starts again with the seq of its files. What it made so far belongs to the old one, which stays in the folder as another device.
  virtual void DeviceIdChanged(const QString &device_id) = 0;

  virtual SharedPtr<SyncJob> CreateJob() = 0;
  // Takes over what a successful job has read. other_devices is raised to the number of devices that were found. Problems with the files of
  // single devices are added to errors, they don't stop the others.
  virtual void Finish(SharedPtr<SyncJob> job, int *other_devices, QStringList *errors) = 0;

 Q_SIGNALS:
  // There is something new to write. ResumeSync waits for the delay, so several changes are written once.
  void Changed(const int delay_msec);
  // enabled() is different now.
  void EnabledChanged();
};

#endif  // SYNCMODULE_H
