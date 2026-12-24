/*
 * Strawberry Music Player
 * Copyright 2026, Jonas Kvinge <jonas@jkvinge.net>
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

#include <gtest/gtest.h>

#include <QAction>
#include <QDialog>
#include <QKeySequence>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QObject>
#include <QShortcut>
#include <QString>
#include <QStringList>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include "dialogs/shortcutsdialog.h"

using namespace Qt::Literals::StringLiterals;

namespace {

QStringList Lines(const QList<ShortcutsDialog::Section> &sections) {

  QStringList lines;
  for (const ShortcutsDialog::Section &section : sections) {
    for (const ShortcutsDialog::Entry &entry : section.entries) {
      lines << section.title + u": "_s + entry.text + u" = "_s + QKeySequence::listToString(entry.keys, QKeySequence::PortableText);
    }
  }
  return lines;

}

QStringList VisibleEntries(const ShortcutsDialog &dialog) {

  QStringList texts;
  const QTreeWidget *list = dialog.findChild<QTreeWidget*>();
  for (int i = 0; i < list->topLevelItemCount(); ++i) {
    const QTreeWidgetItem *section = list->topLevelItem(i);
    for (int j = 0; j < section->childCount(); ++j) {
      if (!section->isHidden() && !section->child(j)->isHidden()) texts << section->child(j)->text(0);
    }
  }
  return texts;

}

TEST(ShortcutsDialogTest, SectionsForWidget) {

  QMainWindow window;
  QMenu *menu = window.menuBar()->addMenu(u"&Music"_s);
  menu->addAction(u"&Play && pause..."_s)->setShortcut(QKeySequence(u"F6"_s));
  menu->addAction(u"No shortcut"_s);
  QMenu *submenu = menu->addMenu(u"More"_s);
  submenu->addAction(u"In a submenu"_s)->setShortcut(QKeySequence(u"F7"_s));

  QAction *context_action = new QAction(u"Queue"_s, &window);
  context_action->setShortcuts(QList<QKeySequence>() << QKeySequence(u"Ctrl+D"_s) << QKeySequence(u"Ctrl+U"_s));
  // Listed also when it's hidden, that depends on the selection the context menu was opened for.
  context_action->setVisible(false);
  QShortcut *described = new QShortcut(QKeySequence(u"Ctrl+W"_s), &window);
  described->setWhatsThis(u"Hide"_s);
  new QShortcut(QKeySequence(u"Ctrl+X"_s), &window);
  QToolButton *button = new QToolButton(&window);
  button->setToolTip(u"Clear"_s);
  button->setShortcut(QKeySequence(u"Ctrl+K"_s));
  QToolButton *mnemonic_button = new QToolButton(&window);
  mnemonic_button->setText(u"&Mnemonic"_s);

  // Not a part of this window.
  QDialog dialog(&window);
  QAction *dialog_action = new QAction(u"Other window"_s, &dialog);
  dialog_action->setShortcut(QKeySequence(u"Ctrl+O"_s));
  QObject global(&window);
  QAction *global_action = new QAction(u"Global"_s, &global);
  global_action->setShortcut(QKeySequence(u"Ctrl+G"_s));

  EXPECT_EQ(QStringList() << u"Music: Play & pause = F6"_s
                          << u"Music: In a submenu = F7"_s
                          << u"Window: Queue = Ctrl+D; Ctrl+U"_s
                          << u"Window: Hide = Ctrl+W"_s
                          << u"Window: Clear = Ctrl+K"_s,
            Lines(ShortcutsDialog::SectionsForWidget(&window, u"Window"_s, QList<const QObject*>() << &global)));

  EXPECT_EQ(QStringList() << u"Keys: Global = Ctrl+G"_s, Lines(QList<ShortcutsDialog::Section>() << ShortcutsDialog::SectionForActions(QList<QAction*>() << global_action, u"Keys"_s)));

}

TEST(ShortcutsDialogTest, Search) {

  QMainWindow window;
  QMenu *menu = window.menuBar()->addMenu(u"Music"_s);
  menu->addAction(u"Play"_s)->setShortcut(QKeySequence(u"F6"_s));
  menu->addAction(u"Clear the queue"_s)->setShortcut(QKeySequence(u"Ctrl+K"_s));
  QMenu *tools = window.menuBar()->addMenu(u"Tools"_s);
  tools->addAction(u"Settings"_s)->setShortcut(QKeySequence(u"Ctrl+P"_s));

  ShortcutsDialog dialog;
  dialog.SetSections(ShortcutsDialog::SectionsForWidget(&window, u"Window"_s));
  QLineEdit *filter = dialog.findChild<QLineEdit*>();
  EXPECT_EQ(QStringList() << u"Play"_s << u"Clear the queue"_s << u"Settings"_s, VisibleEntries(dialog));

  filter->setText(u"queue clear"_s);
  EXPECT_EQ(QStringList() << u"Clear the queue"_s, VisibleEntries(dialog));
  filter->setText(u"ctrl+p"_s);
  EXPECT_EQ(QStringList() << u"Settings"_s, VisibleEntries(dialog));
  filter->setText(u"music"_s);
  EXPECT_EQ(QStringList() << u"Play"_s << u"Clear the queue"_s, VisibleEntries(dialog));

  // The search is kept when the shortcuts are read again.
  dialog.SetSections(ShortcutsDialog::SectionsForWidget(&window, u"Window"_s));
  EXPECT_EQ(QStringList() << u"Play"_s << u"Clear the queue"_s, VisibleEntries(dialog));

  filter->setText(u"nothing"_s);
  EXPECT_TRUE(VisibleEntries(dialog).isEmpty());
  filter->clear();
  EXPECT_EQ(3, VisibleEntries(dialog).count());

}

}  // namespace
