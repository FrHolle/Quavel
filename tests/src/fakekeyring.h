/*
 * Strawberry Music Player
 * Copyright 2026, Jonas Kvinge <jonas@jkvinge.net>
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

#ifndef FAKEKEYRING_H
#define FAKEKEYRING_H

#include <QList>
#include <QMap>
#include <QString>

#include "includes/scoped_ptr.h"
#include "credentialsmanager/credentialsmanager.h"
#include "credentialsmanager/credentialsbackendinterface.h"
#include "credentialsmanager/credentialsresult.h"

// A system keyring, which is not the real one.
struct FakeKeyring {
  QMap<QString, QString> passwords;
  bool fail = false;
  int reads = 0;
};

class FakeKeyringBackend : public CredentialsBackendInterface {
 public:
  explicit FakeKeyringBackend(FakeKeyring *keyring) : keyring_(keyring) {}

  QString name() const override { return QStringLiteral("fake"); }
  void CheckAvailable(const AvailableCallback &available_callback) override { available_callback(true); }
  void ReadPassword(const QString &service, const ResultCallback &callback) override {
    ++keyring_->reads;
    if (keyring_->fail) callback(CredentialsResult::Error(QStringLiteral("Locked.")));
    else callback(keyring_->passwords.contains(service) ? CredentialsResult::Success(keyring_->passwords.value(service)) : CredentialsResult::NotFound());
  }
  void SavePassword(const QString &service, const QString &password, const ResultCallback &callback) override {
    if (!keyring_->fail) keyring_->passwords.insert(service, password);
    callback(keyring_->fail ? CredentialsResult::Error(QStringLiteral("Locked.")) : CredentialsResult::Success());
  }
  void DeletePassword(const QString &service, const ResultCallback &callback) override {
    if (!keyring_->fail) keyring_->passwords.remove(service);
    callback(keyring_->fail ? CredentialsResult::Error(QStringLiteral("Locked.")) : CredentialsResult::Success());
  }

 private:
  FakeKeyring *keyring_;
};

class FakeCredentialsManager : public CredentialsManager {
 public:
  explicit FakeCredentialsManager(FakeKeyring *keyring) : keyring_(keyring) {}

 protected:
  QList<BackendType> AutoBackendTypes() const override { return QList<BackendType>() << BackendType::LibSecret; }
  ScopedPtr<CredentialsBackendInterface> CreateBackend(const BackendType backend_type) override {
    // The settings file is separate from the keyring, since the credentials manager deletes the copy in it after saving a password in the keyring.
    return ScopedPtr<CredentialsBackendInterface>(new FakeKeyringBackend(backend_type == BackendType::Settings ? &settings_file_ : keyring_));
  }

 private:
  FakeKeyring *keyring_;
  FakeKeyring settings_file_;
};

#endif  // FAKEKEYRING_H
