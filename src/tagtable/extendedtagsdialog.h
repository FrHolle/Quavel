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

#ifndef EXTENDEDTAGSDIALOG_H
#define EXTENDEDTAGSDIALOG_H

#include <QDialog>
#include <QMap>
#include <QList>
#include <QString>
#include <QStringList>

#include "includes/shared_ptr.h"

class QTableWidget;
class QLabel;
class QPushButton;
class TaggerClient;

// Shows all text tags of the files (like Mp3tag's extended tags), and lets the user add, edit and remove any field.
// Fields with different values in the selected files are shown as <keep> and are not changed unless edited.
// The changes are written to the files when the dialog is accepted.
class ExtendedTagsDialog : public QDialog {
  Q_OBJECT

 public:
  explicit ExtendedTagsDialog(const SharedPtr<TaggerClient> tagger_client, const QStringList &filenames, QWidget *parent = nullptr);

  // Multiple values of a field are shown separated by this, like in Mp3tag.
  static const char kValueSeparator[];

  // The files which were written, to reload them.
  QStringList written_files() const { return written_files_; }

  void accept() override;

  // The common fields which can be added, besides any custom field name.
  static QStringList CommonFields();

 private Q_SLOTS:
  void AddField();
  void RemoveFields();
  void UpdateButtons();

 private:
  void Load();
  void AddRow(const QString &key, const QString &value, const bool keep, const bool is_new);

  const SharedPtr<TaggerClient> tagger_client_;
  const QStringList filenames_;
  QList<QMap<QString, QStringList>> properties_;
  QStringList load_errors_;
  // The fields which were in the files when they were loaded, the ones not in the table anymore are removed.
  QStringList loaded_keys_;
  QStringList written_files_;

  QTableWidget *table_;
  QLabel *label_info_;
  QPushButton *button_add_;
  QPushButton *button_remove_;
};

#endif  // EXTENDEDTAGSDIALOG_H
