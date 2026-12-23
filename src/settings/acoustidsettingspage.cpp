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

#include <QString>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QShowEvent>

#include "includes/shared_ptr.h"

#include "settingsdialog.h"
#include "acoustidsettingspage.h"
#include "ui_acoustidsettingspage.h"
#include "core/iconloader.h"
#include "core/logging.h"
#include "core/settings.h"
#include "constants/acoustidsettings.h"
#include "credentialsmanager/credentialsmanager.h"
#include "credentialsmanager/credentialsresult.h"
#include "tagfetcher/acoustidapikey.h"
#include "tagtable/plaintextmessagebox.h"
#include "tagfetcher/acoustidclient.h"

using namespace Qt::Literals::StringLiterals;

AcoustidSettingsPage::AcoustidSettingsPage(SettingsDialog *dialog, const SharedPtr<CredentialsManager> credentials_manager, QWidget *parent)
    : SettingsPage(dialog, parent),
      ui_(new Ui_AcoustidSettingsPage),
      credentials_manager_(credentials_manager),
      api_key_requested_(false),
      save_failed_(false) {

  ui_->setupUi(this);
  setWindowIcon(IconLoader::Load(u"edit-find"_s, true, 0, 32));

  QObject::connect(ui_->checkbox_use_custom_api_key, &QCheckBox::toggled, ui_->api_key, &QLineEdit::setEnabled);
  QObject::connect(ui_->checkbox_use_custom_api_key, &QCheckBox::toggled, ui_->label_api_key, &QLabel::setEnabled);

}

AcoustidSettingsPage::~AcoustidSettingsPage() { delete ui_; }

void AcoustidSettingsPage::Load() {

  if (AcoustidClient::HasCompiledApiKey()) {
    Settings s;
    s.beginGroup(QLatin1String(AcoustidSettings::kSettingsGroup));
    const bool use_custom_api_key = s.value(AcoustidSettings::kUseCustomApiKey, false).toBool();
    s.endGroup();
    ui_->checkbox_use_custom_api_key->setVisible(true);
    ui_->checkbox_use_custom_api_key->setChecked(use_custom_api_key);
    ui_->api_key->setEnabled(use_custom_api_key);
    ui_->label_api_key->setEnabled(use_custom_api_key);
  }
  else {
    ui_->checkbox_use_custom_api_key->setVisible(false);
    ui_->api_key->setEnabled(true);
    ui_->label_api_key->setEnabled(true);
  }

  // An API key which is still being read or written, or which failed to be written, is kept.
  if (!read_reply_ && !save_reply_ && !save_failed_) {
    api_key_requested_ = false;
    loaded_api_key_.clear();
  }
  ui_->api_key->setText(loaded_api_key_);
  if (isVisible()) LoadApiKey();

  Init(ui_->layout_acoustidsettingspage->parentWidget());

}

void AcoustidSettingsPage::showEvent(QShowEvent *e) {

  LoadApiKey();
  SettingsPage::showEvent(e);

}

void AcoustidSettingsPage::LoadApiKey() {

  if (api_key_requested_) return;
  api_key_requested_ = true;

  loaded_backend_ = CredentialsManager::BackendSelection();
  ui_->api_key->setPlaceholderText(QString());

  // Older versions stored the API key in plain text in the settings file, it's moved to the keyring.
  const QString plain_text_api_key = AcoustidApiKey::PlainTextApiKey();
  if (!plain_text_api_key.isEmpty()) {
    loaded_api_key_ = plain_text_api_key;
    ui_->api_key->setText(plain_text_api_key);
    AcoustidApiKey::Save(credentials_manager_, plain_text_api_key);
    return;
  }

  read_reply_ = credentials_manager_->ReadPasswordAsync(QLatin1String(AcoustidApiKey::kCredentialsService));
  QObject::connect(&*read_reply_, &CredentialsReply::Finished, this, &AcoustidSettingsPage::ApiKeyRead);

}

void AcoustidSettingsPage::ApiKeyRead() {

  if (!read_reply_ || sender() != &*read_reply_) return;

  const CredentialsResult result = read_reply_->result();
  read_reply_.reset();

  if (!result.success()) {
    if (result.status == CredentialsResult::Status::Error) {
      qLog(Error) << "Failed to read the AcoustID API key from the keyring:" << result.error;
      ui_->api_key->setPlaceholderText(tr("The API key could not be read from the keyring"));
    }
    return;
  }

  // Don't overwrite an API key the user entered while it was being read.
  if (!ui_->api_key->text().isEmpty()) return;

  loaded_api_key_ = result.password;
  ui_->api_key->setText(loaded_api_key_);
  UpdateToolTip();

}

void AcoustidSettingsPage::SaveApiKey(const QString &api_key) {

  // A pending read would finish with the old API key.
  if (read_reply_) {
    QObject::disconnect(&*read_reply_, nullptr, this, nullptr);
    read_reply_.reset();
  }
  if (save_reply_) {
    QObject::disconnect(&*save_reply_, nullptr, this, nullptr);
  }

  api_key_requested_ = true;
  save_failed_ = false;
  loaded_api_key_ = api_key;
  loaded_backend_ = CredentialsManager::BackendSelection();
  ui_->api_key->setPlaceholderText(QString());
  save_reply_ = AcoustidApiKey::Save(credentials_manager_, api_key);
  QObject::connect(&*save_reply_, &CredentialsReply::Finished, this, &AcoustidSettingsPage::ApiKeySaved);

}

void AcoustidSettingsPage::ApiKeySaved() {

  if (!save_reply_ || sender() != &*save_reply_) return;

  const CredentialsResult result = save_reply_->result();
  save_reply_.reset();

  if (!result.success()) {
    save_failed_ = true;
    PlainTextMessageBox::Warning(this, tr("Failed to save API key"), tr("The AcoustID API key could not be saved in the keyring: %1").arg(result.error));
    return;
  }

  UpdateToolTip();

}

void AcoustidSettingsPage::UpdateToolTip() {

  ui_->api_key->setToolTip(credentials_manager_->SecureBackend() ? tr("The API key is stored in the system keyring.") : tr("No system keyring is used, the API key is stored obfuscated in the settings file, not securely."));

}

bool AcoustidSettingsPage::BackendChanged() const {

  // The API key is saved again when another credentials backend was selected since it was loaded, the behavior settings are saved before this.
  return api_key_requested_ && !loaded_api_key_.isEmpty() && loaded_backend_ != CredentialsManager::BackendSelection();

}

bool AcoustidSettingsPage::IsChanged() const { return save_failed_ || BackendChanged(); }

void AcoustidSettingsPage::Save() {

  Settings s;
  s.beginGroup(QLatin1String(AcoustidSettings::kSettingsGroup));
  s.setValue(AcoustidSettings::kUseCustomApiKey, ui_->checkbox_use_custom_api_key->isChecked());
  s.endGroup();

  const QString api_key = ui_->api_key->text().trimmed();
  if (api_key != loaded_api_key_ || save_failed_ || BackendChanged()) {
    SaveApiKey(api_key);
  }

}
