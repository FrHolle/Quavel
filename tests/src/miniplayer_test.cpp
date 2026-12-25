/*
 * Strawberry Music Player
 * Copyright 2026, Strawberrytag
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

#include "config.h"

#include "gtest_include.h"

#include <QAction>
#include <QKeySequence>
#include <QList>
#include <QMainWindow>
#include <QSignalSpy>
#include <QSize>
#include <QString>
#include <QTest>

#include "widgets/miniplayer.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=returning-void-expression

namespace {

// The action for the mini player belongs to the main window, which is hidden while the mini player is shown.
TEST(MiniPlayerTest, ShortcutWorksWhileTheMainWindowIsHidden) {

  QMainWindow main_window;
  QAction action(&main_window);
  action.setShortcut(QKeySequence(u"Ctrl+Shift+M"_s));
  main_window.addAction(&action);
  MiniPlayer mini_player;
  mini_player.addAction(&action);
  QSignalSpy spy(&action, &QAction::triggered);

  // Beside each other, and below each other when it's higher than wide.
  const QList<QSize> sizes = QList<QSize>() << QSize(460, 84) << QSize(200, 420);
  for (const QSize &size : sizes) {
    spy.clear();
    mini_player.resize(size);
    mini_player.Popup();
    mini_player.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&mini_player));
    ASSERT_FALSE(main_window.isVisible());
    QTest::keyClick(&mini_player, Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(spy.count(), 1);
    mini_player.hide();
  }

}

}  // namespace
