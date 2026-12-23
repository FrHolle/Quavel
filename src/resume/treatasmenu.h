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

#ifndef TREATASMENU_H
#define TREATASMENU_H

#include <functional>

#include <QMenu>
#include <QString>

#include "includes/shared_ptr.h"
#include "core/song.h"

class QActionGroup;
class ResumeManager;

// The "Treat as" submenu: marks the albums of the selected songs as audiobook, radio play, podcast or music.
class TreatAsMenu : public QMenu {
  Q_OBJECT

 public:
  using SelectedSongs = std::function<SongList()>;

  explicit TreatAsMenu(const SharedPtr<ResumeManager> resume_manager, const SelectedSongs &selected_songs, QWidget *parent = nullptr);

 private:
  void AddMark(const QString &text, const QString &mark);
  void UpdateChecked();

 private:
  SharedPtr<ResumeManager> resume_manager_;
  SelectedSongs selected_songs_;
  QActionGroup *group_;
};

#endif  // TREATASMENU_H
