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

#ifndef CHANGELOGDIALOG_H
#define CHANGELOGDIALOG_H

#include <QDialog>
#include <QString>

class QWidget;

// Shows the file Changelog, which is part of the resources, with the newest version first.
class ChangelogDialog : public QDialog {
  Q_OBJECT

 public:
  explicit ChangelogDialog(QWidget *parent = nullptr);

  // Returns the text of the file Changelog as HTML: the versions and the groups are headings, the changes are lists.
  static QString ToHtml(const QString &changelog);
};

#endif  // CHANGELOGDIALOG_H
