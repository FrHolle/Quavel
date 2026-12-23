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

#ifndef RESUMEPROMPTBAR_H
#define RESUMEPROMPTBAR_H

#include <QFrame>
#include <QString>

class QLabel;
class QPushButton;
class QTimer;
class ResumeManager;

// Asks "Continue at 1:23:45?" above the playlist, without stealing the focus.
class ResumePromptBar : public QFrame {
  Q_OBJECT

 public:
  explicit ResumePromptBar(ResumeManager *resume_manager, QWidget *parent = nullptr);

  // The question, a track title that repeats the title of the work is left out.
  static QString Question(const QString &work_title, const QString &track_title, const qint64 position_ms);

 private Q_SLOTS:
  void Start(const QString &work_title, const QString &track_title, const qint64 position_ms);
  void UpdateCountdown();

 private:
  QLabel *label_;
  QPushButton *button_continue_;
  QPushButton *button_restart_;
  QTimer *countdown_timer_;
  int seconds_left_;
};

#endif  // RESUMEPROMPTBAR_H
