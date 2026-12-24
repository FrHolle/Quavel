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

#include "welcomedialog.h"

#include <algorithm>
#include <utility>

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QStorageInfo>
#include <QVBoxLayout>

#include "constants/collectionsettings.h"
#include "constants/filesystemconstants.h"
#include "core/iconloader.h"
#include "core/settings.h"
#include "core/standardpaths.h"
#include "tagtable/plaintextmessagebox.h"

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr int kIconSize = 48;
constexpr int kTextWidth = 460;
}  // namespace

WelcomeDialog::WelcomeDialog(QWidget *parent)
    : QDialog(parent),
      label_folders_(new QLabel(this)),
      button_close_(new QPushButton(tr("Skip"), this)) {

  setWindowTitle(tr("Welcome to Quavel"));

  QVBoxLayout *layout = new QVBoxLayout(this);
  layout->setSpacing(18);

  QLabel *label_title = new QLabel(tr("Welcome to Quavel"), this);
  QFont title_font = label_title->font();
  title_font.setPointSizeF(title_font.pointSizeF() * 1.5);
  title_font.setBold(true);
  label_title->setFont(title_font);
  layout->addWidget(label_title);

  QVBoxLayout *layout_collection = AddStep(layout, IconLoader::Load(u"library-music"_s), tr("Listen to your music"), tr("Choose the folder with your music, Quavel shows the songs in it as your collection. The files stay where they are. More folders can be added in the settings at any time."));
  QPushButton *button_music_folder = new QPushButton(tr("Choose music folder..."), this);
  button_music_folder->setObjectName(u"button_music_folder"_s);
  label_folders_->setTextFormat(Qt::PlainText);
  label_folders_->setWordWrap(true);
  label_folders_->hide();
  layout_collection->addWidget(label_folders_);
  layout_collection->addWidget(button_music_folder, 0, Qt::AlignLeft);

  QVBoxLayout *layout_tags = AddStep(layout, IconLoader::Load(u"edit-rename"_s), tr("Only edit tags"), tr("Open a folder in \"Edit tags\" without adding it to the collection, for example to clean up new albums first."));
  QPushButton *button_tag_table = new QPushButton(tr("Open folder in \"Edit tags\"..."), this);
  button_tag_table->setObjectName(u"button_tag_table"_s);
  layout_tags->addWidget(button_tag_table, 0, Qt::AlignLeft);

  AddStep(layout, IconLoader::Load(u"headset"_s), tr("Audiobooks, radio plays and podcasts"), tr("\"Spoken word\" in the sidebar lists them from your collection. Quavel remembers where you stopped for each of them, also when you listen to music in between."));

  layout->addStretch();
  button_close_->setObjectName(u"button_close"_s);
  layout->addWidget(button_close_, 0, Qt::AlignRight);

  button_music_folder->setDefault(true);
  button_music_folder->setFocus();

  QObject::connect(button_music_folder, &QPushButton::clicked, this, &WelcomeDialog::ChooseMusicFolder);
  QObject::connect(button_tag_table, &QPushButton::clicked, this, &WelcomeDialog::TagTableClicked);
  QObject::connect(button_close_, &QPushButton::clicked, this, &WelcomeDialog::accept);

}

QVBoxLayout *WelcomeDialog::AddStep(QVBoxLayout *layout, const QIcon &icon, const QString &title, const QString &text) {

  QHBoxLayout *layout_step = new QHBoxLayout();
  layout_step->setSpacing(12);
  layout->addLayout(layout_step);

  QLabel *label_icon = new QLabel(this);
  label_icon->setPixmap(icon.pixmap(QSize(kIconSize, kIconSize), devicePixelRatioF()));
  label_icon->setFixedWidth(kIconSize);
  layout_step->addWidget(label_icon, 0, Qt::AlignTop);

  QVBoxLayout *layout_text = new QVBoxLayout();
  layout_step->addLayout(layout_text, 1);

  QLabel *label_title = new QLabel(title, this);
  QFont title_font = label_title->font();
  title_font.setBold(true);
  label_title->setFont(title_font);
  layout_text->addWidget(label_title);

  QLabel *label_text = new QLabel(text, this);
  label_text->setTextFormat(Qt::PlainText);
  label_text->setWordWrap(true);
  label_text->setMinimumWidth(kTextWidth);
  layout_text->addWidget(label_text);

  return layout_text;

}

bool WelcomeDialog::AddMusicFolder(const QString &path, QString *error) {

  if (path.isEmpty()) return false;

  // The same check as in the settings of the collection.
  const QString folder = QDir::cleanPath(path);
  const QByteArray filesystem_type = QStorageInfo(QFileInfo(folder).canonicalFilePath()).fileSystemType();
  if (kRejectedFileSystems.contains(filesystem_type)) {
    if (error) *error = tr("%1 can't be added to the collection, it's on the special filesystem %2.").arg(QDir::toNativeSeparators(folder), QString::fromUtf8(filesystem_type));
    return false;
  }

  if (!folders_.contains(folder)) {
    folders_ << folder;
    Q_EMIT MusicFolderAdded(folder);
  }

  QStringList native_folders;
  for (const QString &f : std::as_const(folders_)) native_folders << QDir::toNativeSeparators(f);
  label_folders_->setText(tr("Added, the songs are being read:") + u'\n' + native_folders.join(u'\n'));
  label_folders_->show();
  // The dialog doesn't grow on its own for the new lines.
  layout()->activate();
  resize(width(), std::max(height(), layout()->totalHeightForWidth(width())));
  button_close_->setText(tr("Done"));

  return true;

}

void WelcomeDialog::ChooseMusicFolder() {

  Settings s;
  s.beginGroup(CollectionSettings::kSettingsGroup);
  const QString last_path = s.value(CollectionSettings::kLastPath, StandardPaths::WritableLocation(StandardPaths::StandardLocation::MusicLocation)).toString();

  const QString path = QFileDialog::getExistingDirectory(this, tr("Choose music folder"), last_path);
  if (path.isEmpty()) return;

  QString error;
  if (AddMusicFolder(path, &error)) {
    s.setValue(CollectionSettings::kLastPath, QDir::cleanPath(path));
    button_close_->setDefault(true);
    button_close_->setFocus();
  }
  else {
    PlainTextMessageBox::Warning(this, windowTitle(), error);
  }

}

void WelcomeDialog::TagTableClicked() {

  // Closed first, so it isn't in front of the tag table.
  accept();
  Q_EMIT OpenFolderInTagTable();

}
