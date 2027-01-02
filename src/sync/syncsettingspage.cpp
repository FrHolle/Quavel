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

#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include "core/iconloader.h"
#include "settings/settingsdialog.h"
#include "syncfolder.h"
#include "resumesync.h"
#include "tagtable/plaintextmessagebox.h"
#include "titlesyncmodule.h"
#include "playlistsyncmodule.h"
#include "tagsyncmodule.h"
#include "syncsettingspage.h"

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr int kMinPassphraseLength = 10;
}

SyncSettingsPage::SyncSettingsPage(SettingsDialog *dialog, const SharedPtr<ResumeSync> resume_sync, QWidget *parent)
    : SettingsPage(dialog, parent),
      resume_sync_(resume_sync),
      state_label_(new QLabel(this)),
      folder_edit_(new QLineEdit(this)),
      choose_button_(new QPushButton(tr("Choose …"), this)),
      folder_info_label_(new QLabel(this)),
      encrypt_checkbox_(new QCheckBox(tr("Encrypt end-to-end with a passphrase"), this)),
      passphrase_label_(new QLabel(tr("Passphrase:"), this)),
      passphrase_edit_(new QLineEdit(this)),
      repeat_label_(new QLabel(tr("Repeat:"), this)),
      repeat_edit_(new QLineEdit(this)),
      setup_button_(new QPushButton(this)),
      sync_button_(new QPushButton(tr("Sync now"), this)),
      off_button_(new QPushButton(tr("Turn off on this device"), this)),
      ratings_checkbox_(new QCheckBox(tr("Ratings"), this)),
      save_ratings_checkbox_(new QCheckBox(tr("Also save ratings from other devices in the files"), this)),
      playcounts_checkbox_(new QCheckBox(tr("Play counts, skip counts and when a song was last played"), this)),
      playlists_checkbox_(new QCheckBox(tr("Playlists with a star"), this)),
      tags_checkbox_(new QCheckBox(tr("Tag changes"), this)),
      contents_label_(new QLabel(this)),
      contents_button_(new QPushButton(tr("Start syncing"), this)),
      removed_label_(new QLabel(tr("Removed playlists:"), this)),
      removed_combobox_(new QComboBox(this)),
      restore_button_(new QPushButton(tr("Bring back"), this)),
      folder_exists_(false),
      folder_encrypted_(false) {

  setWindowIcon(IconLoader::Load(u"view-refresh"_s, true, 0, 32));
  setWindowTitle(tr("Sync"));

  QVBoxLayout *layout = new QVBoxLayout(this);

  QLabel *intro = new QLabel(tr("Syncs the resume positions of audiobooks, radio plays and podcasts, and if you want the ratings and play counts of your songs, your playlists and tag changes, with your other devices through a folder that a sync program or a NAS share keeps the same everywhere. Quavel only reads and writes files in that folder, it sends nothing anywhere else. The settings are not synced, use their export for that."), this);
  intro->setWordWrap(true);
  layout->addWidget(intro);

  QGroupBox *state_box = new QGroupBox(tr("State"), this);
  QVBoxLayout *state_layout = new QVBoxLayout(state_box);
  state_label_->setWordWrap(true);
  state_label_->setTextFormat(Qt::PlainText);
  state_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  state_layout->addWidget(state_label_);
  QHBoxLayout *state_buttons = new QHBoxLayout;
  state_buttons->addWidget(sync_button_);
  state_buttons->addWidget(off_button_);
  state_buttons->addStretch();
  state_layout->addLayout(state_buttons);
  layout->addWidget(state_box);

  QGroupBox *contents_box = new QGroupBox(tr("What is synced"), this);
  QVBoxLayout *contents_layout = new QVBoxLayout(contents_box);
  QLabel *contents_info = new QLabel(tr("The resume positions are always synced. Without encryption, everyone who can read the sync folder also sees the titles of the songs, the ratings, how often you played them, the playlists and the changed tags with their old values."), this);
  contents_info->setWordWrap(true);
  contents_layout->addWidget(contents_info);
  contents_layout->addWidget(ratings_checkbox_);
  save_ratings_checkbox_->setToolTip(tr("Only turn this on on one computer, otherwise several computers write the same files. Needs \"Save ratings to song tags when possible\" in the collection settings."));
  QHBoxLayout *save_ratings_layout = new QHBoxLayout;
  save_ratings_layout->addSpacing(24);
  save_ratings_layout->addWidget(save_ratings_checkbox_);
  save_ratings_layout->addStretch();
  contents_layout->addLayout(save_ratings_layout);
  contents_layout->addWidget(playcounts_checkbox_);
  playlists_checkbox_->setToolTip(tr("Smart playlists, radio stations and songs of streaming services are not synced."));
  contents_layout->addWidget(playlists_checkbox_);
  tags_checkbox_->setToolTip(tr("Changes made from now on are offered to the other devices. Changes of other devices are only shown, in the menu Tools, and written to your files when you save them in the tag table. No music files and covers are synced."));
  contents_layout->addWidget(tags_checkbox_);
  contents_label_->setWordWrap(true);
  contents_label_->setTextFormat(Qt::PlainText);
  contents_layout->addWidget(contents_label_);
  QHBoxLayout *contents_buttons = new QHBoxLayout;
  contents_buttons->addWidget(contents_button_);
  contents_buttons->addStretch();
  contents_layout->addLayout(contents_buttons);
  QHBoxLayout *removed_layout = new QHBoxLayout;
  removed_layout->addWidget(removed_label_);
  removed_layout->addWidget(removed_combobox_, 1);
  removed_layout->addWidget(restore_button_);
  contents_layout->addLayout(removed_layout);
  layout->addWidget(contents_box);

  QGroupBox *setup_box = new QGroupBox(tr("Set up"), this);
  QFormLayout *form = new QFormLayout(setup_box);
  QHBoxLayout *folder_layout = new QHBoxLayout;
  folder_layout->addWidget(folder_edit_);
  folder_layout->addWidget(choose_button_);
  form->addRow(tr("Sync folder:"), folder_layout);
  folder_info_label_->setWordWrap(true);
  folder_info_label_->setTextFormat(Qt::PlainText);
  form->addRow(QString(), folder_info_label_);
  form->addRow(QString(), encrypt_checkbox_);
  passphrase_edit_->setEchoMode(QLineEdit::Password);
  repeat_edit_->setEchoMode(QLineEdit::Password);
  form->addRow(passphrase_label_, passphrase_edit_);
  form->addRow(repeat_label_, repeat_edit_);
  QLabel *warning = new QLabel(tr("Without the passphrase the encrypted positions can't be read anymore, also not by Quavel. The key is kept in the system keyring of each device."), this);
  warning->setWordWrap(true);
  form->addRow(QString(), warning);
  warning->hide();
  QObject::connect(encrypt_checkbox_, &QCheckBox::toggled, warning, &QWidget::setVisible);
  form->addRow(QString(), setup_button_);
  layout->addWidget(setup_box);
  layout->addStretch();

  QObject::connect(choose_button_, &QPushButton::clicked, this, &SyncSettingsPage::ChooseFolder);
  QObject::connect(folder_edit_, &QLineEdit::textChanged, this, &SyncSettingsPage::FolderChanged);
  QObject::connect(encrypt_checkbox_, &QCheckBox::toggled, this, &SyncSettingsPage::FolderChanged);
  QObject::connect(setup_button_, &QPushButton::clicked, this, &SyncSettingsPage::SetUp);
  QObject::connect(sync_button_, &QPushButton::clicked, &*resume_sync_, &ResumeSync::SyncNow);
  QObject::connect(off_button_, &QPushButton::clicked, this, &SyncSettingsPage::TurnOff);
  QObject::connect(&*resume_sync_, &ResumeSync::StateChanged, this, &SyncSettingsPage::UpdateState);
  QObject::connect(ratings_checkbox_, &QCheckBox::clicked, this, &SyncSettingsPage::ContentsChanged);
  QObject::connect(save_ratings_checkbox_, &QCheckBox::clicked, this, &SyncSettingsPage::ContentsChanged);
  QObject::connect(playcounts_checkbox_, &QCheckBox::clicked, this, &SyncSettingsPage::ContentsChanged);
  QObject::connect(playlists_checkbox_, &QCheckBox::clicked, this, &SyncSettingsPage::ContentsChanged);
  QObject::connect(tags_checkbox_, &QCheckBox::clicked, this, &SyncSettingsPage::ContentsChanged);
  QObject::connect(contents_button_, &QPushButton::clicked, this, &SyncSettingsPage::StartContents);
  QObject::connect(restore_button_, &QPushButton::clicked, this, &SyncSettingsPage::RestorePlaylist);
  QObject::connect(resume_sync_->titles(), &TitleSyncModule::StatusChanged, this, &SyncSettingsPage::UpdateContents);
  if (resume_sync_->playlists()) QObject::connect(resume_sync_->playlists(), &PlaylistSyncModule::StatusChanged, this, &SyncSettingsPage::UpdateContents);
  if (resume_sync_->tags()) QObject::connect(resume_sync_->tags(), &TagSyncModule::ProposalsChanged, this, &SyncSettingsPage::UpdateContents);
  QObject::connect(&*resume_sync_, &ResumeSync::SetupFinished, this, &SyncSettingsPage::SetupFinished);

}

void SyncSettingsPage::Load() {

  folder_edit_->setText(resume_sync_->folder());
  passphrase_edit_->clear();
  repeat_edit_->clear();
  FolderChanged();
  UpdateState();
  Init(this);

}

void SyncSettingsPage::ChooseFolder() {

  const QString folder = QFileDialog::getExistingDirectory(this, tr("Sync folder"), folder_edit_->text());
  if (!folder.isEmpty()) folder_edit_->setText(folder);

}

void SyncSettingsPage::FolderChanged() {

  const QString folder = folder_edit_->text().trimmed();
  folder_exists_ = false;
  folder_encrypted_ = false;
  if (folder.isEmpty()) {
    folder_info_label_->setText(tr("Choose a folder that is synced to your other devices, the subfolder %1 is made in it.").arg(QLatin1String(SyncFolder::kRootName)));
  }
  else if (!QFileInfo(folder).isDir()) {
    folder_info_label_->setText(tr("The folder doesn't exist."));
  }
  else {
    SyncFolder sync_folder(folder);
    QString error;
    if (sync_folder.Exists()) {
      folder_exists_ = true;
      if (sync_folder.Open(&error)) {
        folder_encrypted_ = sync_folder.encryption() == SyncFolder::Encryption::Age;
        folder_info_label_->setText(folder_encrypted_ ? tr("Another device already syncs here, encrypted: enter its passphrase.") : tr("Another device already syncs here, not encrypted."));
      }
      else {
        folder_info_label_->setText(error);
      }
    }
    else {
      folder_info_label_->setText(tr("A new sync folder is set up here."));
    }
  }

  const bool is_current = resume_sync_->state() != ResumeSync::State::Off && folder == resume_sync_->folder();
  const bool needs_passphrase = resume_sync_->state() == ResumeSync::State::NeedsPassphrase && is_current;
  encrypt_checkbox_->setVisible(!folder_exists_);
  const bool ask_passphrase = folder_exists_ ? folder_encrypted_ : encrypt_checkbox_->isChecked();
  passphrase_label_->setVisible(ask_passphrase);
  passphrase_edit_->setVisible(ask_passphrase);
  repeat_label_->setVisible(ask_passphrase && !folder_exists_);
  repeat_edit_->setVisible(ask_passphrase && !folder_exists_);
  setup_button_->setText(needs_passphrase ? tr("Unlock") : (folder_exists_ ? tr("Join this sync folder") : tr("Set up the sync folder")));
  setup_button_->setEnabled(!folder.isEmpty() && QFileInfo(folder).isDir() && (!is_current || needs_passphrase));

}

void SyncSettingsPage::SetUp() {

  const QString folder = folder_edit_->text().trimmed();
  QString passphrase;
  const bool ask_passphrase = folder_exists_ ? folder_encrypted_ : encrypt_checkbox_->isChecked();
  if (ask_passphrase) {
    passphrase = passphrase_edit_->text();
    if (!folder_exists_) {
      if (passphrase.length() < kMinPassphraseLength) {
        QMessageBox::warning(this, tr("Sync"), tr("Choose a passphrase with at least %1 characters, for example a few random words.").arg(kMinPassphraseLength));
        return;
      }
      if (passphrase != repeat_edit_->text()) {
        QMessageBox::warning(this, tr("Sync"), tr("The passphrases are not the same."));
        return;
      }
    }
    else if (passphrase.isEmpty()) {
      QMessageBox::warning(this, tr("Sync"), tr("Enter the passphrase of the sync folder."));
      return;
    }
  }

  setup_button_->setEnabled(false);
  resume_sync_->Setup(folder, passphrase);

}

void SyncSettingsPage::SetupFinished(const bool success, const QString &error) {

  passphrase_edit_->clear();
  repeat_edit_->clear();
  if (!success) {
    PlainTextMessageBox::Warning(this, tr("Sync"), error);
  }
  FolderChanged();
  UpdateState();

}

void SyncSettingsPage::TurnOff() {

  if (QMessageBox::question(this, tr("Sync"), tr("Stop syncing on this device? The sync folder and everything on this device are kept.")) != QMessageBox::Yes) return;
  resume_sync_->Disable();
  FolderChanged();

}

void SyncSettingsPage::UpdateState() {

  const ResumeSync::State state = resume_sync_->state();
  QStringList lines;
  lines << tr("Sync: %1").arg(ResumeSync::StateText(state));
  if (state != ResumeSync::State::Off) {
    lines << tr("Folder: %1").arg(resume_sync_->folder());
    lines << (resume_sync_->encrypted() ? tr("Encrypted end-to-end.") : tr("Not encrypted."));
    if (resume_sync_->last_sync().isValid()) {
      lines << tr("Last synced: %1, %n other device(s).", nullptr, resume_sync_->other_devices()).arg(QLocale().toString(resume_sync_->last_sync(), QLocale::ShortFormat));
    }
  }
  if (state == ResumeSync::State::NeedsPassphrase) {
    lines << tr("The key is not in the keyring of this device: enter the passphrase below and press Unlock.");
  }
  if (resume_sync_->key_not_saved()) {
    lines << tr("There is no secure keyring: the key is only kept until Quavel quits, the passphrase is asked for again at the next start.");
  }
  if (!resume_sync_->last_error().isEmpty()) {
    lines << tr("Error: %1").arg(resume_sync_->last_error());
  }
  state_label_->setText(lines.join(u'\n'));
  sync_button_->setEnabled(state == ResumeSync::State::Idle || state == ResumeSync::State::Error);
  off_button_->setEnabled(state != ResumeSync::State::Off);
  FolderChanged();
  UpdateContents();

}

void SyncSettingsPage::ContentsChanged() {
  resume_sync_->titles()->SetOptions(ratings_checkbox_->isChecked(), playcounts_checkbox_->isChecked(), save_ratings_checkbox_->isChecked());
  if (resume_sync_->playlists()) resume_sync_->playlists()->SetEnabled(playlists_checkbox_->isChecked());
  if (resume_sync_->tags()) resume_sync_->tags()->SetEnabled(tags_checkbox_->isChecked());
  UpdateContents();
}

void SyncSettingsPage::StartContents() {
  resume_sync_->titles()->Confirm();
  if (resume_sync_->playlists()) resume_sync_->playlists()->Confirm();
}

void SyncSettingsPage::RestorePlaylist() {

  const QString list = removed_combobox_->currentData().toString();
  if (!list.isEmpty() && resume_sync_->playlists()) resume_sync_->playlists()->Restore(list);

}

void SyncSettingsPage::UpdateContents() {

  const TitleSyncModule *titles = resume_sync_->titles();
  const bool on = resume_sync_->state() != ResumeSync::State::Off;
  ratings_checkbox_->setChecked(titles->ratings());
  playcounts_checkbox_->setChecked(titles->play_counts());
  save_ratings_checkbox_->setChecked(titles->save_ratings());
  ratings_checkbox_->setEnabled(on);
  playcounts_checkbox_->setEnabled(on);
  save_ratings_checkbox_->setEnabled(on && titles->ratings());

  QStringList lines;
  const TitleSyncModule::Preview &preview = titles->preview();
  const PlaylistSyncModule *playlists = resume_sync_->playlists();
  const PlaylistSyncModule::Preview playlists_preview = playlists ? playlists->preview() : PlaylistSyncModule::Preview();
  playlists_checkbox_->setVisible(playlists);
  playlists_checkbox_->setChecked(playlists && playlists->enabled());
  playlists_checkbox_->setEnabled(on);
  const TagSyncModule *tags = resume_sync_->tags();
  tags_checkbox_->setVisible(tags);
  tags_checkbox_->setChecked(tags && tags->enabled());
  tags_checkbox_->setEnabled(on);
  const bool has_preview = on && (preview.is_valid() || playlists_preview.is_valid());
  if (has_preview) {
    if (preview.ratings) lines << tr("Ratings: %1 from here for the other devices, %2 songs get another rating here.").arg(preview.ratings_out).arg(preview.ratings_in);
    if (preview.plays) lines << tr("Play counts: %1 from here for the other devices, %2 songs get another play count here.").arg(preview.plays_out).arg(preview.plays_in);
    if (playlists_preview.is_valid()) {
      lines << tr("Playlists: %1 from here for the other devices, %2 are new here.").arg(playlists_preview.lists_out).arg(playlists_preview.lists_in);
      if (playlists_preview.missing > 0) lines << tr("%n song(s) in the new playlists are not in the collection here.", nullptr, playlists_preview.missing);
    }
    lines << tr("Nothing is changed or written until you start it.");
  }
  if (on && ((titles->needs_preview() && !preview.is_valid()) || (playlists && playlists->needs_preview() && !playlists_preview.is_valid()))) {
    lines << tr("The collection and the sync folder are being read …");
  }
  if (on && titles->enabled()) {
    if (titles->missing() > 0) lines << tr("%n song(s) of other devices are not in the collection here.", nullptr, titles->missing());
    if (titles->ambiguous() > 0) lines << tr("%n song(s) of other devices fit to more than one song here and are left out.", nullptr, titles->ambiguous());
  }
  if (on && playlists && playlists->enabled()) {
    if (playlists->missing() > 0) lines << tr("%n song(s) in the synced playlists are not in the collection here.", nullptr, playlists->missing());
    if (playlists->not_synced() > 0) lines << tr("%n item(s) of the playlists here, like radio stations, are not synced.", nullptr, playlists->not_synced());
  }
  if (on && tags && tags->enabled()) {
    if (tags->open_count() > 0) lines << tr("%n file(s) with tag changes of other devices to decide, see Tools - Tag changes of other devices.", nullptr, tags->open_count());
    if (tags->waiting() > 0) lines << tr("%n song(s) with changed tags are offered later, the file in the sync folder is full.", nullptr, tags->waiting());
  }
  contents_label_->setText(lines.join(u'\n'));
  contents_label_->setVisible(!lines.isEmpty());
  contents_button_->setVisible(has_preview);

  const QString selected = removed_combobox_->currentData().toString();
  const QList<SyncPlaylists::Removed> removed = on && playlists ? playlists->removed() : QList<SyncPlaylists::Removed>();
  removed_combobox_->clear();
  for (const SyncPlaylists::Removed &list : removed) {
    const QString name = list.name.isEmpty() ? tr("Playlist") : list.name.left(100);
    removed_combobox_->addItem(list.deleted ? tr("%1 (removed on all devices on %2)").arg(name, QLocale().toString(QDateTime::fromMSecsSinceEpoch(list.time_ms).date(), QLocale::ShortFormat)) : tr("%1 (removed only here)").arg(name), list.list);
  }
  removed_combobox_->setCurrentIndex(std::max(0, removed_combobox_->findData(selected)));
  removed_label_->setVisible(!removed.isEmpty());
  removed_combobox_->setVisible(!removed.isEmpty());
  restore_button_->setVisible(!removed.isEmpty());

}
