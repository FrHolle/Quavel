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

#ifndef TAGTABLEPLAYLIST_H
#define TAGTABLEPLAYLIST_H

#include <QList>
#include <QSet>
#include <QUrl>

#include "core/song.h"

class Playlist;

// What the playlist and the tag table have to do with each other: which editor the selected songs are opened in, and the new metadata of the songs after saving.
namespace TagTablePlaylist {

enum class Editor {
  None,
  TagTable,
  // Tracks of a CUE sheet share one file, their tags are in the CUE sheet.
  CueSheet,
  // For streams.
  TrackDetails
};

// Returns the editor for the selected songs, it's the tag table when it can edit at least one of them.
Editor EditorForSongs(const SongList &songs);

// Updates the items of the playlist, also when a file was renamed, the songs have the same order as their URLs before saving.
// rated_files are the URLs before saving of the files with a changed rating, cover_files of the ones whose cover in the collection was changed, and statistics_files of the ones with other play statistics.
void UpdateItems(Playlist *playlist, const QList<QUrl> &old_urls, const SongList &songs, const QSet<QUrl> &rated_files, const QSet<QUrl> &cover_files, const QSet<QUrl> &statistics_files);

// Updates the items of the playlist which are tracks of the CUE sheet, but not from the collection, with the songs loaded from it.
void UpdateCueItems(Playlist *playlist, const QString &cue_filename, const SongList &songs);

}  // namespace TagTablePlaylist

#endif  // TAGTABLEPLAYLIST_H
