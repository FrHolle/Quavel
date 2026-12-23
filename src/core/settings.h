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

#ifndef SETTINGS_H
#define SETTINGS_H

#include <QSettings>
#include <QString>
#include <QVariant>
#include <QAnyStringView>

// The settings of the program.
// The secrets listed in SecretSettings::Keys(), like login tokens and API secrets, are read from and written to the credentials manager
// through SecretSettings when it's active, instead of the settings file. Settings for another file never do that.
class Settings : public QSettings {
  Q_OBJECT

 public:
  explicit Settings(QObject *parent = nullptr);
  explicit Settings(const QSettings::Scope scope, QObject *parent = nullptr);
  explicit Settings(const QString &filename, const Format format, QObject *parent = nullptr);

  QVariant value(QAnyStringView key, const QVariant &default_value) const;
  QVariant value(QAnyStringView key) const;
  void setValue(QAnyStringView key, const QVariant &value);
  void remove(QAnyStringView key);
  bool contains(QAnyStringView key) const;
  // Whether the key is a stored secret whose value is not known, because the credentials manager could not read it, value() is empty then.
  bool IsUnreadSecret(QAnyStringView key) const;

 private:
  QString FullKey(QAnyStringView key) const;

 private:
  const bool secrets_;
};

#endif  // SETTINGS_H
