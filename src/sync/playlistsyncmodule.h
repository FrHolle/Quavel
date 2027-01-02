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

#ifndef PLAYLISTSYNCMODULE_H
#define PLAYLISTSYNCMODULE_H

#include <array>

#include <QtGlobal>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include "includes/scoped_ptr.h"
#include "includes/shared_ptr.h"
#include "localplaylists.h"
#include "syncdocument.h"
#include "syncmodule.h"
#include "syncplaylists.h"

class QTimer;

// Syncs the playlists with a star: "playlists-0" to "playlists-f" in the sync folder. Off until it's turned on, and then waits for Confirm(), so the
// user can see first what would change.
//
// Changes are found by comparing a playlist with the items it had last, so it doesn't matter how or when it was changed. What other devices have
// changed is put in right after they are read, always after the own changes were taken in.
class PlaylistSyncModule : public SyncModule, private SyncPlaylists::Storage {
  Q_OBJECT

 public:
  // playlists is deleted with the module.
  explicit PlaylistSyncModule(LocalPlaylists *playlists, QObject *parent = nullptr);
  ~PlaylistSyncModule() override;

  static constexpr char kPlaylists[] = "playlists";

  void Init(const SyncServices &services) override;
  bool enabled() const override { return enabled_; }
  bool uses_songs() const override { return true; }
  bool StateOpened(QString *error) override;
  // The state isn't open yet, StateOpened() restores the clock.
  SyncTimestamp LatestTimestamp() const override { return SyncTimestamp(); }
  void DeviceIdChanged(const QString &device_id) override;
  SharedPtr<SyncJob> CreateJob() override;
  void Finish(SharedPtr<SyncJob> job, int *other_devices, QStringList *errors) override;

  // Also saves the setting.
  void SetEnabled(const bool enabled);

  // What Confirm() would do.
  struct Preview {
    Preview() : valid(false), lists_in(0), lists_out(0), missing(0) {}
    bool is_valid() const { return valid; }
    bool valid;
    int lists_in;   // Playlists that are new here.
    int lists_out;  // Playlists from here for the other devices.
    int missing;    // Songs of the new ones that are not here.
  };
  const Preview &preview() const { return preview_; }
  bool needs_preview() const { return enabled_ && !joined_; }
  void Confirm();

  // Songs in the synced playlists that are missing here.
  int missing() const { return missing_; }
  // Items of the playlists here that are not synced, like radio stations.
  int not_synced() const { return not_synced_; }

  // Whether it's asked where a playlist should be removed.
  bool IsSynced(const QString &playlist) const;
  // The favorites of the phones can't be deleted from here.
  bool IsFavorites(const QString &playlist) const;

  QList<SyncPlaylists::Removed> removed() const;
  void Restore(const QString &list);

 Q_SIGNALS:
  void StatusChanged();

 private Q_SLOTS:
  void ReadingStarted();
  void SongsUpdated();
  void EnsureProcessed();
  void ProcessNext();
  void PlaylistChanged(const QString &playlist);
  void PlaylistRemoved(const QString &playlist, const bool everywhere);
  void PlaylistSaved(const QString &playlist);

 private:
  struct Item {
    Item() : song_id(-1) {}
    QString id;
    SongRef song;     // Invalid when it's not synced.
    qint64 song_id;   // Of SyncSongs, -1 for files that are not in the collection.
    QString file;
  };
  struct Content {
    QString name;
    QList<Item> items;
  };

  void SaveRow(const SyncPlaylists::Row &row) override;
  void RemoveRow(const QString &device, const QString &list, const QString &item) override;
  void SaveLocal(const QString &list, const SyncPlaylists::Local &local) override;
  void RemoveLocal(const QString &list) override;

  bool active() const { return enabled_ && joined_ && processed_; }
  Content MakeContent(const QString &playlist) const;
  void ReadContent(const QString &playlist);
  // Takes in what was changed in the playlists that can be read now.
  void TakeChanges();
  void TakePlaylist(const QString &playlist, const SyncPlaylists::Joining joining);
  void CheckLocals();
  bool IsUnavailable(const QString &playlist, const QString &item, const SongRef &song) const;
  qint64 FindSong(const SongRef &song) const;
  void ReplaceTwins();
  // Brings the playlists here to what all devices together have.
  void ProjectAll();
  void Project(const QString &list);
  void UpdatePreview();

 private:
  LocalPlaylists *playlists_;
  SyncServices services_;
  ScopedPtr<SyncPlaylists> lists_;
  QTimer *process_timer_;
  bool enabled_;
  bool joined_;
  bool loaded_;
  // Whether all playlists were read.
  bool processed_;
  // When old entries were removed last.
  qint64 cleaned_ms_;
  QHash<QString, Content> contents_;
  QSet<QString> dirty_;
  // Another device has changed them while they couldn't be changed here.
  QSet<QString> pending_;
  QHash<QString, int> missing_counts_;
  Preview preview_;
  int missing_;
  int not_synced_;
  SyncDocument::FileStamps stamps_;
  bool changed_;
  bool songs_updated_;     // Songs can have other names than in the items.
  std::array<SyncDocument, SyncPlaylists::kFileCount> documents_;
  std::array<qint64, SyncPlaylists::kFileCount> written_seqs_;
};

#endif  // PLAYLISTSYNCMODULE_H
