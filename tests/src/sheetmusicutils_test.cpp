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

#include "gtest_include.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include "utilities/sheetmusicutils.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=returning-void-expression

namespace {

class SheetMusicUtilsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.isValid());
    ASSERT_TRUE(QDir(dir_.path()).mkdir(u"bin"_s));
    // An installed Quavel Noten must not change the results.
    path_ = qgetenv("PATH");
    qputenv("PATH", QFile::encodeName(dir_.filePath(u"bin"_s)));
  }
  void TearDown() override { qputenv("PATH", path_); }

  QString Create(const QString &name, const bool executable = true) {
    const QString filename = dir_.filePath(name);
    QFile file(filename);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.close();
    if (executable) {
      EXPECT_TRUE(file.setPermissions(file.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser));
    }
    return filename;
  }

  QTemporaryDir dir_;
  QByteArray path_;
};

TEST_F(SheetMusicUtilsTest, NotFound) {

  Create(u"quavel-5.4.2-x86_64.AppImage"_s);
  Create(u"quavel-noten-0.2.0-x86_64.AppImage.sha256"_s);
  EXPECT_TRUE(Utilities::FindSheetMusicProgram({QString(), dir_.path(), dir_.filePath(u"missing"_s)}).isEmpty());

}

// Files without a known extension are never executable on Windows, Quavel Noten is only for Linux.
#ifndef Q_OS_WIN
TEST_F(SheetMusicUtilsTest, NewestAppImage) {

  Create(u"quavel-noten-0.2.0-x86_64.AppImage"_s);
  Create(u"quavel-noten-0.9.0-x86_64.AppImage"_s);
  const QString newest = Create(u"quavel-noten-0.10.0-x86_64.AppImage"_s);
  Create(u"quavel-noten-0.11.0-x86_64.AppImage"_s, false);
  EXPECT_EQ(newest, Utilities::FindSheetMusicProgram({dir_.path()}));

}

TEST_F(SheetMusicUtilsTest, InstalledProgramFirst) {

  Create(u"quavel-noten-0.2.0-x86_64.AppImage"_s);
  const QString installed = Create(u"bin/quavel-noten"_s);
  EXPECT_EQ(installed, Utilities::FindSheetMusicProgram({dir_.path()}));

}

#endif  // Q_OS_WIN

TEST_F(SheetMusicUtilsTest, EnvironmentForOtherProgram) {

  QProcessEnvironment environment;
  environment.insert(u"APPDIR"_s, u"/tmp/.mount_a"_s);
  environment.insert(u"APPIMAGE"_s, u"/opt/Quavel.AppImage"_s);
  environment.insert(u"ARGV0"_s, u"Quavel.AppImage"_s);
  environment.insert(u"OWD"_s, u"/opt"_s);
  environment.insert(u"GST_PLUGIN_PATH"_s, u"/tmp/.mount_a/usr/plugins/gstreamer"_s);
  environment.insert(u"LD_LIBRARY_PATH"_s, u"/tmp/.mount_a/usr/lib:/opt/lib"_s);
  environment.insert(u"PATH"_s, u"/usr/bin:/tmp/.mount_ab/bin"_s);
  environment.insert(u"QT_IM_MODULES"_s, u"wayland;ibus"_s);

  QProcessEnvironment expected;
  expected.insert(u"LD_LIBRARY_PATH"_s, u"/opt/lib"_s);
  expected.insert(u"PATH"_s, u"/usr/bin:/tmp/.mount_ab/bin"_s);
  expected.insert(u"QT_IM_MODULES"_s, u"wayland;ibus"_s);
  EXPECT_EQ(expected.toStringList(), Utilities::EnvironmentForOtherProgram(environment).toStringList());

  // Without an AppImage nothing else changes.
  EXPECT_EQ(expected.toStringList(), Utilities::EnvironmentForOtherProgram(expected).toStringList());

}

}  // namespace
