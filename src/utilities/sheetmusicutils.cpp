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

#include <QDir>
#include <QFileInfo>
#include <QFileInfoList>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QVersionNumber>

#include "sheetmusicutils.h"

using namespace Qt::Literals::StringLiterals;

namespace {

// The version in a filename like "quavel-noten-0.10.0-x86_64.AppImage", null without a version.
QVersionNumber VersionFromFilename(const QString &filename) {

  const qsizetype prefix_length = "quavel-noten-"_L1.size();
  return QVersionNumber::fromString(filename.mid(prefix_length));

}

}  // namespace

namespace Utilities {

QString FindSheetMusicProgram(const QStringList &appimage_directories) {

  const QString installed_program = QStandardPaths::findExecutable(u"quavel-noten"_s);
  if (!installed_program.isEmpty()) return installed_program;

  for (const QString &directory : appimage_directories) {
    if (directory.isEmpty()) continue;
    QFileInfoList appimages = QDir(directory).entryInfoList(QStringList() << u"quavel-noten*.appimage"_s, QDir::Files | QDir::Executable);
    if (appimages.isEmpty()) continue;
    // Not by comparing the filenames, 0.10.0 is newer than 0.9.0, and QCollator ignores the numeric mode in the C locale.
    const QFileInfoList::const_iterator newest = std::max_element(appimages.cbegin(), appimages.cend(), [](const QFileInfo &a, const QFileInfo &b) {
      return VersionFromFilename(a.fileName()) < VersionFromFilename(b.fileName());
    });
    return newest->absoluteFilePath();
  }

  return QString();

}

QStringList SheetMusicAppImageDirectories() {

  return QStringList() << QDir::home().filePath(u"Applications"_s);

}

QProcessEnvironment EnvironmentForOtherProgram(QProcessEnvironment environment) {

  const QString appdir = environment.value(u"APPDIR"_s);
  if (!appdir.isEmpty()) {
    const auto is_inside = [&appdir](const QString &path) { return path == appdir || path.startsWith(appdir + u'/'); };
    const QStringList keys = environment.keys();
    for (const QString &key : keys) {
      const QStringList entries = environment.value(key).split(u':');
      QStringList kept_entries;
      for (const QString &entry : entries) {
        if (!is_inside(entry)) kept_entries << entry;
      }
      if (kept_entries.count() == entries.count()) continue;
      if (kept_entries.isEmpty()) environment.remove(key);
      else environment.insert(key, kept_entries.join(u':'));
    }
  }

  // Set by the AppImage runtime. SOUP_FORCE_HTTP1 is set by Quavel for its own streams.
  const QStringList variables = QStringList() << u"APPDIR"_s << u"APPIMAGE"_s << u"ARGV0"_s << u"OWD"_s << u"SOUP_FORCE_HTTP1"_s;
  for (const QString &variable : variables) {
    environment.remove(variable);
  }

  return environment;

}

bool StartOtherProgram(const QString &program) {

  QProcess process;
  process.setProgram(program);
  process.setProcessEnvironment(EnvironmentForOtherProgram(QProcessEnvironment::systemEnvironment()));
  process.setWorkingDirectory(QDir::homePath());
  return process.startDetached();

}

}  // namespace Utilities
