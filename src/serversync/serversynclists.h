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

#ifndef SERVERSYNCLISTS_H
#define SERVERSYNCLISTS_H

#include <QDialog>
#include <QPointer>
#include <QString>

#include "core/song.h"
#include "serversyncapi.h"
#include "serversyncstate.h"

class QLabel;
class QListWidget;
class QPushButton;
class ServerSync;

// The favorites and playlists of the own server.
class ServerSyncLists : public QDialog {
  Q_OBJECT

 public:
  explicit ServerSyncLists(ServerSync *sync, QWidget *parent = nullptr);

 Q_SIGNALS:
  // The favorites have no ID.
  void OpenPlaylist(const ServerSyncApi::Playlist &playlist, const SongList &songs);

 private Q_SLOTS:
  void Reload();
  void Open();
  void Rename();
  void Delete();
  void UpdateButtons();

 private:
  void ShowResult(const ServerSyncApi::Result &result);

 private:
  QPointer<ServerSync> sync_;
  QListWidget *list_;
  QLabel *label_;
  QPushButton *button_open_;
  QPushButton *button_rename_;
  QPushButton *button_delete_;
  ServerSyncApi::PlaylistList playlists_;
  QList<ServerSyncState::PlaylistCopy> deleted_;
};

#endif  // SERVERSYNCLISTS_H
