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

#ifndef IMAGECOLORSPACE_H
#define IMAGECOLORSPACE_H

#include <QtGlobal>
#include <QColorSpace>

namespace ImageColorSpace {

// Images without a color profile are sRGB. Only other RGB profiles are written and set on decoded images, so the usual sRGB covers stay as small as before.
inline bool NeedsProfile(const QColorSpace &color_space) {
  if (!color_space.isValid() || color_space == QColorSpace(QColorSpace::SRgb)) return false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
  if (color_space.colorModel() != QColorSpace::ColorModel::Rgb) return false;
#endif
  return true;
}

}  // namespace ImageColorSpace

#endif  // IMAGECOLORSPACE_H
