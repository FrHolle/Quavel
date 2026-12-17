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

#include "tagplaylist.h"

#include <QDir>
#include <QFileInfo>

using namespace Qt::Literals::StringLiterals;

namespace TagPlaylist {

namespace {

// A tag with a line break would start a new entry in the playlist.
QString SingleLine(QString value) {

  value.replace(u"\r\n"_s, u" "_s);
  value.replace(u'\r', u' ');
  value.replace(u'\n', u' ');
  return value.trimmed();

}

}  // namespace

QString ToM3u8(const QList<Entry> &entries, const QString &playlist_directory) {

  const QDir directory(playlist_directory);
  QString m3u = u"#EXTM3U\n"_s;
  for (const Entry &entry : entries) {
    if (entry.filepath.isEmpty() || entry.filepath.contains(u'\n') || entry.filepath.contains(u'\r')) continue;
    const QString artist = SingleLine(entry.artist);
    const QString title = SingleLine(entry.title);
    QString name;
    if (!artist.isEmpty() && !title.isEmpty()) name = artist + u" - "_s + title;
    else if (!title.isEmpty()) name = title;
    else name = QFileInfo(entry.filepath).completeBaseName();
    m3u += u"#EXTINF:%1,%2\n"_s.arg(entry.length >= 0 ? entry.length : -1).arg(name);
    // A path on another drive stays absolute.
    m3u += QDir::toNativeSeparators(directory.relativeFilePath(entry.filepath)) + u'\n';
  }
  return m3u;

}

}  // namespace TagPlaylist
