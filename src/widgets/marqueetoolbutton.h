/*
 * Strawberry Music Player
 * Copyright 2026, Jonas Kvinge <jonas@jkvinge.net>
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

#ifndef MARQUEETOOLBUTTON_H
#define MARQUEETOOLBUTTON_H

#include <QToolButton>
#include <QElapsedTimer>
#include <QString>

class QEvent;
class QHideEvent;
class QPaintEvent;
class QShowEvent;
class QTimer;

// A tool button with an icon and one line of text, a text which is wider than the maximum width is scrolled, so all of it can be read.
class MarqueeToolButton : public QToolButton {
  Q_OBJECT

 public:
  explicit MarqueeToolButton(QWidget *parent = nullptr);

  // The text is shown as it is, "&" is not a shortcut. Setting the same text again doesn't restart the scrolling.
  void SetMarqueeText(const QString &text, const int max_width);

  bool scrolling() const { return scrolling_; }

  // How far the text is scrolled after the time. Each round starts with a pause, so the start of the text can be read.
  static int ScrollOffset(const qint64 elapsed_msec, const int round_width);

 protected:
  void paintEvent(QPaintEvent *e) override;
  void showEvent(QShowEvent *e) override;
  void hideEvent(QHideEvent *e) override;
  void changeEvent(QEvent *e) override;

 private:
  void UpdateText();
  void UpdateTimer();
  int RoundWidth() const;

  QTimer *timer_;
  QElapsedTimer elapsed_timer_;
  QString text_;
  int max_width_;
  bool scrolling_;
};

#endif  // MARQUEETOOLBUTTON_H
