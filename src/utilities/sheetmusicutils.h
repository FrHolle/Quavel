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

#ifndef SHEETMUSICUTILS_H
#define SHEETMUSICUTILS_H

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

namespace Utilities {

// Where installed AppImages are kept, ~/Applications.
// Not next to the AppImage of Quavel: that can be the download directory, a file there must not be started without asking.
QStringList SheetMusicAppImageDirectories();

// Finds Quavel Noten, the separate program which shows the sheet music of the current song.
// An installed one is used first, then the newest AppImage in the directories.
// Returns an empty string if there is none.
QString FindSheetMusicProgram(const QStringList &appimage_directories = SheetMusicAppImageDirectories());

// The environment for another program: without the variables of the AppImage of Quavel, and without paths inside it, like those of the bundled GStreamer plugins.
QProcessEnvironment EnvironmentForOtherProgram(QProcessEnvironment environment);

// Starts the program without arguments, independent of Quavel.
bool StartOtherProgram(const QString &program);

}  // namespace Utilities

#endif  // SHEETMUSICUTILS_H
