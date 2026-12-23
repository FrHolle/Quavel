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

#ifndef WORKKEY_H
#define WORKKEY_H

#include <QString>
#include <QStringList>

class Song;

// Detects spoken word works and builds the keys that identify a work and a track across devices.
// See releases/KONZEPT-hoerpositionen.md, sections 3 and 4, and KONZEPT-cloud-sync.md, section 6.2.
namespace WorkKey {

// Genres that make a song a spoken word work, matched as part of the normalized genre.
QStringList DefaultGenres();

// Unicode NFKC, lower case, white space collapsed, articles kept.
QString NormalizeKeyPart(const QString &text);

// The kind of spoken word work ("audiobook", "drama" or "podcast"), or an empty string for music.
QString DetectKind(const Song &song, const QStringList &genres = DefaultGenres());

// Whether the song is a single file audiobook (.m4b), which is a work of its own.
bool IsSingleFile(const Song &song);

// Key of the album from the tags ("album:"), or of the folder ("dir:") without an album tag, empty for a stream without an album.
// Unlike the work key, it's the same for all songs of an album, also when only some of them have MusicBrainz IDs.
QString AlbumKey(const Song &song);

// Track key from the tags ("meta:"), which every device can make, also without reading the MusicBrainz IDs.
QString MetaKey(const Song &song);

// Track key, the first available of "mb:", "mbr:" and "meta:"; a missing disc or track number is 0.
// The full chain of KONZEPT-cloud-sync.md (aid:, audio:, rel:) belongs to the sync and replaces this later.
QString SongKey(const Song &song);

// Work key: a podcast episode and a single file audiobook (.m4b) are works of their own, other works are the album ("mbalbum:", "album:"), or the folder ("dir:") without an album tag.
QString ForSong(const Song &song, const QString &kind);

}  // namespace WorkKey

#endif  // WORKKEY_H
