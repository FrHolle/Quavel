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

#ifndef FONTUTILS_H
#define FONTUTILS_H

#include <QString>

namespace Utilities {

// Returns the installed font family with color emoji which Qt can draw, or an empty string.
QString ColorEmojiFontFamily();

// Uses the color emoji font for all characters missing in the other fonts.
// Qt before 6.9 doesn't reliably find the color emoji font on its own, and shows boxes or black and white symbols instead.
// Must be called after the QApplication is created.
void EnableColorEmoji();

}  // namespace Utilities

#endif  // FONTUTILS_H
