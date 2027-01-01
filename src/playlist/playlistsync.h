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


#ifndef PLAYLISTSYNC_H
#define PLAYLISTSYNC_H

#include <QtGlobal>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include "includes/shared_ptr.h"
#include "sync/localplaylists.h"
#include "playlistmanager.h"

class CollectionBackend;
class Playlist;
class PlaylistBackend;
class PlaylistSyncModule;

// The playlists with a star for the sync. The ones that are open are changed through their model, so the current track goes on, the closed ones in
// the database.
class PlaylistSync : public LocalPlaylists {
  Q_OBJECT

 public:
  explicit PlaylistSync(const SharedPtr<PlaylistManager> playlist_manager, const SharedPtr<PlaylistBackend> playlist_backend, const SharedPtr<CollectionBackend> collection_backend, QObject *parent = nullptr);
  ~PlaylistSync() override;

  // For asking where a synced playlist should be removed.
  void SetModule(const PlaylistSyncModule *module);

  QStringList playlists() const override;
  bool IsFileThere(const QString &filename) const override;
  bool Exists(const QString &playlist) const override;
  Access CheckAccess(const QString &playlist) const override;
  List Read(const QString &playlist) override;
  QString Create(const QString &name) override;
  void Rename(const QString &playlist, const QString &name) override;
  QStringList Apply(const QString &playlist, const QList<Target> &items) override;
  void Remove(const QString &playlist) override;
  void AddStar(const QString &playlist) override;
  void Save(const QString &playlist) override;
  void SetMissing(const QString &playlist, const int count) override;

 private Q_SLOTS:
  void PlaylistChanged(Playlist *playlist);
  void PlaylistRenamed(const int id);
  void PlaylistFavorited(const int id, const bool favorite);
  void PlaylistDeleted(const int id);
  void PlaylistSaved(const int id, const quint64 sequence);

 private:
  PlaylistManager::Answer AskRemove(const QList<int> &ids);
  void EmitChanged(const int id);

 private:
  SharedPtr<PlaylistManager> playlist_manager_;
  SharedPtr<PlaylistBackend> playlist_backend_;
  SharedPtr<CollectionBackend> collection_backend_;
  const PlaylistSyncModule *module_;
  // Changes from here, not from the user.
  bool applying_;
  // Their removal from the database is only queued.
  QSet<int> deleted_;
  // What the user has chosen, until the star is gone.
  QSet<int> remove_everywhere_;
  QHash<int, quint64> saves_;
  quint64 save_sequence_;
};

#endif  // PLAYLISTSYNC_H
