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

#ifndef RESUMESYNC_H
#define RESUMESYNC_H

#include <QObject>
#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QPair>
#include <QString>

#include "includes/shared_ptr.h"
#include "includes/scoped_ptr.h"
#include "syncfolder.h"
#include "synchlc.h"

class QTimer;
class QFileSystemWatcher;
class ResumeStore;
class CredentialsManager;
class SyncJob;
class SyncModule;
class TitleSyncModule;
class LocalPlaylists;
class PlaylistSyncModule;
class TagSyncModule;
class TaggerClient;
class SyncState;
class SyncSongs;
class SyncSongTracker;
class CollectionBackend;

// Runs the sync through a sync folder (SyncFolder) that another program keeps the same on all devices: the folder, its key, the clock of this
// device, and when to sync. What is synced is in the modules (SyncModule). The resume positions are the first one and always there.
// Off until it's set up in the settings. Optionally end-to-end encrypted with a passphrase, the key is kept in the system keyring.
class ResumeSync : public QObject {
  Q_OBJECT

 public:
  explicit ResumeSync(const SharedPtr<ResumeStore> store, const SharedPtr<CredentialsManager> credentials_manager, const SharedPtr<CollectionBackend> collection_backend, QObject *parent = nullptr);
  ~ResumeSync() override;

  static constexpr char kSettingsGroup[] = "ResumeSync";
  static constexpr char kEnabled[] = "enabled";
  static constexpr char kFolder[] = "folder";
  static constexpr char kCredentialsService[] = "strawberrytagsync";

  enum class State {
    Off,
    NeedsPassphrase,
    Idle,
    Syncing,
    Error
  };

  // Adds a content, before Init(). The module is deleted with this object.
  void AddModule(SyncModule *module);
  // Call after the resume store is loaded and has its device id.
  void Init();

  TitleSyncModule *titles() const { return titles_; }
  // Syncs these playlists too, before Init(). They are deleted with this object.
  PlaylistSyncModule *SetPlaylists(LocalPlaylists *playlists);
  // nullptr without SetPlaylists().
  PlaylistSyncModule *playlists() const { return playlists_; }
  // Syncs the tag changes that are made with this tagger too, before Init().
  TagSyncModule *SetTagger(const SharedPtr<TaggerClient> tagger_client);
  // nullptr without SetTagger().
  TagSyncModule *tags() const { return tags_; }

  State state() const { return state_; }
  QString folder() const { return folder_; }
  bool encrypted() const { return encrypted_; }
  QString last_error() const { return last_error_; }
  QDateTime last_sync() const { return last_sync_; }
  int other_devices() const { return other_devices_; }
  // Whether the key is only kept until Strawberrytag quits, because there's no secure system keyring.
  bool key_not_saved() const { return key_not_saved_; }

  // Sets up syncing with folder: joins an existing sync folder, or sets up a new one there. A new folder is encrypted when passphrase isn't
  // empty, an encrypted folder needs its passphrase. Finishes with SetupFinished.
  void Setup(const QString &folder, const QString &passphrase);
  // Enters the passphrase of an encrypted folder again, when the key isn't in the keyring.
  void Unlock(const QString &passphrase);
  // Stops syncing on this device and forgets the key. The sync folder and the positions on this device are kept.
  void Disable();

  static QString StateText(const State state);

  // Whether the opened folder may be read and written with the identity: an encrypted folder only with its key, and a folder set up with
  // encryption here is never written unencrypted, also when its manifest now says so.
  static bool CheckFolderKey(const SyncFolder &folder, const QByteArray &identity, QString *error);

 public Q_SLOTS:
  void SyncNow();

 Q_SIGNALS:
  void StateChanged();
  void SetupFinished(const bool success, const QString &error);

 private Q_SLOTS:
  void ScheduleSync(const int delay_msec);
  void WriteOnQuit();

 private:
  struct Result {
    bool success = false;
    QString error;
  };

  // The modules that are turned on, with their jobs for one run.
  using Jobs = QList<QPair<SyncModule*, SharedPtr<SyncJob>>>;

  struct SetupResult {
    bool success = false;
    QString error;
    bool encrypted = false;
    QByteArray identity;
  };

  Jobs CreateJobs() const;
  // Opens the state and follows the collection while a module needs it.
  void UpdateSongs();
  static Result RunSync(const QString &folder, const QString &device_id, const QByteArray &identity, const QString &app, const Jobs &jobs);
  static SetupResult RunSetup(const QString &folder, const QString &passphrase);
  void SyncFinished(const Result &result, const Jobs &jobs);
  void ChangeDeviceId();
  void ApplySetup(const QString &folder, const SetupResult &result);
  void LoadKey();
  void SaveKey();
  void SetState(const State state, const QString &error = QString());
  void UpdateWatcher();
  static QString AppName();

 private:
  SharedPtr<ResumeStore> store_;
  SharedPtr<CredentialsManager> credentials_manager_;
  ScopedPtr<SyncState> state_db_;
  ScopedPtr<SyncSongs> songs_;
  SyncSongTracker *song_tracker_;
  QString songs_error_;
  QList<SyncModule*> modules_;
  TitleSyncModule *titles_;
  SharedPtr<CollectionBackend> collection_backend_;
  PlaylistSyncModule *playlists_;
  TagSyncModule *tags_;
  SyncClock clock_;
  QTimer *sync_timer_;
  QTimer *periodic_timer_;
  QFileSystemWatcher *watcher_;
  bool initialized_;
  bool enabled_;
  QString folder_;
  bool encrypted_;
  QByteArray identity_;
  State state_;
  QString last_error_;
  QDateTime last_sync_;
  int other_devices_;
  bool running_;
  bool pending_;
  bool key_not_saved_;
};

#endif  // RESUMESYNC_H
