/*
 * Strawberry Music Player
 * This file was part of Clementine.
 * Copyright 2010, David Sansome <me@davidsansome.com>
 * Copyright 2018-2026, Jonas Kvinge <jonas@jkvinge.net>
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

#ifndef COLLECTIONVIEW_H
#define COLLECTIONVIEW_H

#include "config.h"

#include <QObject>
#include <QString>
#include <QStringList>

#include "includes/scoped_ptr.h"
#include "includes/shared_ptr.h"
#include "core/song.h"
#include "collectiontreeview.h"

class QWidget;
class QMenu;
class QAction;

class TaskManager;
class TaggerClient;
class CollectionManager;
class CollectionBackend;
class DeviceManager;
class OrganizeDialog;
class ResumeManager;
class TreatAsMenu;

class CollectionView : public CollectionTreeView {
  Q_OBJECT

 public:
  explicit CollectionView(QWidget *parent = nullptr);
  ~CollectionView() override;

  void Init(const SharedPtr<TaskManager> task_manager,
            const SharedPtr<TaggerClient> tagger_client,
            const SharedPtr<CollectionManager> collection,
            const SharedPtr<DeviceManager> device_manager);

  // Needed for the "Treat album as" menu, set before the context menu is shown.
  void SetResumeManager(const SharedPtr<ResumeManager> resume_manager) { resume_manager_ = resume_manager; }

  int TotalArtists() const { return total_artist_count_; }
  int TotalAlbums() const { return total_album_count_; }

  static QStringList OtherArtistsOfAlbum(const SongList &selected_songs, const SongList &album_songs);

 public Q_SLOTS:
  void TotalArtistCountUpdated(const int count);
  void TotalAlbumCountUpdated(const int count);
  void ReloadSettings();

 Q_SIGNALS:
  void ShowSettingsDialog();

  void TotalArtistCountUpdated_();
  void TotalAlbumCountUpdated_();
  void Error(const QString &error);
  // Opens the songs in the tag table of the main window, so there is only one tag table for the collection and the playlists.
  void OpenInTagTable(const SongList &songs);
  void EditLyricsInTagTable(const SongList &songs);

 protected:
  QString EmptyTitleText() const override;
  QString EmptyText() const override;
  void EmptyClicked() override;
  void AddContextMenuActions(QMenu *menu) override;
  void UpdateContextMenuActions(const bool has_selection) override;

 private Q_SLOTS:
  void Organize();
  void CopyToDevice();
  void EditLyrics();
  void EditInTagTable();
  void RescanSongs();
  void ShowInBrowser();
  void ShowInVarious();
  void NoShowInVarious();
  void Delete();
  void DeleteFilesFinished(const SongList &songs_with_errors, const QStringList &log);

 private:
  void SetShowInVarious(const bool on);

 private:
  SharedPtr<TaskManager> task_manager_;
  SharedPtr<TaggerClient> tagger_client_;
  SharedPtr<DeviceManager> device_manager_;
  SharedPtr<CollectionManager> collection_;

  SharedPtr<CollectionBackend> backend_;
  SharedPtr<ResumeManager> resume_manager_;

  int total_artist_count_;
  int total_album_count_;

  QAction *action_organize_;
  QAction *action_copy_to_device_;
  QAction *action_edit_lyrics_;
  QAction *action_edit_tag_table_;
  QAction *action_rescan_songs_;
  QAction *action_show_in_browser_;
  QMenu *tags_menu_;
  QMenu *file_menu_;
  TreatAsMenu *treat_as_menu_;
  QAction *action_show_in_various_;
  QAction *action_no_show_in_various_;
  QAction *action_delete_files_;

  ScopedPtr<OrganizeDialog> organize_dialog_;
  // Copying to a device has its own dialog without the collection backend, so the paths in the collection are not changed to the device when the original files are deleted.
  ScopedPtr<OrganizeDialog> copy_to_device_dialog_;

  bool delete_files_;
};

#endif  // COLLECTIONVIEW_H
