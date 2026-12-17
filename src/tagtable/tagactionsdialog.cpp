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

#include "tagactionsdialog.h"
#include "plaintextmessagebox.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGridLayout>
#include <QComboBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSet>

using namespace Qt::Literals::StringLiterals;
using TagActions::Action;
using TagActions::Group;
using TagActions::Type;
using TagActions::CaseMode;

TagActionEditDialog::TagActionEditDialog(const Action &action, QWidget *parent)
    : QDialog(parent),
      combobox_type_(new QComboBox(this)),
      combobox_field_(new QComboBox(this)),
      label_search_(new QLabel(tr("Search:"), this)),
      lineedit_search_(new QLineEdit(this)),
      label_replace_(new QLabel(tr("Replace with:"), this)),
      lineedit_replace_(new QLineEdit(this)),
      checkbox_case_sensitive_(new QCheckBox(tr("Case sensitive"), this)),
      label_case_mode_(new QLabel(tr("Case:"), this)),
      combobox_case_mode_(new QComboBox(this)),
      label_format_(new QLabel(tr("Format string:"), this)),
      lineedit_format_(new QLineEdit(this)),
      label_hint_(new QLabel(this)),
      button_box_(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this)) {

  setWindowTitle(tr("Action"));
  setMinimumWidth(520);

  for (const Type type : {Type::Replace, Type::ReplaceRegex, Type::Case, Type::Format, Type::Clear, Type::Whitespace}) {
    combobox_type_->addItem(TagActions::TypeName(type), static_cast<int>(type));
  }
  combobox_field_->addItem(tr("All text fields"), QString());
  for (const QString &field : TagTableModel::EditableFields()) {
    combobox_field_->addItem(TagTableModel::FieldTitle(field), field);
  }
  for (const CaseMode mode : {CaseMode::Lower, CaseMode::Upper, CaseMode::FirstLetter, CaseMode::Sentence, CaseMode::Title}) {
    combobox_case_mode_->addItem(TagActions::CaseModeName(mode), static_cast<int>(mode));
  }

  QVBoxLayout *layout = new QVBoxLayout(this);
  QFormLayout *form = new QFormLayout;
  form->addRow(tr("Action:"), combobox_type_);
  form->addRow(tr("Field:"), combobox_field_);
  form->addRow(label_search_, lineedit_search_);
  form->addRow(label_replace_, lineedit_replace_);
  form->addRow(QString(), checkbox_case_sensitive_);
  form->addRow(label_case_mode_, combobox_case_mode_);
  form->addRow(label_format_, lineedit_format_);
  layout->addLayout(form);
  label_hint_->setWordWrap(true);
  layout->addWidget(label_hint_);
  layout->addWidget(button_box_);

  combobox_type_->setCurrentIndex(combobox_type_->findData(static_cast<int>(action.type)));
  const int field_index = combobox_field_->findData(action.field);
  combobox_field_->setCurrentIndex(field_index >= 0 ? field_index : 0);
  lineedit_search_->setText(action.search);
  lineedit_replace_->setText(action.replace);
  checkbox_case_sensitive_->setChecked(action.case_sensitive);
  combobox_case_mode_->setCurrentIndex(combobox_case_mode_->findData(static_cast<int>(action.case_mode)));
  lineedit_format_->setText(action.format);

  QObject::connect(combobox_type_, &QComboBox::currentIndexChanged, this, &TagActionEditDialog::UpdateWidgets);
  QObject::connect(combobox_field_, &QComboBox::currentIndexChanged, this, &TagActionEditDialog::UpdateWidgets);
  QObject::connect(lineedit_search_, &QLineEdit::textChanged, this, &TagActionEditDialog::UpdateWidgets);
  QObject::connect(button_box_, &QDialogButtonBox::accepted, this, &TagActionEditDialog::accept);
  QObject::connect(button_box_, &QDialogButtonBox::rejected, this, &TagActionEditDialog::reject);

  UpdateWidgets();

}

Action TagActionEditDialog::action() const {

  Action action;
  action.type = static_cast<Type>(combobox_type_->currentData().toInt());
  action.field = combobox_field_->currentData().toString();
  action.search = lineedit_search_->text();
  action.replace = lineedit_replace_->text();
  action.case_sensitive = checkbox_case_sensitive_->isChecked();
  action.case_mode = static_cast<CaseMode>(combobox_case_mode_->currentData().toInt());
  action.format = lineedit_format_->text();
  return action;

}

void TagActionEditDialog::UpdateWidgets() {

  const Type type = static_cast<Type>(combobox_type_->currentData().toInt());
  const bool replace = type == Type::Replace || type == Type::ReplaceRegex;
  label_search_->setVisible(replace);
  lineedit_search_->setVisible(replace);
  label_replace_->setVisible(replace);
  lineedit_replace_->setVisible(replace);
  checkbox_case_sensitive_->setVisible(replace);
  label_case_mode_->setVisible(type == Type::Case);
  combobox_case_mode_->setVisible(type == Type::Case);
  label_format_->setVisible(type == Type::Format);
  lineedit_format_->setVisible(type == Type::Format);

  QString hint;
  bool valid = true;
  const bool all_fields = combobox_field_->currentData().toString().isEmpty();
  switch (type) {
    case Type::ReplaceRegex:{
      const QRegularExpression regex(lineedit_search_->text());
      if (!regex.isValid()) {
        hint = tr("The regular expression is not valid: %1").arg(regex.errorString());
        valid = false;
      }
      else {
        hint = tr("Groups in brackets can be used in the replacement as $1 or \\1.");
      }
      valid = valid && !lineedit_search_->text().isEmpty();
      break;
    }
    case Type::Replace:
      valid = !lineedit_search_->text().isEmpty();
      break;
    case Type::Format:
      hint = tr("Placeholders like %artist%, %title% and %track2% and functions like $if(%disc%,%disc%-) or $caps(%title%) can be used.");
      if (all_fields) {
        hint = tr("Select the field to format.");
        valid = false;
      }
      break;
    case Type::Clear:
      if (all_fields) {
        hint = tr("Select the field to remove.");
        valid = false;
      }
      break;
    default:
      break;
  }
  label_hint_->setText(hint);
  label_hint_->setVisible(!hint.isEmpty());
  button_box_->button(QDialogButtonBox::Ok)->setEnabled(valid);

}

TagActionsDialog::TagActionsDialog(const TagTableModel *model, const QList<int> &rows, QWidget *parent)
    : QDialog(parent),
      model_(model),
      rows_(rows),
      groups_(TagActions::LoadGroups()),
      list_groups_(new QListWidget(this)),
      list_actions_(new QListWidget(this)),
      label_preview_(new QLabel(this)),
      button_box_(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this)) {

  setWindowTitle(tr("Actions"));
  resize(900, 520);

  QVBoxLayout *layout = new QVBoxLayout(this);
  QGridLayout *grid = new QGridLayout;
  grid->addWidget(new QLabel(tr("Action groups (the checked groups are run in this order):"), this), 0, 0);
  grid->addWidget(new QLabel(tr("Actions of the group:"), this), 0, 1);
  grid->addWidget(list_groups_, 1, 0);
  grid->addWidget(list_actions_, 1, 1);

  QHBoxLayout *group_buttons = new QHBoxLayout;
  QPushButton *button_new_group = new QPushButton(tr("New..."), this);
  QPushButton *button_rename_group = new QPushButton(tr("Rename..."), this);
  QPushButton *button_delete_group = new QPushButton(tr("Delete"), this);
  group_buttons->addWidget(button_new_group);
  group_buttons->addWidget(button_rename_group);
  group_buttons->addWidget(button_delete_group);
  group_buttons->addStretch();
  grid->addLayout(group_buttons, 2, 0);

  QHBoxLayout *action_buttons = new QHBoxLayout;
  QPushButton *button_add_action = new QPushButton(tr("Add..."), this);
  QPushButton *button_edit_action = new QPushButton(tr("Edit..."), this);
  QPushButton *button_delete_action = new QPushButton(tr("Delete"), this);
  QPushButton *button_up = new QPushButton(tr("Move up"), this);
  QPushButton *button_down = new QPushButton(tr("Move down"), this);
  action_buttons->addWidget(button_add_action);
  action_buttons->addWidget(button_edit_action);
  action_buttons->addWidget(button_delete_action);
  action_buttons->addStretch();
  action_buttons->addWidget(button_up);
  action_buttons->addWidget(button_down);
  grid->addLayout(action_buttons, 2, 1);
  grid->setColumnStretch(0, 2);
  grid->setColumnStretch(1, 3);
  layout->addLayout(grid, 1);

  label_preview_->setWordWrap(true);
  layout->addWidget(label_preview_);
  button_box_->button(QDialogButtonBox::Ok)->setText(tr("Run checked groups"));
  layout->addWidget(button_box_);

  QObject::connect(list_groups_, &QListWidget::currentRowChanged, this, &TagActionsDialog::GroupSelected);
  QObject::connect(list_groups_, &QListWidget::itemChanged, this, &TagActionsDialog::UpdatePreview);
  QObject::connect(list_groups_, &QListWidget::itemDoubleClicked, this, &TagActionsDialog::RenameGroup);
  QObject::connect(list_actions_, &QListWidget::itemDoubleClicked, this, &TagActionsDialog::EditAction);
  QObject::connect(button_new_group, &QPushButton::clicked, this, &TagActionsDialog::NewGroup);
  QObject::connect(button_rename_group, &QPushButton::clicked, this, &TagActionsDialog::RenameGroup);
  QObject::connect(button_delete_group, &QPushButton::clicked, this, &TagActionsDialog::DeleteGroup);
  QObject::connect(button_add_action, &QPushButton::clicked, this, &TagActionsDialog::AddAction);
  QObject::connect(button_edit_action, &QPushButton::clicked, this, &TagActionsDialog::EditAction);
  QObject::connect(button_delete_action, &QPushButton::clicked, this, &TagActionsDialog::DeleteAction);
  QObject::connect(button_up, &QPushButton::clicked, this, &TagActionsDialog::MoveActionUp);
  QObject::connect(button_down, &QPushButton::clicked, this, &TagActionsDialog::MoveActionDown);
  QObject::connect(button_box_, &QDialogButtonBox::accepted, this, &TagActionsDialog::accept);
  QObject::connect(button_box_, &QDialogButtonBox::rejected, this, &TagActionsDialog::reject);

  FillGroups(groups_.isEmpty() ? -1 : 0);
  UpdatePreview();

}

int TagActionsDialog::CurrentGroup() const {
  const int row = list_groups_->currentRow();
  return row >= 0 && row < groups_.count() ? row : -1;
}

int TagActionsDialog::CurrentAction() const {
  const int group = CurrentGroup();
  if (group < 0) return -1;
  const int row = list_actions_->currentRow();
  return row >= 0 && row < groups_.at(group).actions.count() ? row : -1;
}

void TagActionsDialog::FillGroups(const int current) {

  // Keep the checked groups by name.
  QSet<QString> checked;
  for (int i = 0; i < list_groups_->count(); ++i) {
    if (list_groups_->item(i)->checkState() == Qt::Checked) checked << list_groups_->item(i)->text();
  }

  list_groups_->blockSignals(true);
  list_groups_->clear();
  for (const Group &group : std::as_const(groups_)) {
    QListWidgetItem *item = new QListWidgetItem(group.name, list_groups_);
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(checked.contains(group.name) ? Qt::Checked : Qt::Unchecked);
  }
  list_groups_->blockSignals(false);
  list_groups_->setCurrentRow(current);
  GroupSelected();

}

void TagActionsDialog::FillActions(const int current) {

  list_actions_->clear();
  const int group = CurrentGroup();
  if (group < 0) return;
  for (const Action &action : groups_.at(group).actions) {
    list_actions_->addItem(action.Description());
  }
  if (current >= 0 && current < list_actions_->count()) list_actions_->setCurrentRow(current);

}

void TagActionsDialog::GroupSelected() {
  FillActions(0);
}

void TagActionsDialog::NewGroup() {

  bool ok = false;
  const QString name = QInputDialog::getText(this, tr("New action group"), tr("Name:"), QLineEdit::Normal, QString(), &ok).trimmed();
  if (!ok || name.isEmpty()) return;
  Group group;
  group.name = name;
  groups_ << group;
  FillGroups(static_cast<int>(groups_.count()) - 1);
  AddAction();

}

void TagActionsDialog::RenameGroup() {

  const int group = CurrentGroup();
  if (group < 0) return;
  bool ok = false;
  const QString name = QInputDialog::getText(this, tr("Rename action group"), tr("Name:"), QLineEdit::Normal, groups_.at(group).name, &ok).trimmed();
  if (!ok || name.isEmpty()) return;
  const bool checked = list_groups_->item(group)->checkState() == Qt::Checked;
  groups_[group].name = name;
  FillGroups(group);
  list_groups_->item(group)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);

}

void TagActionsDialog::DeleteGroup() {

  const int group = CurrentGroup();
  if (group < 0) return;
  if (PlainTextMessageBox::Question(this, tr("Actions"), tr("Delete the action group \"%1\"?").arg(groups_.at(group).name), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
  groups_.removeAt(group);
  FillGroups(std::min(group, static_cast<int>(groups_.count()) - 1));
  UpdatePreview();

}

void TagActionsDialog::AddAction() {

  const int group = CurrentGroup();
  if (group < 0) return;
  TagActionEditDialog dialog(Action(), this);
  if (dialog.exec() != QDialog::Accepted) return;
  groups_[group].actions << dialog.action();
  FillActions(static_cast<int>(groups_.at(group).actions.count()) - 1);
  UpdatePreview();

}

void TagActionsDialog::EditAction() {

  const int group = CurrentGroup();
  const int action = CurrentAction();
  if (group < 0 || action < 0) return;
  TagActionEditDialog dialog(groups_.at(group).actions.at(action), this);
  if (dialog.exec() != QDialog::Accepted) return;
  groups_[group].actions[action] = dialog.action();
  FillActions(action);
  UpdatePreview();

}

void TagActionsDialog::DeleteAction() {

  const int group = CurrentGroup();
  const int action = CurrentAction();
  if (group < 0 || action < 0) return;
  groups_[group].actions.removeAt(action);
  FillActions(action);
  UpdatePreview();

}

void TagActionsDialog::MoveActionUp() {

  const int group = CurrentGroup();
  const int action = CurrentAction();
  if (group < 0 || action <= 0) return;
  groups_[group].actions.swapItemsAt(action, action - 1);
  FillActions(action - 1);
  UpdatePreview();

}

void TagActionsDialog::MoveActionDown() {

  const int group = CurrentGroup();
  const int action = CurrentAction();
  if (group < 0 || action < 0 || action + 1 >= groups_.at(group).actions.count()) return;
  groups_[group].actions.swapItemsAt(action, action + 1);
  FillActions(action + 1);
  UpdatePreview();

}

QList<Action> TagActionsDialog::CheckedActions() const {

  QList<Action> actions;
  for (int i = 0; i < list_groups_->count() && i < groups_.count(); ++i) {
    if (list_groups_->item(i)->checkState() == Qt::Checked) actions << groups_.at(i).actions;
  }
  return actions;

}

QString TagActionsDialog::CheckedGroupNames() const {

  QStringList names;
  for (int i = 0; i < list_groups_->count() && i < groups_.count(); ++i) {
    if (list_groups_->item(i)->checkState() == Qt::Checked) names << groups_.at(i).name;
  }
  return names.join(u", "_s);

}

QList<TagTableModel::Change> TagActionsDialog::Changes() const {
  return TagActions::Apply(CheckedActions(), model_, rows_);
}

void TagActionsDialog::UpdatePreview() {

  const QList<Action> actions = CheckedActions();
  if (actions.isEmpty()) {
    label_preview_->setText(tr("Check the action groups to run on %n file(s).", "", static_cast<int>(rows_.count())));
    button_box_->button(QDialogButtonBox::Ok)->setEnabled(false);
    return;
  }

  const QList<TagTableModel::Change> changes = Changes();
  QSet<int> rows;
  for (const TagTableModel::Change &change : changes) rows << change.row;
  label_preview_->setText(tr("%1 values in %2 of %3 files will be changed.").arg(changes.count()).arg(rows.count()).arg(rows_.count()));
  button_box_->button(QDialogButtonBox::Ok)->setEnabled(true);

}

void TagActionsDialog::accept() {

  TagActions::SaveGroups(groups_);
  QDialog::accept();

}

void TagActionsDialog::reject() {

  TagActions::SaveGroups(groups_);
  QDialog::reject();

}
