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
  if (std::any_of(songs.begin(), songs.end(), [](const Song &song) { return song.has_cue(); })) return Editor::CueSheet;
  return Editor::None;

}

void UpdateItems(Playlist *playlist, const QList<QUrl> &old_urls, const SongList &songs, const QSet<QUrl> &rated_files, const QSet<QUrl> &cover_files, const QSet<QUrl> &statistics_files) {

  if (!playlist || old_urls.count() != songs.count()) return;

  QHash<QUrl, qsizetype> indexes;
  for (qsizetype i = 0; i < old_urls.count(); ++i) indexes.insert(old_urls.at(i), i);

  for (int row = 0; row < playlist->rowCount(); ++row) {
    PlaylistItemPtr item = playlist->item_at(row);
    if (!item || item->HasStreamMetadata()) continue;
    const qsizetype i = indexes.value(item->OriginalUrl(), -1);
    if (i == -1) continue;
    const Song &saved_song = songs.at(i);
    Song song = saved_song;
    // Keep the playlist specific data of the item, like the play count from the collection, but not the previous rating when it was changed in the tag table, also when it was removed.
    song.MergeUserSetData(item->OriginalMetadata(), true, !rated_files.contains(item->OriginalUrl()));
    // Changed in the tag table too.
    if (cover_files.contains(item->OriginalUrl())) {
      song.set_art_manual(saved_song.art_manual());
      song.set_art_unset(saved_song.art_unset());
    }
    if (statistics_files.contains(item->OriginalUrl())) {
      song.set_playcount(saved_song.playcount());
      song.set_skipcount(saved_song.skipcount());
      song.set_lastplayed(saved_song.lastplayed());
    }
    playlist->UpdateItemMetadata(row, item, song, false);
  }

}

void UpdateCueItems(Playlist *playlist, const QString &cue_filename, const SongList &songs) {

  if (!playlist) return;

  for (int row = 0; row < playlist->rowCount(); ++row) {
    PlaylistItemPtr item = playlist->item_at(row);
    // The items from the collection are updated with the collection.
    if (!item || item->IsLocalCollectionItem()) continue;
    const Song original_song = item->OriginalMetadata();
    if (original_song.cue_path() != cue_filename) continue;
    const SongList::const_iterator it = std::find_if(songs.begin(), songs.end(), [&original_song](const Song &song) { return song.url() == original_song.url() && song.beginning_nanosec() == original_song.beginning_nanosec(); });
    if (it == songs.end()) continue;
    Song song = *it;
    song.MergeUserSetData(original_song, true, true);
    playlist->UpdateItemMetadata(row, item, song, false);
  }

}

}  // namespace TagTablePlaylist
