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

#include <QCoreApplication>
#include <QLineEdit>
#include <QListView>
#include <QString>
#include <QTabBar>
#include <QToolButton>
#include <QWidget>

#include "widgets/accessiblenames.h"

using namespace Qt::Literals::StringLiterals;

namespace {

TEST(AccessibleNamesTest, ToolTipsAreNames) {

  QWidget window;
  QToolButton *icon_button = new QToolButton(&window);
  icon_button->setToolTip(u"Repeat"_s);
  QToolButton *text_button = new QToolButton(&window);
  text_button->setText(u"Export"_s);
  text_button->setToolTip(u"A long explanation"_s);
  QToolButton *named_button = new QToolButton(&window);
  named_button->setAccessibleName(u"Speed"_s);
  named_button->setToolTip(u"A long explanation"_s);

  AccessibleNames names;
  names.UseToolTips(&window);
  EXPECT_EQ(u"Repeat"_s, icon_button->accessibleName());
  EXPECT_TRUE(text_button->accessibleName().isEmpty());
  EXPECT_EQ(u"Speed"_s, named_button->accessibleName());

  icon_button->setToolTip(u"Repeat album"_s);
  named_button->setToolTip(u"Another explanation"_s);
  EXPECT_EQ(u"Repeat album"_s, icon_button->accessibleName());
  EXPECT_EQ(u"Speed"_s, named_button->accessibleName());

  // A name which is set later is kept.
  icon_button->setAccessibleName(u"Own name"_s);
  icon_button->setToolTip(u"Repeat song"_s);
  EXPECT_EQ(u"Own name"_s, icon_button->accessibleName());

}

TEST(AccessibleNamesTest, CloseButtonsOfTabs) {

  QWidget window;
  QTabBar *tab_bar = new QTabBar(&window);
  tab_bar->setTabsClosable(true);
  AccessibleNames names;
  names.UseToolTips(&window);
  window.show();
  tab_bar->addTab(u"Playlist"_s);
  QCoreApplication::processEvents();

  const QWidget *close_button = tab_bar->tabButton(0, QTabBar::RightSide);
  if (!close_button) close_button = tab_bar->tabButton(0, QTabBar::LeftSide);
  ASSERT_TRUE(close_button);
  EXPECT_FALSE(close_button->accessibleName().isEmpty());
  EXPECT_EQ(close_button->toolTip(), close_button->accessibleName());

}

TEST(AccessibleNamesTest, SetName) {

  QWidget window;
  QWidget *files = new QWidget(&window);
  files->setObjectName(u"files"_s);
  QWidget *radio = new QWidget(&window);
  radio->setObjectName(u"radio"_s);
  QListView *files_view = new QListView(new QWidget(files));
  files_view->setObjectName(u"view"_s);
  QListView *radio_view = new QListView(radio);
  radio_view->setObjectName(u"view"_s);
  QWidget *search = new QWidget(radio);
  search->setObjectName(u"search"_s);
  QLineEdit *line_edit = new QLineEdit(search);
  search->setFocusProxy(line_edit);

  EXPECT_TRUE(AccessibleNames::SetName(&window, u"radio/view"_s, u"Channels"_s));
  EXPECT_TRUE(files_view->accessibleName().isEmpty());
  EXPECT_EQ(u"Channels"_s, radio_view->accessibleName());
  EXPECT_TRUE(AccessibleNames::SetName(&window, u"files/view"_s, u"Files"_s));
  EXPECT_EQ(u"Files"_s, files_view->accessibleName());

  EXPECT_TRUE(AccessibleNames::SetName(&window, u"search"_s, u"Search"_s));
  EXPECT_EQ(u"Search"_s, line_edit->accessibleName());

  // Kept, and nothing to name.
  EXPECT_TRUE(AccessibleNames::SetName(&window, u"files/view"_s, u"Other"_s));
  EXPECT_EQ(u"Files"_s, files_view->accessibleName());
  EXPECT_FALSE(AccessibleNames::SetName(&window, u"files/search"_s, u"Search"_s));

}

}  // namespace
