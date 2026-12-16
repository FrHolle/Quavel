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

#ifndef ACOUSTIDSETTINGSPAGE_H
#define ACOUSTIDSETTINGSPAGE_H

#include "config.h"

#include <QString>

#include "includes/shared_ptr.h"
#include "credentialsmanager/credentialsreply.h"
#include "settings/settingspage.h"

class QShowEvent;
class SettingsDialog;
class CredentialsManager;
class Ui_AcoustidSettingsPage;

class AcoustidSettingsPage : public SettingsPage {
  Q_OBJECT

 public:
  explicit AcoustidSettingsPage(SettingsDialog *dialog, const SharedPtr<CredentialsManager> credentials_manager, QWidget *parent = nullptr);
  ~AcoustidSettingsPage() override;

  void Load() override;
  void Save() override;
  bool IsChanged() const override;

 protected:
  void showEvent(QShowEvent *e) override;

 private Q_SLOTS:
  void ApiKeyRead();
  void ApiKeySaved();

 private:
  void LoadApiKey();
  void SaveApiKey(const QString &api_key);
  bool BackendChanged() const;
  void UpdateToolTip();

  Ui_AcoustidSettingsPage *ui_;
  const SharedPtr<CredentialsManager> credentials_manager_;
  CredentialsReplyPtr read_reply_;
  CredentialsReplyPtr save_reply_;
  bool api_key_requested_;  // The API key was loaded, or is being read, it's only loaded when the page is shown, since reading it can show a keyring password prompt.
  QString loaded_api_key_;  // The API key which was read, or written last.
  QString loaded_backend_;  // The credentials backend it was read from or written to, see CredentialsManager::BackendSelection().
  bool save_failed_;  // Writing the API key failed, it's written again on the next save.
};

#endif  // ACOUSTIDSETTINGSPAGE_H
