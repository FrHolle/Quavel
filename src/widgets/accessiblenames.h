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

#ifndef ACCESSIBLENAMES_H
#define ACCESSIBLENAMES_H

#include <QObject>
#include <QString>

class QEvent;
class QWidget;

// Names for screen readers of the buttons which only have an icon, and of the lists and fields without a label.
class AccessibleNames : public QObject {
  Q_OBJECT

 public:
  explicit AccessibleNames(QObject *parent = nullptr);

  // Uses the tooltips as names for the buttons in the widget which have neither a text nor a name, also when the tooltip is changed later.
  // The buttons to close the tabs are added later, these get their name when they are shown.
  void UseToolTips(QWidget *widget);

  // Sets the name of the widget with this object name, the object name can be preceded by the ones of parents: "FileView/back".
  // When the widget gives the focus to another one, that one gets the name too. A name which is already set is kept.
  static bool SetName(const QWidget *root, const QString &path, const QString &name);

  static void SetMainWindowNames(const QWidget *main_window);

  bool eventFilter(QObject *object, QEvent *e) override;

 private:
  void UseToolTip(QObject *object);
};

#endif  // ACCESSIBLENAMES_H
