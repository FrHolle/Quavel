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

#include "tagconverterdialog.h"

#include <algorithm>

#include <QVBoxLayout>
#include <QFormLayout>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QHeaderView>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QScreen>

#include "core/settings.h"

#include "tagformatparser.h"

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr char kSettingsGroup[] = "TagTableConverter";
constexpr int kMaxHistory = 15;
}  // namespace

TagConverterDialog::TagConverterDialog(const Mode mode, TagTableModel *model, const QList<int> &rows, QWidget *parent)
    : QDialog(parent),
      mode_(mode),
      model_(model),
      rows_(rows),
      combobox_pattern_(new QComboBox(this)),
      combobox_target_(nullptr),
      combobox_characters_(nullptr),
      label_status_(new QLabel(this)),
      preview_(new QTreeWidget(this)),
      button_box_(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this)) {

  QVBoxLayout *layout = new QVBoxLayout(this);
  QFormLayout *form = new QFormLayout;
  layout->addLayout(form);

  QStringList default_patterns;
  switch (mode_) {
    case Mode::FilenameToTag:
      setWindowTitle(tr("Converter: Filename - Tag"));
      default_patterns << u"%track% - %artist% - %title%"_s << u"%artist% - %title%"_s << u"%track% %title%"_s << u"%artist%/%album%/%track% - %title%"_s;
      break;
    case Mode::TagToFilename:
      setWindowTitle(tr("Converter: Tag - Filename"));
      default_patterns << u"%track2% - %artist% - %title%"_s << u"%artist% - %title%"_s << u"%track2% %title%"_s;
      break;
    case Mode::TagToTag:
      setWindowTitle(tr("Converter: Tag - Tag"));
      default_patterns << u"%title% (%year%)"_s << u"%artist%"_s;
      combobox_target_ = new QComboBox(this);
      for (const QString &field : TagTableModel::EditableFields()) {
        if (field == "filename"_L1) continue;
        combobox_target_->addItem(TagTableModel::FieldTitle(field), field);
      }
      form->addRow(tr("Field:"), combobox_target_);
      break;
  }

  combobox_pattern_->setEditable(true);
  combobox_pattern_->setInsertPolicy(QComboBox::NoInsert);
  combobox_pattern_->setMinimumWidth(420);

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  QStringList history = s.value(SettingsKey()).toStringList();
  if (combobox_target_) {
    const int target_index = combobox_target_->findData(s.value(SettingsKey() + u"_target"_s).toString());
    if (target_index >= 0) combobox_target_->setCurrentIndex(target_index);
  }
  s.endGroup();
  for (const QString &pattern : std::as_const(default_patterns)) {
    if (!history.contains(pattern)) history << pattern;
  }
  combobox_pattern_->addItems(history);
  combobox_pattern_->setCurrentIndex(0);
  form->addRow(tr("Format string:"), combobox_pattern_);

  if (mode_ == Mode::TagToFilename) {
    combobox_characters_ = new QComboBox(this);
    combobox_characters_->addItem(tr("Similar characters (꞉ ？ ∕)"), static_cast<int>(TagFormatParser::FilenameCharacters::Similar));
    combobox_characters_->addItem(tr("Simple characters (- instead of : and /, ? is dropped)"), static_cast<int>(TagFormatParser::FilenameCharacters::Ascii));
    combobox_characters_->addItem(tr("Underscores (_)"), static_cast<int>(TagFormatParser::FilenameCharacters::Underscore));
    combobox_characters_->setCurrentIndex(combobox_characters_->findData(static_cast<int>(TagFormatParser::LoadFilenameCharacters())));
    form->addRow(tr("Replace special characters with:"), combobox_characters_);
    QLabel *label_characters = new QLabel(tr("Older car radios and simple MP3 players may not display the similar characters, use the simple characters for them. The selection is also used for file names edited in the tag table."), this);
    label_characters->setWordWrap(true);
    layout->addWidget(label_characters);
  }

  QStringList placeholders;
  for (const QString &field : TagTableModel::FormatFields()) {
    placeholders << u'%' + field + u'%';
  }
  QString help = tr("Placeholders: %1").arg(placeholders.join(u' '));
  if (mode_ == Mode::FilenameToTag) {
    help += u"<br>"_s + tr("%dummy% ignores a part of the file name, \"/\" matches directories like %artist%/%album%/%title%.");
  }
  else {
    help += u"<br>"_s + tr("%track2%, %track3% and %track4% are zero-padded to two, three or four digits, %disc2% to two digits, %% is a percent sign.");
    QStringList functions;
    for (const QString &function : TagFormatParser::FunctionNames()) functions << u'$' + function;
    help += u"<br>"_s + tr("Functions: %1, like $if(%disc%,%disc%-)$num(%track%,2). Text in single quotes is taken as it is, $$ is a dollar sign.").arg(functions.join(u' '));
  }
  QLabel *label_help = new QLabel(help.toHtmlEscaped().replace(u"&lt;br&gt;"_s, u"<br>"_s), this);
  label_help->setWordWrap(true);
  label_help->setTextFormat(Qt::RichText);
  layout->addWidget(label_help);

  preview_->setColumnCount(2);
  preview_->setHeaderLabels(QStringList() << tr("Old") << tr("New"));
  preview_->setRootIsDecorated(false);
  preview_->setAlternatingRowColors(true);
  preview_->header()->setSectionResizeMode(QHeaderView::Stretch);
  preview_->setMinimumSize(700, 160);
  layout->addWidget(preview_);
  layout->addWidget(label_status_);
  layout->addWidget(button_box_);

  QObject::connect(button_box_, &QDialogButtonBox::accepted, this, &TagConverterDialog::accept);
  QObject::connect(button_box_, &QDialogButtonBox::rejected, this, &TagConverterDialog::reject);
  QObject::connect(combobox_pattern_, &QComboBox::editTextChanged, this, &TagConverterDialog::UpdatePreview);
  if (combobox_target_) {
    QObject::connect(combobox_target_, &QComboBox::currentIndexChanged, this, &TagConverterDialog::UpdatePreview);
  }
  if (combobox_characters_) {
    QObject::connect(combobox_characters_, &QComboBox::currentIndexChanged, this, &TagConverterDialog::UpdatePreview);
  }

  UpdatePreview();

  // Without a size the height is limited to a part of the screen, which cuts off the wrapped texts.
  const QSize size_hint = sizeHint();
  resize(size_hint.width(), std::max(size_hint.height(), std::min(size_hint.height() + 140, screen()->availableGeometry().height() * 9 / 10)));

}

QString TagConverterDialog::SettingsKey() const {

  switch (mode_) {
    case Mode::FilenameToTag: return u"filename_to_tag"_s;
    case Mode::TagToFilename: return u"tag_to_filename"_s;
    case Mode::TagToTag: return u"tag_to_tag"_s;
  }
  return QString();

}

QString TagConverterDialog::Pattern() const {
  return combobox_pattern_->currentText();
}

QString TagConverterDialog::TargetField() const {
  return combobox_target_ ? combobox_target_->currentData().toString() : QString();
}

TagFormatParser::FilenameCharacters TagConverterDialog::FilenameCharacters() const {
  return combobox_characters_ ? static_cast<TagFormatParser::FilenameCharacters>(combobox_characters_->currentData().toInt()) : TagFormatParser::LoadFilenameCharacters();
}

std::optional<QString> TagConverterDialog::FormatValue(const TagTableModel *model, const int row, const QString &field) {

  if (field == "track2"_L1 || field == "track3"_L1 || field == "track4"_L1 || field == "disc2"_L1) {
    const QString value = model->Value(row, field.chopped(1));
    return value.isEmpty() ? QString() : value.rightJustified(field.back().digitValue(), u'0');
  }
  if (!TagTableModel::FormatFields().contains(field)) return std::nullopt;
  return model->Value(row, field);

}

QList<TagTableModel::Change> TagConverterDialog::Changes() const {

  QList<TagTableModel::Change> changes;
  const QString pattern = Pattern();
  if (pattern.isEmpty()) return changes;

  for (const int row : rows_) {
    switch (mode_) {
      case Mode::FilenameToTag:{
        const QString filepath = model_->entry(row).current.url().toLocalFile();
        const auto values = TagFormatParser::ParseFilename(pattern, filepath);
        if (!values) continue;
        for (auto it = values->constBegin(); it != values->constEnd(); ++it) {
          if (it.key() == "filename"_L1 || !TagTableModel::EditableFields().contains(it.key())) continue;
          changes << TagTableModel::Change{row, it.key(), it.value()};
        }
        break;
      }
      case Mode::TagToFilename:{
        const QString name = TagFormatParser::SanitizeFilename(TagFormatParser::Format(pattern, [this, row](const QString &field) { return FormatValue(model_, row, field); }), FilenameCharacters());
        if (!name.isEmpty()) changes << TagTableModel::Change{row, u"filename"_s, name};
        break;
      }
      case Mode::TagToTag:{
        const QString value = TagFormatParser::Format(pattern, [this, row](const QString &field) { return FormatValue(model_, row, field); });
        changes << TagTableModel::Change{row, TargetField(), value};
        break;
      }
    }
  }

  return changes;

}

void TagConverterDialog::UpdatePreview() {

  preview_->clear();

  const QString pattern = Pattern();
  const bool valid = mode_ == Mode::FilenameToTag ? TagFormatParser::IsValidPattern(pattern, TagTableModel::EditableFields()) : !pattern.isEmpty();

  int matched = 0;
  if (valid) {
    const QList<TagTableModel::Change> changes = Changes();
    QList<int> changed_rows;
    for (const TagTableModel::Change &change : changes) {
      if (!changed_rows.contains(change.row)) changed_rows << change.row;
    }
    matched = static_cast<int>(changed_rows.count());

    for (const int row : rows_) {
      QStringList old_values;
      QStringList new_values;
      for (const TagTableModel::Change &change : changes) {
        if (change.row != row) continue;
        const QString title = TagTableModel::FieldTitle(change.field);
        old_values << title + u": "_s + model_->Value(row, change.field);
        new_values << title + u": "_s + change.value;
      }
      QTreeWidgetItem *item = new QTreeWidgetItem(preview_);
      if (mode_ == Mode::FilenameToTag) {
        item->setText(0, model_->Value(row, u"filename"_s));
        item->setText(1, new_values.isEmpty() ? tr("(no match)") : new_values.join(u"  |  "_s));
      }
      else {
        item->setText(0, old_values.join(u"  |  "_s));
        item->setText(1, new_values.join(u"  |  "_s));
      }
    }
  }

  if (!valid) {
    label_status_->setText(mode_ == Mode::FilenameToTag ? tr("The format string needs at least one known placeholder like %title%.") : tr("Enter a format string."));
  }
  else {
    label_status_->setText(tr("%1 of %2 files will be changed.").arg(matched).arg(rows_.count()));
  }

  button_box_->button(QDialogButtonBox::Ok)->setEnabled(valid && matched > 0);

}

void TagConverterDialog::accept() {

  // Remember the pattern at the top of the history.
  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  QStringList history = s.value(SettingsKey()).toStringList();
  history.removeAll(Pattern());
  history.prepend(Pattern());
  while (history.count() > kMaxHistory) history.removeLast();
  s.setValue(SettingsKey(), history);
  if (combobox_target_) s.setValue(SettingsKey() + u"_target"_s, TargetField());
  s.endGroup();
  if (combobox_characters_) TagFormatParser::SaveFilenameCharacters(FilenameCharacters());

  QDialog::accept();

}
