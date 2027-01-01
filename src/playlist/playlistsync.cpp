/*
 * Strawberry Music Player
 * Copyright 2027, Strawberrytag contributors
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

#include <QApplication>
#include <QFile>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QUuid>

#include "collection/collectionbackend.h"
#include "sync/playlistsyncmodule.h"
#include "playlist.h"
#include "playlistbackend.h"
#include "playlistitem.h"
#include "playlistmanager.h"
#include "playlistsync.h"

using namespace Qt::Literals::StringLiterals;

namespace {

// The playlist manager counts its own notifications from 1.
constexpr quint64 kFirstSaveSequence = 1ULL << 62;

QString IdOf(const PlaylistItemPtr &item) { return item->uuid().toString(QUuid::WithoutBraces); }

// An item of the collection whose song isn't there anymore, a playlist leaves it out when it's loaded.
bool IsEmptyItem(const PlaylistItemPtr &item) { return item->source() == Song::Source::Collection && item->EffectiveMetadata().url().isEmpty(); }

}  // namespace

PlaylistSync::PlaylistSync(const SharedPtr<PlaylistManager> playlist_manager, const SharedPtr<PlaylistBackend> playlist_backend, const SharedPtr<CollectionBackend> collection_backend, QObject *parent)
    : LocalPlaylists(parent),
      playlist_manager_(playlist_manager),
      playlist_backend_(playlist_backend),
      collection_backend_(collection_backend),
      module_(nullptr),
      applying_(false),
      save_sequence_(kFirstSaveSequence) {

  QObject::connect(&*playlist_manager_, &PlaylistManager::PlaylistChanged, this, &PlaylistSync::PlaylistChanged);
  QObject::connect(&*playlist_manager_, &PlaylistManager::PlaylistRenamed, this, &PlaylistSync::PlaylistRenamed);
  QObject::connect(&*playlist_manager_, &PlaylistManager::PlaylistFavorited, this, &PlaylistSync::PlaylistFavorited);
  QObject::connect(&*playlist_manager_, &PlaylistManager::PlaylistDeleted, this, &PlaylistSync::PlaylistDeleted);
  QObject::connect(&*playlist_manager_, &PlaylistManager::PlaylistAdded, this, [this](const int id) { deleted_.remove(id); });
  QObject::connect(&*playlist_backend_, &PlaylistBackend::PlaylistSaved, this, &PlaylistSync::PlaylistSaved);

}

PlaylistSync::~PlaylistSync() { playlist_manager_->set_remove_favorites_question(PlaylistManager::RemoveFavoritesQuestion()); }

void PlaylistSync::SetModule(const PlaylistSyncModule *module) {

  module_ = module;
  playlist_manager_->set_remove_favorites_question([this](const QList<int> &ids) { return AskRemove(ids); });

}

QStringList PlaylistSync::playlists() const {

  QStringList result;
  const PlaylistBackend::PlaylistList playlists = playlist_backend_->GetAllFavoritePlaylists();
  for (const PlaylistBackend::Playlist &playlist : playlists) {
    if (!playlist.favorite || playlist.dynamic_type != PlaylistGenerator::Type::None || !playlist.special_type.isEmpty() || deleted_.contains(playlist.id)) continue;
    result << QString::number(playlist.id);
  }
  return result;

}

bool PlaylistSync::IsFileThere(const QString &filename) const { return !filename.isEmpty() && QFile::exists(filename); }

bool PlaylistSync::Exists(const QString &playlist) const {

  const int id = playlist.toInt();
  return playlist_manager_->IsPlaylistOpen(id) || (!deleted_.contains(id) && playlist_backend_->GetPlaylist(id).id == id);

}

LocalPlaylists::Access PlaylistSync::CheckAccess(const QString &playlist) const {

  const int id = playlist.toInt();
  // The playlists are only opened when the window is set up.
  if (!playlist_manager_->sequence() || playlist_manager_->IsClosedPlaylistPending(id)) return Access::Busy;
  if (playlist_manager_->IsPlaylistOpen(id)) {
    const Playlist *open_playlist = playlist_manager_->playlist(id);
    if (open_playlist->is_restoring()) return Access::Busy;
    return open_playlist->is_favorite() && !open_playlist->is_dynamic() ? Access::Ready : Access::Gone;
  }
  if (deleted_.contains(id)) return Access::Gone;
  const PlaylistBackend::Playlist closed_playlist = playlist_backend_->GetPlaylist(id);
  return closed_playlist.id == id && closed_playlist.favorite && closed_playlist.dynamic_type == PlaylistGenerator::Type::None ? Access::Ready : Access::Gone;

}

LocalPlaylists::List PlaylistSync::Read(const QString &playlist) {

  const int id = playlist.toInt();
  List list;
  PlaylistItemPtrList items;
  if (playlist_manager_->IsPlaylistOpen(id)) {
    list.name = playlist_manager_->playlist_name(id);
    items = playlist_manager_->playlist(id)->GetAllItems();
  }
  else {
    list.name = playlist_backend_->GetPlaylist(id).name;
    items = playlist_backend_->GetPlaylistItems(id);
  }
  list.entries.reserve(items.count());
  for (const PlaylistItemPtr &item : std::as_const(items)) {
    if (IsEmptyItem(item)) continue;
    Entry entry;
    entry.id = IdOf(item);
    entry.song = item->OriginalMetadata();
    list.entries << entry;
  }
  return list;

}

QString PlaylistSync::Create(const QString &name) {

  const int id = playlist_manager_->CreateClosedFavorite(name);
  if (id == -1) return QString();
  deleted_.remove(id);
  return QString::number(id);

}

void PlaylistSync::Rename(const QString &playlist, const QString &name) {

  const QScopedValueRollback<bool> rollback(applying_, true);
  playlist_manager_->RenameFavorite(playlist.toInt(), name);

}

QStringList PlaylistSync::Apply(const QString &playlist, const QList<Target> &items) {

  const QScopedValueRollback<bool> rollback(applying_, true);
  const int id = playlist.toInt();
  const bool open = playlist_manager_->IsPlaylistOpen(id);

  QList<int> collection_ids;
  for (const Target &target : items) {
    if (target.existing.isEmpty()) collection_ids << target.collection_id;
  }
  QHash<int, Song> songs;
  if (!collection_ids.isEmpty()) {
    const SongList collection_songs = collection_backend_->GetSongsById(collection_ids);
    for (const Song &song : collection_songs) songs.insert(song.id(), song);
  }

  const PlaylistItemPtrList old_items = open ? playlist_manager_->playlist(id)->GetAllItems() : playlist_backend_->GetPlaylistItems(id);
  QHash<QString, PlaylistItemPtr> items_by_id;
  for (const PlaylistItemPtr &item : old_items) items_by_id.insert(IdOf(item), item);

  PlaylistItemPtrList new_items;
  QHash<QUuid, QUuid> uuids;
  QStringList result;
  for (const Target &target : items) {
    const QUuid uuid = QUuid::fromString(target.id);
    PlaylistItemPtr item;
    if (!target.existing.isEmpty()) {
      item = items_by_id.value(target.existing);
      if (!item) continue;
      if (target.existing != target.id) uuids.insert(item->uuid(), uuid);
    }
    else {
      const Song song = songs.value(target.collection_id);
      if (!song.is_valid()) continue;
      item = PlaylistItem::NewFromSong(song);
      item->set_uuid(uuid);
    }
    new_items << item;
    result << target.id;
  }

  if (open) {
    Playlist *open_playlist = playlist_manager_->playlist(id);
    open_playlist->SetItemUuids(uuids);
    open_playlist->SetItemsWithoutUndo(new_items);
    return result;
  }

  // Saved right now: when the playlist is opened, it must have the new items, otherwise they would look like removed ones.
  const int last_played = playlist_backend_->GetPlaylist(id).last_played;
  const PlaylistItemPtr last_played_item = last_played >= 0 && last_played < old_items.count() ? old_items.at(last_played) : PlaylistItemPtr();
  for (const PlaylistItemPtr &item : std::as_const(new_items)) {
    const auto it = uuids.constFind(item->uuid());
    if (it != uuids.constEnd()) item->set_uuid(it.value());
  }
  PlaylistItemSaveDataList save_data;
  save_data.reserve(new_items.count());
  for (const PlaylistItemPtr &item : std::as_const(new_items)) save_data << item->CreateSaveData();
  playlist_backend_->SavePlaylist(id, save_data, last_played_item ? static_cast<int>(new_items.indexOf(last_played_item)) : -1, nullptr);
  return result;

}

void PlaylistSync::Remove(const QString &playlist) {

  const int id = playlist.toInt();
  const QScopedValueRollback<bool> rollback(applying_, true);
  playlist_manager_->Favorite(id, false);

}

void PlaylistSync::AddStar(const QString &playlist) {

  const int id = playlist.toInt();
  if (playlist_manager_->IsPlaylistOpen(id)) playlist_manager_->Favorite(id, true);

}

void PlaylistSync::Save(const QString &playlist) {

  const int id = playlist.toInt();
  if (playlist_manager_->IsPlaylistOpen(id)) playlist_manager_->playlist(id)->SavePending();
  saves_.insert(id, ++save_sequence_);
  playlist_backend_->NotifyPlaylistSavedAsync(id, save_sequence_);

}

void PlaylistSync::SetMissing(const QString &playlist, const int count) { playlist_manager_->SetMissingSongs(playlist.toInt(), count); }

void PlaylistSync::EmitChanged(const int id) {
  if (!applying_) Q_EMIT Changed(QString::number(id));
}

void PlaylistSync::PlaylistChanged(Playlist *playlist) {
  if (playlist && playlist->is_favorite() && !playlist->is_restoring()) EmitChanged(playlist->id());
}

void PlaylistSync::PlaylistRenamed(const int id) {
  if (!playlist_manager_->IsPlaylistOpen(id) || playlist_manager_->IsPlaylistFavorite(id)) EmitChanged(id);
}

void PlaylistSync::PlaylistFavorited(const int id, const bool favorite) {

  if (favorite) {
    EmitChanged(id);
    return;
  }
  if (!playlist_manager_->IsPlaylistOpen(id)) deleted_ << id;
  Q_EMIT Removed(QString::number(id), remove_everywhere_.remove(id));

}

void PlaylistSync::PlaylistDeleted(const int id) {

  deleted_ << id;
  Q_EMIT Removed(QString::number(id), false);

}

void PlaylistSync::PlaylistSaved(const int id, const quint64 sequence) {

  if (saves_.value(id) != sequence || sequence < kFirstSaveSequence) return;
  saves_.remove(id);
  Q_EMIT Saved(QString::number(id));

}

PlaylistManager::Answer PlaylistSync::AskRemove(const QList<int> &ids) {

  QList<int> synced;
  for (const int id : ids) {
    const QString playlist = QString::number(id);
    if (module_ && module_->IsSynced(playlist) && !module_->IsFavorites(playlist)) synced << id;
  }
  if (synced.isEmpty()) return PlaylistManager::Answer::NotAsked;

  QMessageBox box(QApplication::activeWindow());
  box.setIcon(QMessageBox::Question);
  box.setWindowTitle(tr("Remove playlist"));
  box.setTextFormat(Qt::PlainText);
  if (synced.count() == 1) {
    const QString name = playlist_manager_->IsPlaylistOpen(synced.first()) ? playlist_manager_->playlist_name(synced.first()) : playlist_backend_->GetPlaylist(synced.first()).name;
    box.setText(tr("The playlist \"%1\" is synced with your other devices. Where should it be removed?").arg(name));
  }
  else {
    box.setText(tr("%n playlists are synced with your other devices. Where should they be removed?", nullptr, static_cast<int>(synced.count())));
  }
  box.setInformativeText(tr("In the settings under Sync it can be brought back, for 30 days when it's removed on all devices."));
  QPushButton *button_here = box.addButton(tr("Only here"), QMessageBox::AcceptRole);
  const QPushButton *button_everywhere = box.addButton(tr("On all devices"), QMessageBox::DestructiveRole);
  box.addButton(QMessageBox::Cancel);
  box.setDefaultButton(button_here);
  box.exec();
  if (box.clickedButton() != button_here && box.clickedButton() != button_everywhere) return PlaylistManager::Answer::Cancel;
  for (const int id : std::as_const(synced)) {
    if (box.clickedButton() == button_everywhere) remove_everywhere_ << id;
    else remove_everywhere_.remove(id);
  }
  // The others that were selected were not mentioned.
  return synced.count() == ids.count() ? PlaylistManager::Answer::Remove : PlaylistManager::Answer::NotAsked;

}
