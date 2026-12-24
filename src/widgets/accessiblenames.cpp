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

#include "accessiblenames.h"

#include <algorithm>

#include <QAbstractButton>
#include <QChildEvent>
#include <QEvent>
#include <QLineEdit>
#include <QList>
#include <QPushButton>
#include <QStringList>
#include <QTabBar>
#include <QTreeWidget>
#include <QWidget>

#include "core/logging.h"
#include "widgets/searchfield.h"

using namespace Qt::Literals::StringLiterals;

namespace {

// The name which was taken from the tooltip, only this one is changed with the tooltip.
constexpr char kToolTipNameProperty[] = "accessible_name_from_tooltip";

}  // namespace

AccessibleNames::AccessibleNames(QObject *parent) : QObject(parent) {}

void AccessibleNames::UseToolTips(QWidget *widget) {

  const QList<QAbstractButton*> buttons = widget->findChildren<QAbstractButton*>();
  for (QAbstractButton *button : buttons) {
    UseToolTip(button);
    button->installEventFilter(this);
  }

  const QList<QTabBar*> tab_bars = widget->findChildren<QTabBar*>();
  for (QTabBar *tab_bar : tab_bars) {
    tab_bar->installEventFilter(this);
  }

}

void AccessibleNames::UseToolTip(QObject *object) {

  QAbstractButton *button = qobject_cast<QAbstractButton*>(object);
  if (!button || !button->text().isEmpty()) return;
  if (!button->accessibleName().isEmpty() && button->accessibleName() != button->property(kToolTipNameProperty).toString()) return;

  button->setProperty(kToolTipNameProperty, button->toolTip());
  button->setAccessibleName(button->toolTip());

}

bool AccessibleNames::eventFilter(QObject *object, QEvent *e) {

  if (e->type() == QEvent::ToolTipChange) {
    UseToolTip(object);
  }
  else if (e->type() == QEvent::ChildPolished && qobject_cast<QTabBar*>(object)) {
    UseToolTip(static_cast<QChildEvent*>(e)->child());
  }

  return QObject::eventFilter(object, e);

}

bool AccessibleNames::SetName(const QWidget *root, const QString &path, const QString &name) {

  const QStringList object_names = path.split(u'/');
  const QList<QWidget*> widgets = root->findChildren<QWidget*>(object_names.last());
  const auto it = std::find_if(widgets.begin(), widgets.end(), [root, &object_names](const QWidget *widget) {
    // Every parent in the path has to be found in this order, others can be in between.
    qsizetype i = object_names.count() - 2;
    for (const QWidget *parent = widget->parentWidget(); parent && parent != root && i >= 0; parent = parent->parentWidget()) {
      if (parent->objectName() == object_names.at(i)) --i;
    }
    return i < 0;
  });
  if (it == widgets.end()) {
    qLog(Debug) << "No widget for the accessible name" << path;
    return false;
  }

  if ((*it)->accessibleName().isEmpty()) (*it)->setAccessibleName(name);
  if (QWidget *focus_widget = (*it)->focusProxy()) {
    if (focus_widget->accessibleName().isEmpty()) focus_widget->setAccessibleName(name);
  }

  return true;

}

void AccessibleNames::SetMainWindowNames(const QWidget *main_window) {

  SetName(main_window, u"player_controls/volume"_s, tr("Volume"));
  SetName(main_window, u"track_slider/slider"_s, tr("Position in the song"));

  SetName(main_window, u"playlist/playlist"_s, tr("Playlist"));
  SetName(main_window, u"playlist/search_field"_s, tr("Search the playlist"));

  SetName(main_window, u"CollectionViewContainer/view"_s, tr("Collection"));
  SetName(main_window, u"CollectionViewContainer/search_field"_s, tr("Search the collection"));
  SetName(main_window, u"CollectionViewContainer/options"_s, tr("Display options"));
  SetName(main_window, u"QueueView/list"_s, tr("Queue"));
  SetName(main_window, u"PlaylistListContainer/tree"_s, tr("Playlists"));
  SetName(main_window, u"SmartPlaylistsViewContainer/view"_s, tr("Smart playlists"));
  SetName(main_window, u"DeviceViewContainer/view"_s, tr("Devices"));

  SetName(main_window, u"FileView/back"_s, tr("Back"));
  SetName(main_window, u"FileView/forward"_s, tr("Forward"));
  SetName(main_window, u"FileView/up"_s, tr("Parent folder"));
  SetName(main_window, u"FileView/home"_s, tr("Home folder"));
  SetName(main_window, u"FileView/path"_s, tr("Folder"));
  SetName(main_window, u"FileView/list"_s, tr("Files"));
  SetName(main_window, u"FileView/tree"_s, tr("Files"));

  SetName(main_window, u"tab_channels/refresh"_s, tr("Refresh the channels"));
  SetName(main_window, u"tab_channels/view"_s, tr("Radio channels"));
  SetName(main_window, u"search_view/search"_s, tr("Search for radio stations"));
  SetName(main_window, u"search_view/results"_s, tr("Found radio stations"));

  if (const QWidget *spoken_works_view = main_window->findChild<QWidget*>(u"SpokenWorksView"_s)) {
    if (QTreeWidget *tree = spoken_works_view->findChild<QTreeWidget*>()) tree->setAccessibleName(tr("Spoken word"));
  }

  // The other fields tell what they are for in the placeholder.
  const QList<QLineEdit*> line_edits = main_window->findChildren<QLineEdit*>();
  for (QLineEdit *line_edit : line_edits) {
    if (line_edit->accessibleName().isEmpty() && !line_edit->placeholderText().isEmpty()) line_edit->setAccessibleName(line_edit->placeholderText());
  }

  // The search fields have one button, it clears them.
  const QList<SearchField*> search_fields = main_window->findChildren<SearchField*>();
  for (const SearchField *search_field : search_fields) {
    const QList<QPushButton*> buttons = search_field->findChildren<QPushButton*>();
    for (QPushButton *button : buttons) {
      if (button->accessibleName().isEmpty()) button->setAccessibleName(tr("Clear the search"));
    }
  }

}
