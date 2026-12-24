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

#ifndef SHORTCUTSDIALOG_H
#define SHORTCUTSDIALOG_H

#include <QDialog>
#include <QKeySequence>
#include <QList>
#include <QString>

class QAction;
class QLabel;
class QLineEdit;
class QObject;
class QTreeWidget;
class QWidget;

// An overview of the keyboard shortcuts which can be searched.
// The shortcuts are read from the actions, buttons and shortcuts of the windows, so there is no list to keep up to date.
class ShortcutsDialog : public QDialog {
  Q_OBJECT

 public:
  explicit ShortcutsDialog(QWidget *parent = nullptr);

  class Entry {
   public:
    QString text;
    QList<QKeySequence> keys;
  };

  class Section {
   public:
    QString title;
    QList<Entry> entries;
  };

  // Returns the shortcuts of a window or another widget. Each menu of its menu bar is a section, the other shortcuts are in a section with the title.
  // The shortcuts of other windows with this parent, and of everything in excluded, are left out.
  static QList<Section> SectionsForWidget(const QWidget *widget, const QString &title, const QList<const QObject*> &excluded = QList<const QObject*>());
  static Section SectionForActions(const QList<QAction*> &actions, const QString &title);

  void SetSections(const QList<Section> &sections);

 protected:
  void showEvent(QShowEvent *e) override;

 private Q_SLOTS:
  void FilterChanged(const QString &filter);

 private:
  QLineEdit *filter_;
  QTreeWidget *list_;
  QLabel *label_no_match_;
};

#endif  // SHORTCUTSDIALOG_H
