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

#include <atomic>
#include <utility>

#include <QObject>
#include <QThread>
#include <QTimer>
#include <QEventLoop>
#include <QMutexLocker>
#include <QSettings>
#include <QVariant>
#include <QString>
#include <QStringList>

#include "core/logging.h"
#include "core/settings.h"
#include "credentialsmanager/credentialsmanager.h"
#include "credentialsmanager/credentialsreply.h"
#include "credentialsmanager/credentialsresult.h"
#include "secretsettings.h"

using namespace Qt::Literals::StringLiterals;

namespace {

std::atomic<SecretSettings*> sInstance = nullptr;
std::atomic<bool> sUsed = false;

// Reads and writes the settings file directly, Settings would use the secrets again.
QVariant FileValue(const QString &key) {
  Settings s;
  return static_cast<QSettings&>(s).value(key);
}

void RemoveFileValue(const QString &key) {
  Settings s;
  static_cast<QSettings&>(s).remove(key);
}

}  // namespace

QString SecretSettings::VariantToString(const QVariant &value) {
  if (value.typeId() == QMetaType::QByteArray) return QString::fromUtf8(value.toByteArray());
  return value.toString();
}

const QStringList &SecretSettings::Keys() {

  static const QStringList keys = QStringList()
    << u"NetworkProxy/password"_s
    // OAuthenticator, the token type is not secret.
    << u"Tidal/access_token"_s
    << u"Tidal/refresh_token"_s
    << u"Spotify/access_token"_s
    << u"Spotify/refresh_token"_s
    << u"ListenBrainz/access_token"_s
    << u"ListenBrainz/refresh_token"_s
    << u"OpenTidal/access_token"_s
    << u"OpenTidal/refresh_token"_s
    << u"GeniusLyrics/access_token"_s
    << u"GeniusLyrics/refresh_token"_s
    // Plex, the tokens stay base64 encoded, like the earlier versions saved them.
    << u"Plex/token"_s
    << u"Plex/server_token"_s
    // Qobuz
    << u"Qobuz/user_auth_token"_s
    << u"Qobuz/app_secret"_s
    // Last.fm
    << u"LastFM/session_key"_s
    // ListenBrainz
    << u"ListenBrainz/user_token"_s
    // Custom API client secrets entered in the settings.
    << u"LastFM/client_secret"_s
    << u"ListenBrainz/client_secret"_s
    << u"Spotify/client_secret"_s
    << u"Discogs/client_secret"_s
    << u"OpenTidal/client_secret"_s
    << u"GeniusLyrics/client_secret"_s
  ;

  return keys;

}

bool SecretSettings::IsSecretKey(const QString &key) {
  return Keys().contains(key);
}

QString SecretSettings::CredentialsService(const QString &key) {
  return u"setting_"_s + key.toLower().replace(u'/', u'_');
}

SecretSettings *SecretSettings::Instance() {
  return sInstance.load();
}

bool SecretSettings::Used() {
  return sUsed.load();
}

SecretSettings::SecretSettings(const SharedPtr<CredentialsManager> credentials_manager, QObject *parent)
    : QObject(parent),
      credentials_manager_(credentials_manager),
      loading_(false) {

  setObjectName(QLatin1String(QObject::metaObject()->className()));

}

SecretSettings::~SecretSettings() {

  SecretSettings *instance = this;
  sInstance.compare_exchange_strong(instance, nullptr);

  for (const CredentialsReplyPtr &reply : std::as_const(replies_)) {
    QObject::disconnect(&*reply, nullptr, this, nullptr);
  }

}

QStringList SecretSettings::StoredKeys() {

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  QStringList keys = s.value(QLatin1String(kStoredKeys)).toStringList();
  s.endGroup();

  return keys;

}

void SecretSettings::SetStored(const QString &key, const bool stored) {

  QStringList keys = StoredKeys();
  if (stored == keys.contains(key)) return;
  if (stored) {
    keys << key;
  }
  else {
    keys.removeAll(key);
  }

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  if (keys.isEmpty()) {
    s.remove(QLatin1String(kStoredKeys));
  }
  else {
    s.setValue(QLatin1String(kStoredKeys), keys);
  }
  s.endGroup();

}

void SecretSettings::Load() {

  Q_ASSERT(QThread::currentThread() == thread());

  sInstance.store(this);
  sUsed.store(true);

  QMutexLocker l(&mutex_);
  loading_ = true;
  backend_selection_ = CredentialsManager::BackendSelection();

  // Only the secrets which were stored are read, reading them can show a keyring prompt.
  const QStringList stored_keys = StoredKeys();
  for (const QString &key : stored_keys) {
    if (!IsSecretKey(key)) continue;
    maybe_stored_ << key;
    unread_ << key;
    pending_reads_ << key;
    CredentialsReplyPtr reply = credentials_manager_->ReadPasswordAsync(CredentialsService(key));
    replies_.insert(&*reply, reply);
    QObject::connect(&*reply, &CredentialsReply::Finished, this, [this, key, reply_raw = &*reply]() { ReadFinished(key, reply_raw); });
  }

  // Secrets in the settings file are newer than the stored secrets, they are only written there by older versions, or before Load().
  // The requests run in order, so they are saved after the stored secrets are read.
  const QStringList keys = Keys();
  for (const QString &key : keys) {
    const QVariant settings_value = FileValue(key);
    if (!settings_value.isValid()) continue;
    const QString value = VariantToString(settings_value);
    if (value.isEmpty()) {
      RemoveFileValue(key);
      continue;
    }
    qLog(Debug) << "Moving" << key << "from the settings file to the credentials manager";
    values_.insert(key, value);
    changed_ << key;
    unread_.remove(key);
    l.unlock();
    Save(key, value);
    l.relock();
  }

  if (pending_reads_.isEmpty()) {
    l.unlock();
    FinishLoad();
  }

}

bool SecretSettings::loading() const {

  QMutexLocker l(&mutex_);
  return loading_;

}

void SecretSettings::ReloadSettings() {

  Q_ASSERT(QThread::currentThread() == thread());

  const QString backend_selection = CredentialsManager::BackendSelection();
  QMap<QString, QString> values;
  {
    QMutexLocker l(&mutex_);
    if (backend_selection == backend_selection_) return;
    backend_selection_ = backend_selection;
    values = values_;
  }

  qLog(Debug) << "Saving the secrets of the settings in the credentials backend" << backend_selection;
  for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
    Save(it.key(), it.value());
  }

}

bool SecretSettings::WaitForLoad(const int timeout_msec) {

  if (!loading()) return true;

  QEventLoop loop;
  QTimer timer;
  timer.setSingleShot(true);
  QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
  QObject::connect(this, &SecretSettings::LoadFinished, &loop, &QEventLoop::quit);
  timer.start(timeout_msec);
  if (loading()) loop.exec();

  return !loading();

}

void SecretSettings::FinishLoad() {

  {
    QMutexLocker l(&mutex_);
    if (!loading_ || !pending_reads_.isEmpty()) return;
    loading_ = false;
  }

  Q_EMIT LoadFinished();

}

void SecretSettings::ReadFinished(const QString &key, CredentialsReply *reply) {

  const CredentialsReplyPtr reply_ptr = replies_.take(reply);
  if (!reply_ptr) return;
  QObject::disconnect(reply, nullptr, this, nullptr);
  const CredentialsResult result = reply->result();

  {
    QMutexLocker l(&mutex_);
    pending_reads_.remove(key);
    if (!changed_.contains(key) && result.success() && !result.password.isEmpty()) {
      values_.insert(key, result.password);
      unread_.remove(key);
    }
  }

  // The secret stays listed as stored, another backend is used while the one which stored it is not available, and doesn't have it.
  if (result.status == CredentialsResult::Status::NotFound) {
    qLog(Warning) << "The credentials manager did not find" << key;
  }
  else if (!result.success()) {
    qLog(Error) << "Could not read" << key << "from the credentials manager:" << result.error;
  }

  FinishLoad();

}

bool SecretSettings::Value(const QString &key, QString *value) const {

  QMutexLocker l(&mutex_);
  if (!values_.contains(key)) return false;
  *value = values_.value(key);
  return true;

}

bool SecretSettings::IsUnread(const QString &key) const {

  QMutexLocker l(&mutex_);
  return unread_.contains(key);

}

void SecretSettings::SetValue(const QString &key, const QString &value) {

  if (value.isEmpty()) {
    {
      QMutexLocker l(&mutex_);
      // The settings pages save all values each time, a secret which could not be read is empty there, it's only deleted by Remove().
      if (unread_.contains(key)) return;
    }
    Remove(key);
    return;
  }

  bool stored = false;
  {
    QMutexLocker l(&mutex_);
    changed_ << key;
    unread_.remove(key);
    // The settings pages save all values each time, the secret is only saved again when it changed, or when it could not be stored before.
    stored = values_.contains(key) && values_.value(key) == value && maybe_stored_.contains(key) && !unsaved_.contains(key);
    values_.insert(key, value);
    maybe_stored_ << key;
    if (!stored) unsaved_ << key;
  }

  if (stored) {
    RemoveFileValue(key);
    return;
  }

  if (QThread::currentThread() == thread()) {
    Save(key, value);
  }
  else {
    QMetaObject::invokeMethod(this, [this, key, value]() { Save(key, value); }, Qt::QueuedConnection);
  }

}

void SecretSettings::Remove(const QString &key) {

  {
    QMutexLocker l(&mutex_);
    changed_ << key;
    unread_.remove(key);
    unsaved_.remove(key);
    values_.remove(key);
    if (!maybe_stored_.contains(key)) return;
    maybe_stored_.remove(key);
  }

  if (QThread::currentThread() == thread()) {
    Delete(key);
  }
  else {
    QMetaObject::invokeMethod(this, [this, key]() { Delete(key); }, Qt::QueuedConnection);
  }

}

void SecretSettings::Save(const QString &key, const QString &value) {

  {
    QMutexLocker l(&mutex_);
    maybe_stored_ << key;
    unsaved_ << key;
  }

  CredentialsReplyPtr reply = credentials_manager_->SavePasswordAsync(CredentialsService(key), value);
  replies_.insert(&*reply, reply);
  QObject::connect(&*reply, &CredentialsReply::Finished, this, [this, key, value, reply_raw = &*reply]() { SaveFinished(key, value, reply_raw); });

}

void SecretSettings::SaveFinished(const QString &key, const QString &value, CredentialsReply *reply) {

  const CredentialsReplyPtr reply_ptr = replies_.take(reply);
  if (!reply_ptr) return;
  QObject::disconnect(reply, nullptr, this, nullptr);

  if (reply->success()) {
    {
      QMutexLocker l(&mutex_);
      if (values_.value(key) == value) unsaved_.remove(key);
    }
    SetStored(key, true);
    // The value in the settings file is removed there once it's stored, unless it was changed since.
    if (VariantToString(FileValue(key)) == value) {
      RemoveFileValue(key);
    }
    if (!credentials_manager_->SecureBackend()) {
      qLog(Warning) << "No system keyring is available," << key << "is stored obfuscated in the settings file";
    }
  }
  else {
    // The value is still used until the program exits, and stored again when it's saved the next time.
    // A value moved from the settings file is kept there and moved again on the next start.
    qLog(Error) << "Could not store" << key << "in the credentials manager:" << reply->error();
  }

  Q_EMIT WriteFinished(key, reply->success());

}

void SecretSettings::Delete(const QString &key) {

  CredentialsReplyPtr reply = credentials_manager_->DeletePasswordAsync(CredentialsService(key));
  replies_.insert(&*reply, reply);
  QObject::connect(&*reply, &CredentialsReply::Finished, this, [this, key, reply_raw = &*reply]() { DeleteFinished(key, reply_raw); });

}

void SecretSettings::DeleteFinished(const QString &key, CredentialsReply *reply) {

  const CredentialsReplyPtr reply_ptr = replies_.take(reply);
  if (!reply_ptr) return;
  QObject::disconnect(reply, nullptr, this, nullptr);

  bool stored_again = false;
  {
    QMutexLocker l(&mutex_);
    // A new value can have been saved after the delete was requested.
    stored_again = values_.contains(key);
  }

  if (reply->success()) {
    if (!stored_again) SetStored(key, false);
  }
  else {
    // It's still stored, the next remove tries again.
    qLog(Error) << "Could not delete" << key << "from the credentials manager:" << reply->error();
    QMutexLocker l(&mutex_);
    maybe_stored_ << key;
  }

  Q_EMIT WriteFinished(key, reply->success());

}
