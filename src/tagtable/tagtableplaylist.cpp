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

#include "tagtableplaylist.h"

#include <algorithm>

#include <QHash>

#include "playlist/playlist.h"
#include "playlist/playlistitem.h"
#include "tagtableeditor.h"

namespace TagTablePlaylist {

Editor EditorForSongs(const SongList &songs) {

  if (std::any_of(songs.begin(), songs.end(), [](const Song &song) { return TagTableEditor::IsSupported(song); })) return Editor::TagTable;
  if (std::any_of(songs.begin(), songs.end(), [](const Song &song) { return song.IsEditable(); })) return Editor::TrackDetails;
  return Editor::None;

}

void UpdateItems(Playlist *playlist, const QList<QUrl> &old_urls, const SongList &songs, const QSet<QUrl> &rated_files) {

  if (!playlist || old_urls.count() != songs.count()) return;

  QHash<QUrl, qsizetype> indexes;
  for (qsizetype i = 0; i < old_urls.count(); ++i) indexes.insert(old_urls.at(i), i);

  for (int row = 0; row < playlist->rowCount(); ++row) {
    PlaylistItemPtr item = playlist->item_at(row);
    if (!item || item->HasStreamMetadata()) continue;
    const qsizetype i = indexes.value(item->OriginalUrl(), -1);
    if (i == -1) continue;
    Song song = songs.at(i);
    // Keep the playlist specific data of the item, like the play count from the collection, but not the previous rating when it was changed in the tag table, also when it was removed.
    song.MergeUserSetData(item->OriginalMetadata(), true, !rated_files.contains(item->OriginalUrl()));
    playlist->UpdateItemMetadata(row, item, song, false);
  }

}

}  // namespace TagTablePlaylist
