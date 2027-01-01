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

#ifndef SYNCSETTINGSPAGE_H
#define SYNCSETTINGSPAGE_H

#include "includes/shared_ptr.h"
#include "settings/settingspage.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class SettingsDialog;
class ResumeSync;

// Settings > Sync: sets up the sync through a sync folder, and what is synced. Everything acts right away, there's nothing to save.
class SyncSettingsPage : public SettingsPage {
  Q_OBJECT

 public:
  explicit SyncSettingsPage(SettingsDialog *dialog, const SharedPtr<ResumeSync> resume_sync, QWidget *parent = nullptr);

  void Load() override;

 private:
  void Save() override {}

 private Q_SLOTS:
  void ChooseFolder();
  void FolderChanged();
  void SetUp();
  void SetupFinished(const bool success, const QString &error);
  void TurnOff();
  void UpdateState();
  void ContentsChanged();
  void StartContents();
  void UpdateContents();
  void RestorePlaylist();

 private:
  SharedPtr<ResumeSync> resume_sync_;
  QLabel *state_label_;
  QLineEdit *folder_edit_;
  QPushButton *choose_button_;
  QLabel *folder_info_label_;
  QCheckBox *encrypt_checkbox_;
  QLabel *passphrase_label_;
  QLineEdit *passphrase_edit_;
  QLabel *repeat_label_;
  QLineEdit *repeat_edit_;
  QPushButton *setup_button_;
  QPushButton *sync_button_;
  QPushButton *off_button_;
  QCheckBox *ratings_checkbox_;
  QCheckBox *save_ratings_checkbox_;
  QCheckBox *playcounts_checkbox_;
  QCheckBox *playlists_checkbox_;
  QCheckBox *tags_checkbox_;
  QLabel *contents_label_;
  QPushButton *contents_button_;
  QLabel *removed_label_;
  QComboBox *removed_combobox_;
  QPushButton *restore_button_;
  bool folder_exists_;
  bool folder_encrypted_;
};

#endif  // SYNCSETTINGSPAGE_H
