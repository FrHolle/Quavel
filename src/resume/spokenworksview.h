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

#ifndef SPOKENWORKSVIEW_H
#define SPOKENWORKSVIEW_H

#include <QWidget>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QSet>
#include <QString>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "covermanager/albumcoverloaderresult.h"
#include "spokenworks.h"

class QContextMenuEvent;
class QLabel;
class QLineEdit;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;
class AlbumCoverLoader;
class CollectionBackend;
class ResumeManager;

// The "Audiobooks" tab: the works in progress to continue, and below them all audiobooks, radio plays and podcasts of the collection.
class SpokenWorksView : public QWidget {
  Q_OBJECT

 public:
  explicit SpokenWorksView(const SharedPtr<CollectionBackend> collection_backend, const SharedPtr<AlbumCoverLoader> albumcover_loader, const SharedPtr<ResumeManager> resume_manager, QWidget *parent = nullptr);

  // The second line of a work, like "Author · 12 chapters · 3:12:05 of 6:46:43 (47%)".
  static QString Details(const SpokenWork &work);
  static QString MissingDetails(const MissingWork &work);

 Q_SIGNALS:
  void OpenSettings();

 protected:
  void showEvent(QShowEvent *e) override;

 private Q_SLOTS:
  // Reads the works from the collection, when the tab is visible.
  void Reload();
  void GotSongs(const SongList &songs, const int id);
  void AlbumCoverLoaded(const quint64 id, const AlbumCoverLoaderResult &result);
  void UpdateItems();
  void Activated(QTreeWidgetItem *item);
  void ShowMenu(const QPoint &pos);

 private:
  void ScheduleReload();
  const SpokenWork *WorkOfItem(const QTreeWidgetItem *item) const;
  QTreeWidgetItem *AddSection(const QString &title);
  void AddWork(QTreeWidgetItem *section, const int index);
  void AddMissingWork(QTreeWidgetItem *section, const int index);
  QIcon CoverIcon(const QString &key, const Song &song);
  const MissingWork *MissingWorkOfItem(const QTreeWidgetItem *item) const;
  // Key of the work of the item, to select it again after an update.
  QString KeyOfItem(const QTreeWidgetItem *item) const;
  void Continue(const SpokenWork &work);
  void SetState(const SpokenWork &work, const QString &state);
  void SetRecordState(ResumeRecord record, const QString &state);

 private:
  SharedPtr<CollectionBackend> collection_backend_;
  SharedPtr<AlbumCoverLoader> albumcover_loader_;
  SharedPtr<ResumeManager> resume_manager_;
  QLineEdit *search_;
  QTreeWidget *tree_;
  QLabel *empty_label_;
  QTimer *reload_timer_;
  QTimer *update_timer_;
  QList<SpokenWork> works_;
  // Works of the songs whose files are gone, and the keys of all others, to find the missing works.
  QList<SpokenWork> unavailable_works_;
  QSet<QString> keys_;
  QList<MissingWork> missing_works_;
  QIcon icon_nocover_;
  QHash<QString, QIcon> covers_;
  QHash<quint64, QString> cover_tasks_;
  bool needs_reload_;
  bool loaded_;
};

#endif  // SPOKENWORKSVIEW_H
