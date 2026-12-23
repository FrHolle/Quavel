/*
 * Strawberry Music Player
 * Copyright 2024-2025, Jonas Kvinge <jonas@jkvinge.net>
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

#include <QSettings>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QAnyStringView>
#include <QCoreApplication>

#include "core/logging.h"
#include "settings.h"
#include "secretsettings.h"

using namespace Qt::Literals::StringLiterals;

Settings::Settings(QObject *parent)
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    : QSettings(QCoreApplication::organizationName().toLower(), QCoreApplication::applicationName().toLower(), parent),
#else
    : QSettings(parent),
#endif
      secrets_(true) {}

Settings::Settings(const QSettings::Scope scope, QObject *parent)
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    : QSettings(scope, QCoreApplication::organizationName().toLower(), QCoreApplication::applicationName().toLower(), parent),
#else
    : QSettings(scope, parent),
#endif
      secrets_(scope == QSettings::UserScope) {}

Settings::Settings(const QString &filename, const Format format, QObject *parent)
    : QSettings(filename, format, parent),
      secrets_(false) {}

QString Settings::FullKey(QAnyStringView key) const {

  const QString settings_group = group();
  const QString settings_key = key.toString();
  if (settings_group.isEmpty()) return settings_key;
  if (settings_key.isEmpty()) return settings_group;
  return settings_group + u'/' + settings_key;

}

QVariant Settings::value(QAnyStringView key, const QVariant &default_value) const {

  if (secrets_) {
    if (SecretSettings *secret_settings = SecretSettings::Instance()) {
      const QString full_key = FullKey(key);
      QString secret;
      if (SecretSettings::IsSecretKey(full_key) && secret_settings->Value(full_key, &secret)) {
        return secret;
      }
    }
  }

  return QSettings::value(key, default_value);

}

QVariant Settings::value(QAnyStringView key) const {

  return value(key, QVariant());

}

void Settings::setValue(QAnyStringView key, const QVariant &value) {

  if (secrets_ && SecretSettings::Used()) {
    const QString full_key = FullKey(key);
    if (SecretSettings::IsSecretKey(full_key)) {
      const QString secret = SecretSettings::VariantToString(value);
      // Another value from before is replaced, the secret is never written to the settings file.
      // The same value is only there when it could not be stored before, SecretSettings removes it once it's stored.
      if (SecretSettings::VariantToString(QSettings::value(key)) != secret) QSettings::remove(key);
      if (SecretSettings *secret_settings = SecretSettings::Instance()) {
        secret_settings->SetValue(full_key, secret);
      }
      else {
        qLog(Warning) << "Not saving" << full_key << "while exiting";
      }
      return;
    }
  }

  QSettings::setValue(key, value);

}

void Settings::remove(QAnyStringView key) {

  if (secrets_) {
    if (SecretSettings *secret_settings = SecretSettings::Instance()) {
      // Removing a group also removes the secrets in it.
      const QString full_key = FullKey(key);
      const QStringList secret_keys = SecretSettings::Keys();
      for (const QString &secret_key : secret_keys) {
        if (full_key.isEmpty() || secret_key == full_key || secret_key.startsWith(full_key + u'/')) {
          secret_settings->Remove(secret_key);
        }
      }
    }
  }

  QSettings::remove(key);

}

bool Settings::contains(QAnyStringView key) const {

  if (secrets_) {
    if (SecretSettings *secret_settings = SecretSettings::Instance()) {
      const QString full_key = FullKey(key);
      QString secret;
      if (SecretSettings::IsSecretKey(full_key) && secret_settings->Value(full_key, &secret)) {
        return true;
      }
    }
  }

  return QSettings::contains(key);

}

bool Settings::IsUnreadSecret(QAnyStringView key) const {

  if (!secrets_) return false;
  const SecretSettings *secret_settings = SecretSettings::Instance();
  return secret_settings && secret_settings->IsUnread(FullKey(key));

}
