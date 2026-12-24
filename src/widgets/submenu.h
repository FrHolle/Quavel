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

#ifndef SUBMENU_H
#define SUBMENU_H

class QMenu;

namespace SubMenu {

// Returns true if at least one entry of the menu can be used, separators and submenus without such an entry don't count.
bool HasUsableActions(const QMenu *menu);

// Shows the submenu in its parent menu only when at least one of its entries can be used.
void HideIfEmpty(QMenu *menu);

}  // namespace SubMenu

#endif  // SUBMENU_H
