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

#ifndef NUMBERUTILS_H
#define NUMBERUTILS_H

#include <limits>

namespace Utilities {

// Converts a number, for example from a network reply, returns 0 (unknown) when it's not a number or doesn't fit in an integer.
inline int DoubleToInt(const double number) {
  // The comparisons are false for NaN.
  if (!(number > static_cast<double>(std::numeric_limits<int>::min()) - 1.0 && number < static_cast<double>(std::numeric_limits<int>::max()) + 1.0)) return 0;
  return static_cast<int>(number);
}

}  // namespace Utilities

#endif  // NUMBERUTILS_H
