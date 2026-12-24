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

#ifndef TAGCOVERTAB_H
#define TAGCOVERTAB_H

#include <QWidget>
#include <QList>
#include <QImage>
#include <QString>

class QAction;
class QCheckBox;
class QLabel;
class QResizeEvent;

// The tab with the cover of the selected files in the tag table. The tag table handles the actions, this is only the widgets.
class TagCoverTab : public QWidget {
  Q_OBJECT

 public:
  // An action which is null is a gap between the buttons.
  explicit TagCoverTab(const QList<QAction*> &actions, QWidget *parent = nullptr);

  // The label with the image, the tag table handles its context menu and the images dropped on it.
  QLabel *cover() const { return label_cover_; }

  // Where a new cover is saved.
  bool embed() const;
  bool cover_file() const;
  void SetTargets(const bool embed, const bool cover_file);

  void SetCover(const QImage &image, const QString &text, const QString &info);

 protected:
  bool event(QEvent *e) override;
  bool eventFilter(QObject *o, QEvent *e) override;
  void resizeEvent(QResizeEvent *e) override;

 private:
  void ScaleCover();

  QLabel *label_cover_;
  QLabel *label_info_;
  QCheckBox *checkbox_embed_;
  QCheckBox *checkbox_file_;
  QImage image_;
};

#endif  // TAGCOVERTAB_H
