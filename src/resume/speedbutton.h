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

class QActionGroup;
class ResumeManager;

// Shows and changes the playback speed of an audiobook, radio play or podcast in the player controls, hidden for music.
class SpeedButton : public QToolButton {
  Q_OBJECT

 public:
  explicit SpeedButton(const SharedPtr<ResumeManager> resume_manager, QWidget *parent = nullptr);

  // The speed with up to two decimals in the current language, like "1.25×".
  static QString SpeedText(const double speed);

 private Q_SLOTS:
  void SpeedChanged(const double speed);
  void ChooseSpeed();

 private:
  SharedPtr<ResumeManager> resume_manager_;
  QActionGroup *group_;
};

#endif  // SPEEDBUTTON_H
