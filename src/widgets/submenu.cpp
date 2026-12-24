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

#include "submenu.h"

#include <algorithm>

#include <QList>
#include <QAction>
#include <QMenu>

namespace SubMenu {

bool HasUsableActions(const QMenu *menu) {

  const QList<QAction*> actions = menu->actions();
  return std::any_of(actions.begin(), actions.end(), [](const QAction *action) {
    if (action->isSeparator() || !action->isVisible() || !action->isEnabled()) return false;
    const QMenu *submenu = action->menu();
    return !submenu || submenu->actions().isEmpty() || HasUsableActions(submenu);
  });

}

void HideIfEmpty(QMenu *menu) {

  menu->menuAction()->setVisible(HasUsableActions(menu));

}

}  // namespace SubMenu
