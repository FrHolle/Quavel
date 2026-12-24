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

#include "config.h"

#include "gtest_include.h"

#include <QAction>
#include <QKeySequence>
#include <QWidget>
#include <QVBoxLayout>
#include <QTreeView>
#include <QToolButton>
#include <QModelIndex>
#include <QModelIndexList>
#include <QItemSelectionModel>
#include <QMetaObject>
#include <QString>
#include <QUrl>
#include <QTest>

#include "core/song.h"
#include "playlist/playlist.h"
#include "queue/queue.h"
#include "queue/queueview.h"

using namespace Qt::Literals::StringLiterals;

namespace {

Song MakeSong(const QString &title) {

  Song song;
  song.Init(title, u"Artist"_s, u"Album"_s, 123);
  song.set_url(QUrl::fromLocalFile(u"/music/"_s + title + u".flac"_s));
  return song;

}

// Regression test: the delete key was a shortcut of the remove button for the whole window, so with songs selected in the queue, pressing it in the playlist removed those songs from the queue instead of removing the songs selected in the playlist.
TEST(QueueViewTest, DeleteKeyOnlyRemovesFromQueueWhenQueueHasFocus) {

  Playlist playlist(nullptr, nullptr, nullptr, nullptr, nullptr, 1);
  playlist.InsertSongs(SongList() << MakeSong(u"First"_s) << MakeSong(u"Second"_s));
  playlist.queue()->ToggleTracks(QModelIndexList() << playlist.index(0, 0) << playlist.index(1, 0));
  ASSERT_EQ(2, playlist.queue()->rowCount());

  // The window has the queue and another view, like the playlist.
  QWidget window;
  QVBoxLayout *layout = new QVBoxLayout(&window);
  QueueView *queue_view = new QueueView(&window);
  QTreeView *other_view = new QTreeView(&window);
  layout->addWidget(queue_view);
  layout->addWidget(other_view);
  QMetaObject::invokeMethod(queue_view, "CurrentPlaylistChanged", Qt::DirectConnection, Q_ARG(Playlist*, &playlist));
  window.show();
  ASSERT_TRUE(QTest::qWaitForWindowActive(&window));

  QTreeView *queue_list = queue_view->findChild<QTreeView*>(u"list"_s);
  ASSERT_TRUE(queue_list);
  queue_list->selectAll();
  ASSERT_TRUE(queue_view->findChild<QToolButton*>(u"remove"_s)->isEnabled());

  other_view->setFocus();
  ASSERT_TRUE(QTest::qWaitFor([other_view]() { return other_view->hasFocus(); }));
  QTest::keyClick(other_view, Qt::Key_Delete);
  EXPECT_EQ(2, playlist.queue()->rowCount());

  queue_list->setFocus();
  ASSERT_TRUE(QTest::qWaitFor([queue_list]() { return queue_list->hasFocus(); }));
  QTest::keyClick(queue_list, Qt::Key_Delete);
  EXPECT_EQ(0, playlist.queue()->rowCount());

}

// Regression test: the shortcuts of the buttons were swapped, Ctrl+Up moved the songs down and Ctrl+Down moved them up.
TEST(QueueViewTest, ShortcutsMoveInTheDirectionOfTheKey) {

  Playlist playlist(nullptr, nullptr, nullptr, nullptr, nullptr, 1);
  playlist.InsertSongs(SongList() << MakeSong(u"First"_s) << MakeSong(u"Second"_s) << MakeSong(u"Third"_s));
  playlist.queue()->ToggleTracks(QModelIndexList() << playlist.index(0, 0) << playlist.index(1, 0) << playlist.index(2, 0));
  ASSERT_EQ(3, playlist.queue()->rowCount());

  QueueView queue_view;
  QMetaObject::invokeMethod(&queue_view, "CurrentPlaylistChanged", Qt::DirectConnection, Q_ARG(Playlist*, &playlist));
  queue_view.show();
  ASSERT_TRUE(QTest::qWaitForWindowActive(&queue_view));

  QTreeView *queue_list = queue_view.findChild<QTreeView*>(u"list"_s);
  ASSERT_TRUE(queue_list);
  queue_list->setFocus();
  ASSERT_TRUE(QTest::qWaitFor([queue_list]() { return queue_list->hasFocus(); }));

  // The second song moves to the top, a button is clicked a moment after its shortcut.
  queue_list->selectionModel()->select(queue_list->model()->index(1, 0), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  QTest::keyClick(queue_list, Qt::Key_Up, Qt::ControlModifier);
  EXPECT_TRUE(QTest::qWaitFor([&playlist]() { return playlist.queue()->PeekNext() == 1; }));

  // The song at the top moves down again.
  queue_list->selectionModel()->select(queue_list->model()->index(0, 0), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  QTest::keyClick(queue_list, Qt::Key_Down, Qt::ControlModifier);
  EXPECT_TRUE(QTest::qWaitFor([&playlist]() { return playlist.queue()->PeekNext() == 0; }));

}

// Regression test: clearing the queue and clearing the playlist had the same key for the whole window, so the key did nothing when the queue had songs.
TEST(QueueViewTest, ClearKeyOnlyClearsQueueWhenQueueHasFocus) {

  Playlist playlist(nullptr, nullptr, nullptr, nullptr, nullptr, 1);
  playlist.InsertSongs(SongList() << MakeSong(u"First"_s) << MakeSong(u"Second"_s));
  playlist.queue()->ToggleTracks(QModelIndexList() << playlist.index(0, 0) << playlist.index(1, 0));
  ASSERT_EQ(2, playlist.queue()->rowCount());

  // The window has the queue, another view, like the playlist, and the action which clears the playlist.
  QWidget window;
  QVBoxLayout *layout = new QVBoxLayout(&window);
  QueueView *queue_view = new QueueView(&window);
  QTreeView *other_view = new QTreeView(&window);
  layout->addWidget(queue_view);
  layout->addWidget(other_view);
  int playlist_cleared = 0;
  QAction *clear_playlist = new QAction(&window);
  clear_playlist->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));
  QObject::connect(clear_playlist, &QAction::triggered, &window, [&playlist_cleared]() { ++playlist_cleared; });
  window.addAction(clear_playlist);
  QMetaObject::invokeMethod(queue_view, "CurrentPlaylistChanged", Qt::DirectConnection, Q_ARG(Playlist*, &playlist));
  window.show();
  ASSERT_TRUE(QTest::qWaitForWindowActive(&window));

  QTreeView *queue_list = queue_view->findChild<QTreeView*>(u"list"_s);
  ASSERT_TRUE(queue_list);

  other_view->setFocus();
  ASSERT_TRUE(QTest::qWaitFor([other_view]() { return other_view->hasFocus(); }));
  QTest::keyClick(other_view, Qt::Key_K, Qt::ControlModifier);
  EXPECT_EQ(1, playlist_cleared);
  EXPECT_EQ(2, playlist.queue()->rowCount());

  queue_list->setFocus();
  ASSERT_TRUE(QTest::qWaitFor([queue_list]() { return queue_list->hasFocus(); }));
  QTest::keyClick(queue_list, Qt::Key_K, Qt::ControlModifier);
  EXPECT_EQ(1, playlist_cleared);
  EXPECT_EQ(0, playlist.queue()->rowCount());

  // The playlist is also kept when the queue is already empty.
  QTest::keyClick(queue_list, Qt::Key_K, Qt::ControlModifier);
  EXPECT_EQ(1, playlist_cleared);

}

}  // namespace
