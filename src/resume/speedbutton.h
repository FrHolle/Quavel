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

#ifndef SPEEDBUTTON_H
#define SPEEDBUTTON_H

#include <QString>
#include <QToolButton>

#include "includes/shared_ptr.h"
#include "resumemanager.h"

class QAction;
class QActionGroup;
class QMenu;

// Shows and changes the playback speed in the player controls, with the speeds for music, or for an audiobook, radio play or podcast.
// When music isn't played at normal speed, the button is highlighted and a click goes back to normal speed.
class SpeedButton : public QToolButton {
  Q_OBJECT

 public:
  // The menu is also the one in the menu bar, the speeds are added after its actions.
  explicit SpeedButton(const SharedPtr<ResumeManager> resume_manager, QMenu *menu, QWidget *parent = nullptr);

  // The speed with up to two decimals in the current language, like "1.25×".
  static QString SpeedText(const double speed);
  // Says what the speed is for, or why it can't be changed.
  static QString ToolTipText(const ResumeManager::SpeedLimit limit, const bool work, const double speed);

 private Q_SLOTS:
  void SpeedChanged(const double speed);
  void ChooseSpeed();

 private:
  void AddSpeeds(const bool work);

 private:
  SharedPtr<ResumeManager> resume_manager_;
  QMenu *menu_;
  QActionGroup *group_;
  QAction *action_other_;
  bool work_;
};

#endif  // SPEEDBUTTON_H
