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

#ifndef TAGPLAYLIST_H
#define TAGPLAYLIST_H

#include <QList>
#include <QString>

// Writes the files of the tag table as a playlist file.
namespace TagPlaylist {

struct Entry {
  QString filepath;
  // The length in seconds, -1 when unknown.
  qint64 length = -1;
  QString artist;
  QString title;
};

// An extended M3U playlist in UTF-8, with the paths relative to the directory of the playlist where possible.
// Files with a line break in the path are left out, they would be read as two entries.
QString ToM3u8(const QList<Entry> &entries, const QString &playlist_directory);

}  // namespace TagPlaylist

#endif  // TAGPLAYLIST_H
