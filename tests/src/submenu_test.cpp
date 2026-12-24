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
#include <QMenu>
#include <QString>

#include "widgets/submenu.h"

using namespace Qt::Literals::StringLiterals;

namespace {

TEST(SubMenuTest, HiddenWhenEmpty) {

  QMenu menu;
  QMenu *file_menu = menu.addMenu(u"File"_s);
  SubMenu::HideIfEmpty(file_menu);
  EXPECT_FALSE(file_menu->menuAction()->isVisible());

  file_menu->addSeparator();
  QAction *organize = file_menu->addAction(u"Organize"_s);
  QAction *remove = file_menu->addAction(u"Delete"_s);
  SubMenu::HideIfEmpty(file_menu);
  EXPECT_TRUE(file_menu->menuAction()->isVisible());

  organize->setVisible(false);
  remove->setEnabled(false);
  SubMenu::HideIfEmpty(file_menu);
  EXPECT_FALSE(file_menu->menuAction()->isVisible());

  remove->setEnabled(true);
  SubMenu::HideIfEmpty(file_menu);
  EXPECT_TRUE(file_menu->menuAction()->isVisible());

}

TEST(SubMenuTest, SubmenuCountsWithItsActions) {

  QMenu menu;
  // Not filled before it's shown.
  QMenu *submenu = menu.addMenu(u"Submenu"_s);
  EXPECT_TRUE(SubMenu::HasUsableActions(&menu));

  QAction *action = submenu->addAction(u"Action"_s);
  EXPECT_TRUE(SubMenu::HasUsableActions(&menu));
  action->setVisible(false);
  EXPECT_FALSE(SubMenu::HasUsableActions(&menu));

}

}  // namespace
