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

#include "tagexporttemplatedialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QFontDatabase>

#include "tagexport.h"
#include "plaintextmessagebox.h"
#include "tagformatparser.h"

using namespace Qt::Literals::StringLiterals;

TagExportTemplateDialog::TagExportTemplateDialog(const TagTableModel *model, const QList<int> &rows, QWidget *parent)
    : QDialog(parent),
      model_(model),
      rows_(rows),
      templates_(TagExport::LoadTemplates()),
      combobox_templates_(new QComboBox(this)),
      lineedit_name_(new QLineEdit(this)),
      lineedit_extension_(new QLineEdit(this)),
      combobox_escape_(new QComboBox(this)),
      textedit_template_(new QPlainTextEdit(this)),
      textedit_preview_(new QPlainTextEdit(this)),
      button_delete_(new QPushButton(tr("Delete"), this)),
      updating_(false) {

  setWindowTitle(tr("Export with template"));
  resize(820, 640);

  QVBoxLayout *layout = new QVBoxLayout(this);

  QHBoxLayout *templates_layout = new QHBoxLayout;
  templates_layout->addWidget(new QLabel(tr("Template:"), this));
  templates_layout->addWidget(combobox_templates_, 1);
  QPushButton *button_new = new QPushButton(tr("New"), this);
  QPushButton *button_reset = new QPushButton(tr("Restore defaults"), this);
  button_reset->setToolTip(tr("Adds the templates which come with Quavel again, the own templates are kept."));
  templates_layout->addWidget(button_new);
  templates_layout->addWidget(button_delete_);
  templates_layout->addWidget(button_reset);
  layout->addLayout(templates_layout);

  QFormLayout *form = new QFormLayout;
  form->addRow(tr("Name:"), lineedit_name_);
  lineedit_extension_->setMaxLength(16);
  form->addRow(tr("File extension:"), lineedit_extension_);
  combobox_escape_->addItem(tr("Values as they are"), static_cast<int>(TagExport::Escape::None));
  combobox_escape_->addItem(tr("HTML / XML"), static_cast<int>(TagExport::Escape::Html));
  combobox_escape_->addItem(tr("CSV"), static_cast<int>(TagExport::Escape::Csv));
  combobox_escape_->addItem(tr("JSON"), static_cast<int>(TagExport::Escape::Json));
  combobox_escape_->setToolTip(tr("How the values of the tags are written, so a tag with \"<\" or a quote doesn't break the file. The text of the template is never changed."));
  form->addRow(tr("Escape values:"), combobox_escape_);
  layout->addLayout(form);

  const QFont fixed_font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  textedit_template_->setFont(fixed_font);
  textedit_template_->setLineWrapMode(QPlainTextEdit::NoWrap);
  layout->addWidget(textedit_template_, 2);

  QLabel *label_help = new QLabel(tr("The text before $loop() is written once at the start, the text between $loop() and $loopend() for each file, the text after $loopend() once at the end. "
                                     "Placeholders and functions like in the converters, and %_counter%, %_path%, %_directory%, %_filename%, %_total%, %_date%, %_title%."), this);
  label_help->setWordWrap(true);
  label_help->setTextFormat(Qt::PlainText);
  layout->addWidget(label_help);

  layout->addWidget(new QLabel(tr("Preview of the first %n file(s):", "", static_cast<int>(std::min<qsizetype>(rows_.count(), kPreviewRows))), this));
  textedit_preview_->setReadOnly(true);
  textedit_preview_->setFont(fixed_font);
  textedit_preview_->setLineWrapMode(QPlainTextEdit::NoWrap);
  layout->addWidget(textedit_preview_, 1);

  QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
  QPushButton *button_export = buttons->addButton(tr("Export..."), QDialogButtonBox::AcceptRole);
  button_export->setDefault(true);
  layout->addWidget(buttons);

  QObject::connect(buttons, &QDialogButtonBox::accepted, this, &TagExportTemplateDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected, this, &TagExportTemplateDialog::reject);
  QObject::connect(button_new, &QPushButton::clicked, this, &TagExportTemplateDialog::NewTemplate);
  QObject::connect(button_delete_, &QPushButton::clicked, this, &TagExportTemplateDialog::DeleteTemplate);
  QObject::connect(button_reset, &QPushButton::clicked, this, &TagExportTemplateDialog::ResetTemplates);
  QObject::connect(combobox_templates_, &QComboBox::currentIndexChanged, this, &TagExportTemplateDialog::TemplateSelected);
  QObject::connect(lineedit_name_, &QLineEdit::textEdited, this, &TagExportTemplateDialog::TemplateEdited);
  QObject::connect(lineedit_extension_, &QLineEdit::textEdited, this, &TagExportTemplateDialog::TemplateEdited);
  QObject::connect(combobox_escape_, &QComboBox::currentIndexChanged, this, &TagExportTemplateDialog::TemplateEdited);
  QObject::connect(textedit_template_, &QPlainTextEdit::textChanged, this, &TagExportTemplateDialog::TemplateEdited);

  if (templates_.isEmpty()) templates_ = TagExport::DefaultTemplates();
  FillTemplates(0);

}

void TagExportTemplateDialog::FillTemplates(const int current) {

  updating_ = true;
  combobox_templates_->clear();
  for (const TagExport::Template &export_template : std::as_const(templates_)) {
    combobox_templates_->addItem(export_template.name);
  }
  updating_ = false;
  combobox_templates_->setCurrentIndex(-1);
  combobox_templates_->setCurrentIndex(std::clamp(current, 0, static_cast<int>(templates_.count()) - 1));

}

void TagExportTemplateDialog::TemplateSelected(const int index) {

  if (updating_) return;
  updating_ = true;
  const bool valid = index >= 0 && index < templates_.count();
  const TagExport::Template export_template = valid ? templates_.at(index) : TagExport::Template();
  lineedit_name_->setText(export_template.name);
  lineedit_extension_->setText(export_template.extension);
  combobox_escape_->setCurrentIndex(std::max(0, combobox_escape_->findData(static_cast<int>(export_template.escape))));
  textedit_template_->setPlainText(export_template.text);
  lineedit_name_->setEnabled(valid);
  lineedit_extension_->setEnabled(valid);
  combobox_escape_->setEnabled(valid);
  textedit_template_->setEnabled(valid);
  button_delete_->setEnabled(valid);
  updating_ = false;
  UpdatePreview();

}

void TagExportTemplateDialog::TemplateEdited() {

  if (updating_) return;
  const int index = combobox_templates_->currentIndex();
  if (index < 0 || index >= templates_.count()) return;
  TagExport::Template &export_template = templates_[index];
  export_template.name = lineedit_name_->text();
  export_template.extension = lineedit_extension_->text().trimmed();
  export_template.escape = static_cast<TagExport::Escape>(combobox_escape_->currentData().toInt());
  export_template.text = textedit_template_->toPlainText();
  if (combobox_templates_->itemText(index) != export_template.name) combobox_templates_->setItemText(index, export_template.name);
  UpdatePreview();

}

void TagExportTemplateDialog::NewTemplate() {

  templates_ << TagExport::Template{tr("New template"), u"txt"_s, TagExport::Escape::None, u"$loop()%artist% - %title%\n$loopend()"_s};
  FillTemplates(static_cast<int>(templates_.count()) - 1);
  lineedit_name_->setFocus();
  lineedit_name_->selectAll();

}

void TagExportTemplateDialog::DeleteTemplate() {

  const int index = combobox_templates_->currentIndex();
  if (index < 0 || index >= templates_.count()) return;
  if (PlainTextMessageBox::Question(this, windowTitle(), tr("Delete the template \"%1\"?").arg(templates_.at(index).name), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
  templates_.removeAt(index);
  TagExport::SaveTemplates(templates_);
  FillTemplates(index);

}

void TagExportTemplateDialog::ResetTemplates() {

  const QList<TagExport::Template> defaults = TagExport::DefaultTemplates();
  for (const TagExport::Template &default_template : defaults) {
    const bool exists = std::any_of(templates_.cbegin(), templates_.cend(), [&default_template](const TagExport::Template &export_template) { return export_template.name == default_template.name; });
    if (!exists) templates_ << default_template;
  }
  FillTemplates(combobox_templates_->currentIndex());

}

void TagExportTemplateDialog::UpdatePreview() {

  const int index = combobox_templates_->currentIndex();
  if (index < 0 || index >= templates_.count()) {
    textedit_preview_->clear();
    return;
  }
  textedit_preview_->setPlainText(TagExport::ToTemplate(model_, rows_.mid(0, kPreviewRows), templates_.at(index), tr("Tag table")));

}

TagExport::Template TagExportTemplateDialog::SelectedTemplate() const {

  const int index = combobox_templates_->currentIndex();
  return index >= 0 && index < templates_.count() ? templates_.at(index) : TagExport::Template();

}

void TagExportTemplateDialog::accept() {

  const int index = combobox_templates_->currentIndex();
  if (index < 0 || index >= templates_.count()) return;
  if (templates_.at(index).name.trimmed().isEmpty()) {
    QMessageBox::warning(this, windowTitle(), tr("The template needs a name."));
    return;
  }
  // The templates are kept also when the export is cancelled in the file dialog.
  TagExport::SaveTemplates(templates_);
  QDialog::accept();

}
