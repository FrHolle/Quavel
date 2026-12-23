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

#include "spokenworkssettingspage.h"

#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include "constants/spokenworkssettings.h"
#include "core/iconloader.h"
#include "core/settings.h"
#include "settings/settingsdialog.h"
#include "utilities/strutils.h"
#include "resumerecord.h"
#include "workkey.h"
#include "workresolver.h"

using namespace Qt::Literals::StringLiterals;
using namespace SpokenWorksSettings;

namespace {

QSpinBox *CreateExpiry(QWidget *parent) {

  QSpinBox *spinbox = new QSpinBox(parent);
  spinbox->setRange(0, 3650);
  spinbox->setSpecialValueText(QCoreApplication::translate("SpokenWorksSettingsPage", "Never"));
  spinbox->setSuffix(QCoreApplication::translate("SpokenWorksSettingsPage", " days"));
  return spinbox;

}

}  // namespace

SpokenWorksSettingsPage::SpokenWorksSettingsPage(SettingsDialog *dialog, QWidget *parent)
    : SettingsPage(dialog, parent),
      enabled_(new QCheckBox(tr("Remember the position of audiobooks, radio plays and podcasts"), this)),
      ask_(new QCheckBox(tr("Ask before continuing, continue after 5 seconds without an answer"), this)),
      music_normal_speed_(new QCheckBox(tr("Play songs in audiobooks at normal speed"), this)),
      genres_(new QPlainTextEdit(this)),
      folders_(CreateTable(tr("Folder"), this)),
      albums_(CreateTable(tr("Album"), this)),
      add_folder_(new QPushButton(tr("Add folder..."), this)),
      remove_folder_(new QPushButton(tr("Remove"), this)),
      remove_album_(new QPushButton(tr("Remove"), this)),
      expiry_audiobook_(CreateExpiry(this)),
      expiry_drama_(CreateExpiry(this)),
      expiry_podcast_(CreateExpiry(this)) {

  setWindowIcon(IconLoader::Load(u"library-music"_s, true, 0, 32));
  setWindowTitle(tr("Spoken word"));

  QVBoxLayout *layout = new QVBoxLayout(this);

  QGroupBox *playback_box = new QGroupBox(tr("Playback"), this);
  QVBoxLayout *playback_layout = new QVBoxLayout(playback_box);
  playback_layout->addWidget(enabled_);
  playback_layout->addWidget(ask_);
  playback_layout->addWidget(music_normal_speed_);
  layout->addWidget(playback_box);

  QGroupBox *genres_box = new QGroupBox(tr("Genres"), this);
  QVBoxLayout *genres_layout = new QVBoxLayout(genres_box);
  QLabel *genres_label = new QLabel(tr("An album is an audiobook or radio play when songs with one of these genres make up more than half of its playing time. The other songs of the album belong to it. One genre per line, parts of a genre match too."), this);
  genres_label->setWordWrap(true);
  genres_layout->addWidget(genres_label);
  genres_->setMaximumHeight(140);
  genres_layout->addWidget(genres_);
  QPushButton *reset_genres = new QPushButton(tr("Restore the default genres"), this);
  QHBoxLayout *genres_buttons = new QHBoxLayout;
  genres_buttons->addWidget(reset_genres);
  genres_buttons->addStretch();
  genres_layout->addLayout(genres_buttons);
  layout->addWidget(genres_box);

  QGroupBox *folders_box = new QGroupBox(tr("Folders"), this);
  QVBoxLayout *folders_layout = new QVBoxLayout(folders_box);
  QLabel *folders_label = new QLabel(tr("Everything in these folders and their subfolders is treated as set here, whatever the genre is."), this);
  folders_label->setWordWrap(true);
  folders_layout->addWidget(folders_label);
  folders_layout->addWidget(folders_);
  QHBoxLayout *folders_buttons = new QHBoxLayout;
  folders_buttons->addWidget(add_folder_);
  folders_buttons->addWidget(remove_folder_);
  folders_buttons->addStretch();
  folders_layout->addLayout(folders_buttons);
  layout->addWidget(folders_box);

  QGroupBox *albums_box = new QGroupBox(tr("Albums"), this);
  QVBoxLayout *albums_layout = new QVBoxLayout(albums_box);
  QLabel *albums_label = new QLabel(tr("Albums you marked with \"Treat album as\" in the menu of the collection or a playlist. They come before the folders and genres."), this);
  albums_label->setWordWrap(true);
  albums_layout->addWidget(albums_label);
  albums_layout->addWidget(albums_);
  QHBoxLayout *albums_buttons = new QHBoxLayout;
  albums_buttons->addWidget(remove_album_);
  albums_buttons->addStretch();
  albums_layout->addLayout(albums_buttons);
  layout->addWidget(albums_box);

  QGroupBox *expiry_box = new QGroupBox(tr("Remove a position that wasn't used for"), this);
  QFormLayout *expiry_layout = new QFormLayout(expiry_box);
  expiry_layout->addRow(tr("Audiobooks:"), expiry_audiobook_);
  expiry_layout->addRow(tr("Radio plays:"), expiry_drama_);
  expiry_layout->addRow(tr("Podcasts:"), expiry_podcast_);
  layout->addWidget(expiry_box);
  layout->addStretch();

  QObject::connect(enabled_, &QCheckBox::toggled, ask_, &QWidget::setEnabled);
  QObject::connect(reset_genres, &QPushButton::clicked, this, [this]() { genres_->setPlainText(WorkKey::DefaultGenres().join(u'\n')); });
  QObject::connect(add_folder_, &QPushButton::clicked, this, &SpokenWorksSettingsPage::AddFolder);
  QObject::connect(remove_folder_, &QPushButton::clicked, this, [this]() { RemoveSelected(folders_); set_changed(); });
  QObject::connect(remove_album_, &QPushButton::clicked, this, [this]() { RemoveSelected(albums_); set_changed(); });

}

QTableWidget *SpokenWorksSettingsPage::CreateTable(const QString &title, QWidget *parent) {

  QTableWidget *table = new QTableWidget(0, 2, parent);
  table->setHorizontalHeaderLabels(QStringList() << title << tr("Treat as"));
  table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  table->verticalHeader()->hide();
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setMinimumHeight(110);
  table->setMaximumHeight(160);
  return table;

}

QStringList SpokenWorksSettingsPage::GenresFromText(const QString &text) {

  QStringList genres;
  QStringList normalized;
  const QStringList lines = text.split(u'\n');
  for (const QString &line : lines) {
    const QString genre = line.simplified();
    const QString key = WorkKey::NormalizeKeyPart(genre);
    if (key.isEmpty() || normalized.contains(key)) continue;
    normalized << key;
    genres << genre;
  }
  return genres;

}

void SpokenWorksSettingsPage::AddMark(QTableWidget *table, const QString &key, const QString &mark) {

  const int row = table->rowCount();
  table->insertRow(row);
  QTableWidgetItem *item = new QTableWidgetItem(table == folders_ ? QDir::toNativeSeparators(key) : QString(key).remove(QLatin1String(key.startsWith("album:"_L1) ? "album:" : "dir:")).replace(u'|', u" \u2013 "_s));
  item->setFlags(item->flags() & ~Qt::ItemIsEditable);
  item->setData(Qt::UserRole, key);
  item->setToolTip(Utilities::PlainTextForRichWidget(item->text()));
  table->setItem(row, 0, item);

  QComboBox *combobox = new QComboBox(table);
  combobox->addItem(tr("Audiobook"), QLatin1String(ResumeRecord::kKindAudiobook));
  combobox->addItem(tr("Radio play"), QLatin1String(ResumeRecord::kKindDrama));
  combobox->addItem(tr("Podcast"), QLatin1String(ResumeRecord::kKindPodcast));
  combobox->addItem(tr("Music"), QLatin1String(WorkMarks::kMusic));
  combobox->setCurrentIndex(std::max(0, combobox->findData(mark)));
  QObject::connect(combobox, &QComboBox::currentIndexChanged, this, [this]() { set_changed(); });
  table->setCellWidget(row, 1, combobox);

}

void SpokenWorksSettingsPage::RemoveSelected(QTableWidget *table) {

  for (int row = table->rowCount() - 1; row >= 0; --row) {
    if (table->selectionModel()->isRowSelected(row)) table->removeRow(row);
  }

}

void SpokenWorksSettingsPage::AddFolder() {

  const QString folder = QFileDialog::getExistingDirectory(this, tr("Folder with audiobooks"), folders_->rowCount() > 0 ? folders_->item(folders_->rowCount() - 1, 0)->data(Qt::UserRole).toString() : QDir::homePath());
  if (folder.isEmpty()) return;
  for (int row = 0; row < folders_->rowCount(); ++row) {
    if (folders_->item(row, 0)->data(Qt::UserRole).toString() == QDir::cleanPath(folder)) return;
  }
  AddMark(folders_, QDir::cleanPath(folder), QLatin1String(ResumeRecord::kKindAudiobook));
  set_changed();

}

void SpokenWorksSettingsPage::Load() {

  Settings s;
  s.beginGroup(kSettingsGroup);
  enabled_->setChecked(s.value(kEnabled, true).toBool());
  ask_->setChecked(s.value(kAsk, true).toBool());
  ask_->setEnabled(enabled_->isChecked());
  music_normal_speed_->setChecked(s.value(kMusicNormalSpeed, true).toBool());
  genres_->setPlainText(s.value(kGenres, WorkKey::DefaultGenres()).toStringList().join(u'\n'));
  expiry_audiobook_->setValue(s.value(kExpiryDaysAudiobook, ResumeRecord::DefaultExpiryDays(QLatin1String(ResumeRecord::kKindAudiobook))).toInt());
  expiry_drama_->setValue(s.value(kExpiryDaysDrama, ResumeRecord::DefaultExpiryDays(QLatin1String(ResumeRecord::kKindDrama))).toInt());
  expiry_podcast_->setValue(s.value(kExpiryDaysPodcast, ResumeRecord::DefaultExpiryDays(QLatin1String(ResumeRecord::kKindPodcast))).toInt());
  const WorkMarks marks = WorkMarks::FromJson(s.value(kMarks).toString());
  s.endGroup();

  folders_->setRowCount(0);
  albums_->setRowCount(0);
  for (auto it = marks.folders().constBegin(); it != marks.folders().constEnd(); ++it) AddMark(folders_, it.key(), it.value());
  for (auto it = marks.albums().constBegin(); it != marks.albums().constEnd(); ++it) AddMark(albums_, it.key(), it.value());

  Init(this);

}

void SpokenWorksSettingsPage::Save() {

  WorkMarks marks;
  for (int row = 0; row < folders_->rowCount(); ++row) {
    marks.SetFolder(folders_->item(row, 0)->data(Qt::UserRole).toString(), qobject_cast<QComboBox*>(folders_->cellWidget(row, 1))->currentData().toString());
  }
  for (int row = 0; row < albums_->rowCount(); ++row) {
    marks.SetAlbum(albums_->item(row, 0)->data(Qt::UserRole).toString(), qobject_cast<QComboBox*>(albums_->cellWidget(row, 1))->currentData().toString());
  }

  Settings s;
  s.beginGroup(kSettingsGroup);
  s.setValue(kEnabled, enabled_->isChecked());
  s.setValue(kAsk, ask_->isChecked());
  s.setValue(kMusicNormalSpeed, music_normal_speed_->isChecked());
  s.setValue(kGenres, GenresFromText(genres_->toPlainText()));
  s.setValue(kMarks, marks.ToJson());
  s.setValue(kExpiryDaysAudiobook, expiry_audiobook_->value());
  s.setValue(kExpiryDaysDrama, expiry_drama_->value());
  s.setValue(kExpiryDaysPodcast, expiry_podcast_->value());
  s.endGroup();

}
