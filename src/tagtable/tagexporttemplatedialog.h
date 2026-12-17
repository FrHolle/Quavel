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

#ifndef TAGEXPORTTEMPLATEDIALOG_H
#define TAGEXPORTTEMPLATEDIALOG_H

#include <QDialog>
#include <QList>
#include <QString>

#include "tagexport.h"

class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class TagTableModel;

// Edits the export templates and selects the one to export with, with a preview of the first files.
class TagExportTemplateDialog : public QDialog {
  Q_OBJECT

 public:
  explicit TagExportTemplateDialog(const TagTableModel *model, const QList<int> &rows, QWidget *parent = nullptr);

  // The selected template, after the dialog was accepted.
  TagExport::Template SelectedTemplate() const;

  void accept() override;

  // The number of files shown in the preview.
  static constexpr int kPreviewRows = 5;

 private Q_SLOTS:
  void TemplateSelected(const int index);
  void TemplateEdited();
  void NewTemplate();
  void DeleteTemplate();
  void ResetTemplates();
  void UpdatePreview();

 private:
  void FillTemplates(const int current);

  const TagTableModel *model_;
  const QList<int> rows_;
  QList<TagExport::Template> templates_;
  QComboBox *combobox_templates_;
  QLineEdit *lineedit_name_;
  QLineEdit *lineedit_extension_;
  QComboBox *combobox_escape_;
  QPlainTextEdit *textedit_template_;
  QPlainTextEdit *textedit_preview_;
  QPushButton *button_delete_;
  bool updating_;
};

#endif  // TAGEXPORTTEMPLATEDIALOG_H
