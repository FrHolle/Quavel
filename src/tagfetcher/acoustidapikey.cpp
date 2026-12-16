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

#include "config.h"

#include <QObject>
#include <QString>

#include "includes/shared_ptr.h"
#include "core/logging.h"
#include "core/settings.h"
#include "constants/acoustidsettings.h"
#include "credentialsmanager/credentialsmanager.h"
#include "credentialsmanager/credentialsreply.h"
#include "acoustidapikey.h"

QString AcoustidApiKey::PlainTextApiKey() {

  Settings s;
  s.beginGroup(QLatin1String(AcoustidSettings::kSettingsGroup));
  const QString api_key = s.value(AcoustidSettings::kApiKey).toString().trimmed();
  s.endGroup();

  return api_key;

}

CredentialsReplyPtr AcoustidApiKey::Save(const SharedPtr<CredentialsManager> credentials_manager, const QString &api_key) {

  const QString plain_text_api_key = PlainTextApiKey();

  CredentialsReplyPtr credentials_reply = credentials_manager->SavePasswordAsync(QLatin1String(kCredentialsService), api_key);
  // The credentials manager is the receiver, and the connection keeps the reply until it's finished, so the plain text API key is also removed when the caller doesn't keep the reply.
  QObject::connect(&*credentials_reply, &CredentialsReply::Finished, &*credentials_manager, [reply = credentials_reply, plain_text_api_key]() {
    if (!reply->success()) {
      qLog(Error) << "Failed to save the AcoustID API key in the keyring:" << reply->error();
      return;
    }
    // Keep an API key which was written to the settings file since.
    if (PlainTextApiKey() != plain_text_api_key) return;
    Settings s;
    s.beginGroup(QLatin1String(AcoustidSettings::kSettingsGroup));
    s.remove(AcoustidSettings::kApiKey);
    s.endGroup();
  }, Qt::SingleShotConnection);

  return credentials_reply;

}
