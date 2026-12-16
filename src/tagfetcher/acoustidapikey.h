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

#ifndef ACOUSTIDAPIKEY_H
#define ACOUSTIDAPIKEY_H

#include "config.h"

#include <QString>

#include "includes/shared_ptr.h"
#include "credentialsmanager/credentialsreply.h"

class CredentialsManager;

// The custom AcoustID API key is stored with the credentials manager in the system keyring.
namespace AcoustidApiKey {

// The service name of the API key in the credentials manager.
constexpr char kCredentialsService[] = "acoustid_api_key";

// Returns the API key stored in plain text in the settings file by older versions, or by Strawberry, which uses the same settings file.
// It's newer than the API key in the keyring, since it's removed when it was moved there.
QString PlainTextApiKey();

// Saves the API key in the keyring, an empty API key deletes it.
// The plain text API key is only removed from the settings file when this succeeded, also when the caller is gone by then.
CredentialsReplyPtr Save(const SharedPtr<CredentialsManager> credentials_manager, const QString &api_key);

}  // namespace AcoustidApiKey

#endif  // ACOUSTIDAPIKEY_H
