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

#include "version.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QTimer>
#include <QtConcurrentRun>

#include "core/logging.h"
#include "core/settings.h"
#include "credentialsmanager/credentialsmanager.h"
#include "resume/resumestore.h"
#include "syncage.h"
#include "resumesync.h"

using namespace Qt::Literals::StringLiterals;

namespace {

// After a local commit (pause, stop, leaving a work), so pausing and continuing quickly writes the file once.
constexpr int kSyncDelayMsec = 10000;
// After the sync client changed the folder.
constexpr int kFolderChangedDelayMsec = 3000;
// Regular check for changes of the other devices, in case the folder watcher misses them (network shares).
constexpr int kPeriodicMsec = 5 * 60 * 1000;

}  // namespace

ResumeSync::ResumeSync(const SharedPtr<ResumeStore> store, const SharedPtr<CredentialsManager> credentials_manager, QObject *parent)
    : QObject(parent),
      store_(store),
      credentials_manager_(credentials_manager),
      clock_(QString()),
      sync_timer_(new QTimer(this)),
      periodic_timer_(new QTimer(this)),
      watcher_(new QFileSystemWatcher(this)),
      initialized_(false),
      enabled_(false),
      encrypted_(false),
      state_(State::Off),
      other_devices_(0),
      running_(false),
      pending_(false),
      key_not_saved_(false) {

  sync_timer_->setSingleShot(true);
  QObject::connect(sync_timer_, &QTimer::timeout, this, &ResumeSync::SyncNow);
  periodic_timer_->setInterval(kPeriodicMsec);
  QObject::connect(periodic_timer_, &QTimer::timeout, this, &ResumeSync::SyncNow);
  QObject::connect(watcher_, &QFileSystemWatcher::directoryChanged, this, [this]() {
    if (!sync_timer_->isActive() || sync_timer_->remainingTime() > kFolderChangedDelayMsec) sync_timer_->start(kFolderChangedDelayMsec);
  });
  QObject::connect(watcher_, &QFileSystemWatcher::fileChanged, this, [this]() {
    if (!sync_timer_->isActive() || sync_timer_->remainingTime() > kFolderChangedDelayMsec) sync_timer_->start(kFolderChangedDelayMsec);
  });

}

ResumeSync::~ResumeSync() = default;

QString ResumeSync::AppName() {
  return u"strawberrytag-desktop/"_s + QLatin1String(STRAWBERRY_VERSION_DISPLAY);
}

QString ResumeSync::StateText(const State state) {

  switch (state) {
    case State::Off:
      return tr("Off");
    case State::NeedsPassphrase:
      return tr("Waiting for the passphrase");
    case State::Idle:
      return tr("On");
    case State::Syncing:
      return tr("Syncing …");
    case State::Error:
      return tr("Error");
  }
  return QString();

}

void ResumeSync::Init() {

  if (initialized_) return;
  initialized_ = true;

  // The hybrid logical clock replaces the local clock of the store, it continues after the newest position the store has.
  clock_ = SyncClock(store_->device_id());
  for (const ResumeRecord &record : store_->Records()) {
    const SyncTimestamp t = SyncTimestamp::FromString(record.t);
    if (t.is_valid() && t.ms() <= clock_.WallMs() + SyncClock::kMaxDriftMs) clock_.Restore(SyncTimestamp(t.ms(), t.counter(), clock_.device_id()));
  }
  store_->SetClock([this]() { return clock_.Now().ToString(); });

  QObject::connect(&*store_, &ResumeStore::RecordCommitted, this, &ResumeSync::ScheduleSync);
  QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &ResumeSync::WriteOnQuit);

  Settings s;
  s.beginGroup(kSettingsGroup);
  enabled_ = s.value(kEnabled, false).toBool();
  folder_ = s.value(kFolder).toString();
  s.endGroup();

  if (!enabled_ || folder_.isEmpty()) {
    SetState(State::Off);
    return;
  }

  SyncFolder folder(folder_);
  QString error;
  if (!folder.Open(&error)) {
    SetState(State::Error, error);
    return;
  }
  encrypted_ = folder.encryption() == SyncFolder::Encryption::Age;
  periodic_timer_->start();
  UpdateWatcher();
  if (encrypted_) {
    LoadKey();
  }
  else {
    SyncNow();
  }

}

void ResumeSync::SetState(const State state, const QString &error) {

  state_ = state;
  if (state == State::Error) {
    last_error_ = error;
    if (!error.isEmpty()) qLog(Error) << "Resume sync:" << error;
  }
  else if (state != State::Syncing) {
    last_error_ = error;
  }
  Q_EMIT StateChanged();

}

void ResumeSync::UpdateWatcher() {

  if (!watcher_->directories().isEmpty()) watcher_->removePaths(watcher_->directories());
  if (!watcher_->files().isEmpty()) watcher_->removePaths(watcher_->files());
  if (!enabled_ || folder_.isEmpty()) return;

  const QString devices = SyncFolder(folder_).root() + u"/devices"_s;
  QStringList paths;
  if (QFileInfo::exists(devices)) paths << devices;
  const QStringList names = QDir(devices).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
  for (const QString &name : names) {
    if (name != store_->device_id() && SyncClock::IsValidDeviceId(name)) paths << devices + u'/' + name;
  }
  if (!paths.isEmpty()) watcher_->addPaths(paths);

}

void ResumeSync::ScheduleSync() {

  if (!enabled_ || state_ == State::NeedsPassphrase) return;
  if (!sync_timer_->isActive() || sync_timer_->remainingTime() > kSyncDelayMsec) sync_timer_->start(kSyncDelayMsec);

}

void ResumeSync::SyncNow() {

  if (!enabled_ || folder_.isEmpty()) return;
  if (encrypted_ && identity_.isEmpty()) {
    SetState(State::NeedsPassphrase);
    return;
  }
  if (running_) {
    pending_ = true;
    return;
  }
  sync_timer_->stop();
  running_ = true;
  SetState(State::Syncing);

  const QString folder = folder_;
  const QString device_id = store_->device_id();
  const QList<ResumeRecord> records = store_->Records();
  const QByteArray identity = identity_;
  const QString app = AppName();

  QFutureWatcher<Result> *future_watcher = new QFutureWatcher<Result>(this);
  QObject::connect(future_watcher, &QFutureWatcher<Result>::finished, this, [this, future_watcher]() {
    const Result result = future_watcher->result();
    future_watcher->deleteLater();
    SyncFinished(result);
  });
  future_watcher->setFuture(QtConcurrent::run(&ResumeSync::RunSync, folder, device_id, records, identity, app));

}

bool ResumeSync::CheckFolderKey(const SyncFolder &folder, const QByteArray &identity, QString *error) {

  if (folder.encryption() == SyncFolder::Encryption::Age && !folder.IsKeyOfFolder(identity)) {
    if (error) *error = QCoreApplication::translate("ResumeSync", "The saved key doesn't belong to the sync folder anymore. Enter the passphrase again.");
    return false;
  }
  // Someone who can change the files in the folder could otherwise turn the encryption off, and the resume positions would be written readable.
  if (folder.encryption() != SyncFolder::Encryption::Age && !identity.isEmpty()) {
    if (error) *error = QCoreApplication::translate("ResumeSync", "The sync folder was set up with encryption, but is now unencrypted. Nothing is synced, set up syncing again if this was intended.");
    return false;
  }

  return true;

}

ResumeSync::Result ResumeSync::RunSync(const QString &folder_path, const QString &device_id, const QList<ResumeRecord> &records, const QByteArray &identity, const QString &app) {

  Result result;
  SyncFolder folder(folder_path);
  if (!folder.Open(&result.error) || !CheckFolderKey(folder, identity, &result.error)) return result;
  result.devices = folder.ReadOtherDevices(device_id, identity);
  bool changed = false;
  if (!folder.WriteOwnDevice(device_id, records, identity, app, &changed, &result.error)) return result;
  result.success = true;
  return result;

}

void ResumeSync::SyncFinished(const Result &result) {

  running_ = false;

  if (!enabled_) {
    SetState(State::Off);
    return;
  }

  if (!result.success) {
    SetState(State::Error, result.error);
  }
  else {
    const qint64 now_ms = clock_.WallMs();
    int applied = 0;
    QStringList device_errors;
    for (const SyncFolder::DeviceRecords &device : result.devices) {
      if (!device.error.isEmpty()) {
        device_errors << device.error;
        continue;
      }
      for (const ResumeRecord &record : device.records) {
        if (record.IsDroppable(now_ms, ResumeStore::kGraceDays)) continue;
        if (!clock_.Observe(SyncTimestamp::FromString(record.t))) {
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
    other_devices_ = static_cast<int>(result.devices.count());
    last_sync_ = QDateTime::currentDateTime();
    if (device_errors.isEmpty()) {
      SetState(State::Idle);
    }
    else {
      SetState(State::Error, tr("Could not read the positions of %n device(s): %1", nullptr, static_cast<int>(device_errors.count())).arg(device_errors.first()));
    }
    UpdateWatcher();
  }

  if (pending_) {
    pending_ = false;
    ScheduleSync();
  }

}

void ResumeSync::WriteOnQuit() {

  if (!enabled_ || folder_.isEmpty() || (encrypted_ && identity_.isEmpty())) return;
  SyncFolder folder(folder_);
  QString error;
  bool changed = false;
  if (!folder.Open(&error) || !CheckFolderKey(folder, identity_, &error) || !folder.WriteOwnDevice(store_->device_id(), store_->Records(), identity_, AppName(), &changed, &error)) {
    qLog(Error) << "Resume sync:" << error;
  }

}

void ResumeSync::Setup(const QString &folder_path, const QString &passphrase) {

  if (running_) {
    Q_EMIT SetupFinished(false, tr("A sync is running, try again in a moment."));
    return;
  }
  running_ = true;
  SetState(State::Syncing);
  QFutureWatcher<SetupResult> *future_watcher = new QFutureWatcher<SetupResult>(this);
  QObject::connect(future_watcher, &QFutureWatcher<SetupResult>::finished, this, [this, future_watcher, folder_path]() {
    const SetupResult result = future_watcher->result();
    future_watcher->deleteLater();
    running_ = false;
    ApplySetup(folder_path, result);
  });
  future_watcher->setFuture(QtConcurrent::run(&ResumeSync::RunSetup, folder_path, passphrase));

}

void ResumeSync::Unlock(const QString &passphrase) {
  Setup(folder_, passphrase);
}

ResumeSync::SetupResult ResumeSync::RunSetup(const QString &folder_path, const QString &passphrase) {

  SetupResult result;
  if (folder_path.isEmpty() || !QFileInfo(folder_path).isDir()) {
    result.error = QCoreApplication::translate("ResumeSync", "The folder %1 doesn't exist.").arg(folder_path);
    return result;
  }
  SyncFolder folder(folder_path);
  if (folder.Exists()) {
    if (!folder.Open(&result.error)) return result;
    result.encrypted = folder.encryption() == SyncFolder::Encryption::Age;
    if (result.encrypted && !folder.Unlock(passphrase, &result.identity, &result.error)) return result;
  }
  else {
    if (!folder.Create(passphrase, &result.identity, &result.error)) return result;
    result.encrypted = !passphrase.isEmpty();
  }
  result.success = true;
  return result;

}

void ResumeSync::ApplySetup(const QString &folder_path, const SetupResult &result) {

  if (!result.success) {
    SetState(enabled_ ? (encrypted_ && identity_.isEmpty() ? State::NeedsPassphrase : State::Idle) : State::Off, enabled_ ? last_error_ : QString());
    Q_EMIT SetupFinished(false, result.error);
    return;
  }

  enabled_ = true;
  folder_ = folder_path;
  encrypted_ = result.encrypted;
  identity_ = result.identity;

  Settings s;
  s.beginGroup(kSettingsGroup);
  s.setValue(kEnabled, true);
  s.setValue(kFolder, folder_);
  s.endGroup();

  if (encrypted_) SaveKey();
  periodic_timer_->start();
  UpdateWatcher();
  Q_EMIT SetupFinished(true, QString());
  SyncNow();

}

void ResumeSync::Disable() {

  enabled_ = false;
  identity_.clear();
  encrypted_ = false;
  key_not_saved_ = false;
  sync_timer_->stop();
  periodic_timer_->stop();
  UpdateWatcher();

  Settings s;
  s.beginGroup(kSettingsGroup);
  s.setValue(kEnabled, false);
  s.endGroup();

  if (credentials_manager_) {
    CredentialsReplyPtr reply = credentials_manager_->DeletePasswordAsync(QLatin1String(kCredentialsService));
    QObject::connect(&*reply, &CredentialsReply::Finished, this, [reply]() {
      if (!reply->success()) qLog(Error) << "Resume sync: could not delete the key from the keyring:" << reply->error();
    });
  }
  SetState(State::Off);

}

void ResumeSync::LoadKey() {

  if (!credentials_manager_) {
    SetState(State::NeedsPassphrase);
    return;
  }
  CredentialsReplyPtr reply = credentials_manager_->ReadPasswordAsync(QLatin1String(kCredentialsService));
  QObject::connect(&*reply, &CredentialsReply::Finished, this, [this, reply]() {
    if (!enabled_) return;
    const QByteArray identity = reply->success() ? SyncAge::DecodeIdentity(reply->password()) : QByteArray();
    if (identity.isEmpty()) {
      SetState(State::NeedsPassphrase);
      return;
    }
    identity_ = identity;
    SyncNow();
  });

}

void ResumeSync::SaveKey() {

  key_not_saved_ = false;
  if (!credentials_manager_) {
    key_not_saved_ = true;
    return;
  }
  CredentialsReplyPtr reply = credentials_manager_->SavePasswordAsync(QLatin1String(kCredentialsService), SyncAge::EncodeIdentity(identity_));
  QObject::connect(&*reply, &CredentialsReply::Finished, this, [this, reply]() {
    // Without a secure keyring the key would only be obfuscated in the settings file: it's kept in memory until quitting instead.
    if (!reply->success() || !credentials_manager_->SecureBackend()) {
      key_not_saved_ = true;
      if (reply->success()) {
        CredentialsReplyPtr delete_reply = credentials_manager_->DeletePasswordAsync(QLatin1String(kCredentialsService));
        QObject::connect(&*delete_reply, &CredentialsReply::Finished, this, [delete_reply]() {});
      }
      Q_EMIT StateChanged();
    }
  });

}
