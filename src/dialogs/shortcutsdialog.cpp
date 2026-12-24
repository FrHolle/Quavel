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

#include "shortcutsdialog.h"

#include <algorithm>

#include <QAbstractButton>
#include <QAction>
#include <QDialogButtonBox>
#include <QFont>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QSet>
#include <QShortcut>
#include <QShowEvent>
#include <QStringList>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

using namespace Qt::Literals::StringLiterals;

namespace {

// The text and the keys in both notations, so "Ctrl" is also found when the keys are shown in another language.
constexpr int kRole_SearchText = Qt::UserRole + 1;

QString CleanText(const QString &text) {

  // The text of a menu entry without the mnemonic and the dots.
  QString ret;
  for (qsizetype i = 0; i < text.size(); ++i) {
    if (text.at(i) == u'&') {
      ++i;
      if (i >= text.size()) break;
    }
    ret += text.at(i);
  }
  while (ret.endsWith(u'.') || ret.endsWith(u'\u2026') || ret.endsWith(u' ')) ret.chop(1);

  return ret;

}

QList<QKeySequence> UsedKeys(const QList<QKeySequence> &keys) {

  QList<QKeySequence> ret;
  for (const QKeySequence &key : keys) {
    // Unknown keys have no text.
    if (!key.isEmpty() && !key.toString().isEmpty() && !ret.contains(key)) ret << key;
  }

  return ret;

}

void AddEntry(ShortcutsDialog::Section &section, const QString &text, const QList<QKeySequence> &keys) {

  const QString clean_text = CleanText(text);
  const QList<QKeySequence> used_keys = UsedKeys(keys);
  if (clean_text.isEmpty() || used_keys.isEmpty()) return;
  if (std::any_of(section.entries.cbegin(), section.entries.cend(), [&clean_text, &used_keys](const ShortcutsDialog::Entry &entry) { return entry.text == clean_text && entry.keys == used_keys; })) return;

  ShortcutsDialog::Entry entry;
  entry.text = clean_text;
  entry.keys = used_keys;
  section.entries << entry;

}

void AddMenu(ShortcutsDialog::Section &section, const QMenu *menu, QSet<const QObject*> &added) {

  const QList<QAction*> actions = menu->actions();
  for (const QAction *action : actions) {
    if (action->menu()) {
      AddMenu(section, action->menu(), added);
    }
    else if (!added.contains(action)) {
      added.insert(action);
      AddEntry(section, action->text(), action->shortcuts());
    }
  }

}

// Whether the object belongs to the widget itself, and not to another window.
bool BelongsTo(const QObject *object, const QWidget *widget, const QList<const QObject*> &excluded) {

  for (const QObject *o = object; o && o != widget; o = o->parent()) {
    if (excluded.contains(o)) return false;
    if (o->isWidgetType()) {
      const QWidget *w = static_cast<const QWidget*>(o);
      if (w->isWindow() && !qobject_cast<const QMenu*>(w)) return false;
    }
  }

  return true;

}

}  // namespace

ShortcutsDialog::ShortcutsDialog(QWidget *parent)
    : QDialog(parent),
      filter_(new QLineEdit(this)),
      list_(new QTreeWidget(this)),
      label_no_match_(new QLabel(tr("No shortcut matches the search."), this)) {

  setWindowTitle(tr("Keyboard shortcuts"));
  resize(700, 640);

  filter_->setPlaceholderText(tr("Search for a command or a key"));
  filter_->setAccessibleName(tr("Search for a command or a key"));
  filter_->setClearButtonEnabled(true);
  QObject::connect(filter_, &QLineEdit::textChanged, this, &ShortcutsDialog::FilterChanged);

  list_->setAccessibleName(tr("Keyboard shortcuts"));
  list_->setHeaderLabels(QStringList() << tr("Command") << tr("Keys"));
  list_->setRootIsDecorated(false);
  list_->setItemsExpandable(false);
  list_->setAlternatingRowColors(true);
  list_->header()->setStretchLastSection(false);
  list_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  list_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);

  label_no_match_->setAlignment(Qt::AlignCenter);
  label_no_match_->hide();

  QDialogButtonBox *button_box = new QDialogButtonBox(QDialogButtonBox::Close, this);
  button_box->button(QDialogButtonBox::Close)->setShortcut(QKeySequence::Close);
  // Enter in the search field doesn't close the dialog.
  button_box->button(QDialogButtonBox::Close)->setAutoDefault(false);
  QObject::connect(button_box, &QDialogButtonBox::rejected, this, &ShortcutsDialog::reject);

  QVBoxLayout *layout = new QVBoxLayout(this);
  layout->addWidget(filter_);
  layout->addWidget(list_, 1);
  layout->addWidget(label_no_match_);
  layout->addWidget(button_box);

}

QList<ShortcutsDialog::Section> ShortcutsDialog::SectionsForWidget(const QWidget *widget, const QString &title, const QList<const QObject*> &excluded) {

  QList<Section> sections;
  QSet<const QObject*> added;

  const QMainWindow *main_window = qobject_cast<const QMainWindow*>(widget);
  if (main_window && main_window->menuWidget()) {
    if (const QMenuBar *menu_bar = qobject_cast<const QMenuBar*>(main_window->menuWidget())) {
      const QList<QAction*> menu_actions = menu_bar->actions();
      for (const QAction *menu_action : menu_actions) {
        if (!menu_action->menu()) continue;
        Section section;
        section.title = CleanText(menu_action->text());
        AddMenu(section, menu_action->menu(), added);
        if (!section.entries.isEmpty()) sections << section;
      }
    }
  }

  // The entries of context menus and everything else.
  Section section;
  section.title = title;
  const QList<QObject*> objects = widget->findChildren<QObject*>();
  for (const QObject *object : objects) {
    if (added.contains(object)) continue;
    if (const QAction *action = qobject_cast<const QAction*>(object)) {
      if (!action->shortcut().isEmpty() && BelongsTo(object, widget, excluded)) AddEntry(section, action->text(), action->shortcuts());
    }
    else if (const QShortcut *shortcut = qobject_cast<const QShortcut*>(object)) {
      // A shortcut has no text, it's only listed when it's described.
      if (!shortcut->whatsThis().isEmpty() && BelongsTo(object, widget, excluded)) AddEntry(section, shortcut->whatsThis(), shortcut->keys());
    }
    else if (const QAbstractButton *button = qobject_cast<const QAbstractButton*>(object)) {
      // Buttons also get a shortcut from the mnemonic in the text, it's visible on the button.
      if (button->shortcut().isEmpty() || button->shortcut() == QKeySequence::mnemonic(button->text()) || !BelongsTo(object, widget, excluded)) continue;
      const QString button_text = !button->text().isEmpty() ? button->text() : !button->accessibleName().isEmpty() ? button->accessibleName() : button->toolTip();
      AddEntry(section, button_text, QList<QKeySequence>() << button->shortcut());
    }
  }
  if (!section.entries.isEmpty()) sections << section;

  return sections;

}

ShortcutsDialog::Section ShortcutsDialog::SectionForActions(const QList<QAction*> &actions, const QString &title) {

  Section section;
  section.title = title;
  for (const QAction *action : actions) {
    AddEntry(section, action->text(), action->shortcuts());
  }

  return section;

}

void ShortcutsDialog::SetSections(const QList<Section> &sections) {

  list_->clear();

  for (const Section &section : sections) {
    if (section.entries.isEmpty()) continue;
    QTreeWidgetItem *section_item = new QTreeWidgetItem(list_, QStringList() << section.title);
    section_item->setFlags(Qt::ItemIsEnabled);
    section_item->setFirstColumnSpanned(true);
    QFont section_font = list_->font();
    section_font.setBold(true);
    section_item->setFont(0, section_font);
    for (const Entry &entry : section.entries) {
      QStringList native_keys;
      QStringList portable_keys;
      for (const QKeySequence &key : entry.keys) {
        native_keys << key.toString(QKeySequence::NativeText);
        portable_keys << key.toString(QKeySequence::PortableText);
      }
      QTreeWidgetItem *item = new QTreeWidgetItem(section_item, QStringList() << entry.text << native_keys.join(u", "_s));
      item->setData(0, kRole_SearchText, QStringList(QStringList() << section.title << entry.text << native_keys << portable_keys).join(u'\n'));
    }
  }
  list_->expandAll();

  FilterChanged(filter_->text());

}

void ShortcutsDialog::FilterChanged(const QString &filter) {

  // Every word has to match.
  const QStringList words = filter.split(u' ', Qt::SkipEmptyParts);
  bool any_visible = false;
  for (int i = 0; i < list_->topLevelItemCount(); ++i) {
    QTreeWidgetItem *section_item = list_->topLevelItem(i);
    bool section_visible = false;
    for (int j = 0; j < section_item->childCount(); ++j) {
      QTreeWidgetItem *item = section_item->child(j);
      const QString text = item->data(0, kRole_SearchText).toString();
      const bool visible = std::all_of(words.begin(), words.end(), [&text](const QString &word) { return text.contains(word, Qt::CaseInsensitive); });
      item->setHidden(!visible);
      if (visible) section_visible = true;
    }
    section_item->setHidden(!section_visible);
    if (section_visible) any_visible = true;
  }
  label_no_match_->setVisible(!any_visible);

}

void ShortcutsDialog::showEvent(QShowEvent *e) {

  if (!e->spontaneous()) {
    filter_->setFocus();
    filter_->selectAll();
  }

  QDialog::showEvent(e);

}
