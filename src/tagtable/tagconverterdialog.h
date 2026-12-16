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

#ifndef TAGCONVERTERDIALOG_H
#define TAGCONVERTERDIALOG_H

#include <optional>

#include <QDialog>
#include <QList>
#include <QString>

#include "tagformatparser.h"
#include "tagtablemodel.h"

class QComboBox;
class QLabel;
class QTreeWidget;
class QDialogButtonBox;

// The converters of the tag table: tag from file name, file name from tag, and tag from tag, with a preview of the changes.
class TagConverterDialog : public QDialog {
  Q_OBJECT

 public:
  enum class Mode {
    FilenameToTag,
    TagToFilename,
    TagToTag
  };

  explicit TagConverterDialog(const Mode mode, TagTableModel *model, const QList<int> &rows, QWidget *parent = nullptr);

  // The changes for the rows with the current pattern, the values which don't change are left out.
  QList<TagTableModel::Change> Changes() const;

  // The value of a format field for a row, with the extra fields %track2%, %track3%, %track4% and %disc2% which are zero-padded to the number of digits in the name.
  static std::optional<QString> FormatValue(const TagTableModel *model, const int row, const QString &field);

  void accept() override;

 private Q_SLOTS:
  void UpdatePreview();

 private:
  QString SettingsKey() const;
  QString Pattern() const;
  QString TargetField() const;
  TagFormatParser::FilenameCharacters FilenameCharacters() const;

  const Mode mode_;
  TagTableModel *model_;
  const QList<int> rows_;

  QComboBox *combobox_pattern_;
  QComboBox *combobox_target_;
  QComboBox *combobox_characters_;
  QLabel *label_status_;
  QTreeWidget *preview_;
  QDialogButtonBox *button_box_;
};

#endif  // TAGCONVERTERDIALOG_H
