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

#include <gtest/gtest.h>

#include <QDir>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include "dialogs/welcomedialog.h"

using namespace Qt::Literals::StringLiterals;

namespace {

TEST(WelcomeDialogTest, AddMusicFolder) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  WelcomeDialog dialog;
  QSignalSpy folder_added(&dialog, &WelcomeDialog::MusicFolderAdded);
  const QPushButton *button_close = dialog.findChild<QPushButton*>(u"button_close"_s);
  EXPECT_EQ(u"Skip"_s, button_close->text());

  // Cancelled in the file dialog.
  EXPECT_FALSE(dialog.AddMusicFolder(QString()));
  EXPECT_EQ(0, folder_added.count());
  EXPECT_EQ(u"Skip"_s, button_close->text());

  EXPECT_TRUE(dialog.AddMusicFolder(dir.path() + u'/'));
  // The same folder is only added once.
  EXPECT_TRUE(dialog.AddMusicFolder(dir.path()));
  ASSERT_EQ(1, folder_added.count());
  EXPECT_EQ(QDir::cleanPath(dir.path()), folder_added.first().first().toString());
  EXPECT_EQ(u"Done"_s, button_close->text());

}

#ifdef Q_OS_LINUX
TEST(WelcomeDialogTest, SpecialFilesystem) {

  WelcomeDialog dialog;
  QSignalSpy folder_added(&dialog, &WelcomeDialog::MusicFolderAdded);
  QString error;
  EXPECT_FALSE(dialog.AddMusicFolder(u"/proc"_s, &error));
  EXPECT_TRUE(error.contains(u"/proc"_s));
  EXPECT_EQ(0, folder_added.count());

}
#endif

TEST(WelcomeDialogTest, Buttons) {

  WelcomeDialog dialog;
  QSignalSpy open_folder(&dialog, &WelcomeDialog::OpenFolderInTagTable);
  dialog.show();
  dialog.findChild<QPushButton*>(u"button_close"_s)->click();
  EXPECT_FALSE(dialog.isVisible());
  EXPECT_EQ(0, open_folder.count());

  dialog.show();
  dialog.findChild<QPushButton*>(u"button_tag_table"_s)->click();
  EXPECT_FALSE(dialog.isVisible());
  EXPECT_EQ(1, open_folder.count());

}

}  // namespace
