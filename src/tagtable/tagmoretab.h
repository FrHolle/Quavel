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

#ifndef TAGMORETAB_H
#define TAGMORETAB_H

#include <QWidget>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

class QComboBox;
class QGroupBox;
class QLabel;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;
class TagTableModel;

// The tab with everything else of the selected files in the tag table: the fields which are used less often, all text tags of the files,
// the version of the ID3v2 tag, the details of the files and the play statistics. The changes go to the model like the fields.
class TagMoreTab : public QWidget {
  Q_OBJECT

 public:
  // The fields are created by the tag table, and shown at the top.
  explicit TagMoreTab(TagTableModel *model, QWidget *fields, QWidget *parent = nullptr);

  void SetRows(const QList<int> &rows);
  // Takes over the text of a cell which is still being edited.
  void Commit();
  bool IsEditing() const;

  // Adds the text tag to the table, its value can be edited then. Returns why it can't be added, or an empty string.
  QString AddField(const QString &key);

  // The tag names which can be chosen when adding one, any other name can be entered too.
  static QStringList CommonFields();
  // The lyrics have their own tab, they are not text tags to edit by hand.
  static bool IsLyricsKey(const QString &key);

 private Q_SLOTS:
  void AskForField();
  void RemoveFields();
  void ItemChanged(QTableWidgetItem *item);
  void SetId3v2Version(const int index);
  void ResetStatistics();
  void UpdateButtons();

 private:
  void UpdateTags();
  void UpdateDetails();
  void UpdateStatistics();
  void AddRow(const QString &key, const QString &value, const bool keep, const bool modified, const bool removed);
  QStringList SelectedKeys() const;

  TagTableModel *model_;
  QTableWidget *table_;
  QPushButton *button_remove_;
  QLabel *label_id3v2_;
  QComboBox *combobox_id3v2_;
  QLabel *label_details_;
  QLabel *label_statistics_;
  QPushButton *button_reset_statistics_;
  QList<int> rows_;
  // Added tags without a value, they are only in the table.
  QStringList new_keys_;
  bool updating_;
};

#endif  // TAGMORETAB_H
