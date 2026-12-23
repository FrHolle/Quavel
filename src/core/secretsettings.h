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

#ifndef SECRETSETTINGS_H
#define SECRETSETTINGS_H

#include <QObject>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QMutex>

#include "includes/shared_ptr.h"
#include "credentialsmanager/credentialsreply.h"

class CredentialsManager;

// Keeps the secrets of the settings, like login tokens, API secrets and the proxy password, in the credentials manager instead of the settings file.
// Settings reads and writes the keys listed in Keys() through the active instance, so the code using the settings doesn't change.
// Each secret is stored as its own password in the credentials manager, the service name is CredentialsService().
// The values are kept in memory, Load() reads the stored secrets when the program starts, before the services read their settings.
// Secrets which are still in the settings file, from an older version or written before Load(), are moved to the credentials manager,
// they are only removed from the settings file once they are stored, so existing logins keep working when storing them fails.
// Without a system keyring the credentials manager stores them obfuscated in the settings file, like the other passwords.
// Value(), SetValue() and Remove() can be called from any thread, the credentials manager is used from the thread of the instance.
class SecretSettings : public QObject {
  Q_OBJECT

 public:
  explicit SecretSettings(const SharedPtr<CredentialsManager> credentials_manager, QObject *parent = nullptr);
  ~SecretSettings() override;

  // The secrets which are stored by the credentials manager are listed in the settings file, so only those are read on the next start.
  // Reading a password can show a keyring prompt, it's not done for secrets which were never stored.
  static constexpr char kSettingsGroup[] = "CredentialsManager";
  static constexpr char kStoredKeys[] = "stored_settings";

  // The settings keys of the secrets, as "group/key".
  static const QStringList &Keys();
  static bool IsSecretKey(const QString &key);
  // The credentials manager service name of a secret.
  static QString CredentialsService(const QString &key);
  // The secret as text, a value in the settings file can also be a byte array.
  static QString VariantToString(const QVariant &value);

  // The active instance, or nullptr when the secrets are kept in the settings file, like in the tests.
  static SecretSettings *Instance();
  // True once an instance was active, afterwards secrets are never written to the settings file, also not after the instance is deleted when exiting.
  static bool Used();

  // Reads the stored secrets and moves the secrets in the settings file to the credentials manager.
  void Load();
  // Runs an event loop until the secrets are read, returns false if they weren't read within the timeout.
  // The values are still used when they're read later.
  bool WaitForLoad(const int timeout_msec);
  bool loading() const;
  // Whether requests to the credentials manager are running, only for the thread of the instance.
  bool busy() const { return !replies_.isEmpty(); }

  // Saves the secrets again when another credentials backend was selected, they are only stored in the previous backend.
  void ReloadSettings();

  // Returns false if the value is not known, Settings then reads the settings file.
  bool Value(const QString &key, QString *value) const;
  // Whether the secret is stored, but its value is not known.
  bool IsUnread(const QString &key) const;
  // Saving an empty value removes the secret, unless the stored secret could not be read, then it's kept until Remove() is called.
  void SetValue(const QString &key, const QString &value);
  void Remove(const QString &key);

 Q_SIGNALS:
  void LoadFinished();
  // For the tests, emitted when the credentials manager finished a save or delete.
  void WriteFinished(const QString &key, const bool success);

 private:
  void ReadFinished(const QString &key, CredentialsReply *reply);
  void Save(const QString &key, const QString &value);
  void SaveFinished(const QString &key, const QString &value, CredentialsReply *reply);
  void Delete(const QString &key);
  void DeleteFinished(const QString &key, CredentialsReply *reply);
  void FinishLoad();
  static QStringList StoredKeys();
  static void SetStored(const QString &key, const bool stored);

 private:
  const SharedPtr<CredentialsManager> credentials_manager_;

  mutable QMutex mutex_;
  // The known values, a removed secret is not in here.
  QMap<QString, QString> values_;
  // Secrets changed since Load() was called, the stored value which is read is older.
  QSet<QString> changed_;
  QSet<QString> pending_reads_;
  // Secrets which may be stored by the credentials manager, a remove only deletes these, so it doesn't show a keyring prompt for nothing.
  QSet<QString> maybe_stored_;
  // Stored secrets whose value is not known, because they were not read yet, or could not be read.
  QSet<QString> unread_;
  // Secrets whose current value is not stored yet, or could not be stored.
  QSet<QString> unsaved_;
  bool loading_;
  // The credentials backend selected when the secrets were read or saved again.
  QString backend_selection_;

  QHash<CredentialsReply*, CredentialsReplyPtr> replies_;
};

#endif  // SECRETSETTINGS_H
