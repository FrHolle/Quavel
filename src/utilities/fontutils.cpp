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

#include <utility>

#include <QtGlobal>
#include <QtEndian>
#include <QApplication>
#include <QByteArray>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QRawFont>
#include <QString>
#include <QStringList>

#include "core/logging.h"

#include "fontutils.h"

using namespace Qt::StringLiterals;

namespace Utilities {

namespace {

// Qt draws color fonts with bitmaps and with version 0 of the COLR table, glyphs of version 1 would be left blank.
bool HasSupportedColorGlyphs(const QString &family) {

  const QRawFont font = QRawFont::fromFont(QFont(family));
  if (!font.isValid() || font.familyName().compare(family, Qt::CaseInsensitive) != 0) return false;

  if (!font.fontTable("CBDT").isEmpty() || !font.fontTable("sbix").isEmpty()) return true;

  const QByteArray colr = font.fontTable("COLR");
  return colr.size() >= 2 && qFromBigEndian<quint16>(colr.constData()) == 0;

}

}  // namespace

QString ColorEmojiFontFamily() {

  const QStringList families = QFontDatabase::families();

  // The most common ones first, so the choice doesn't depend on the order of the other fonts.
  QStringList candidates = QStringList() << u"Noto Color Emoji"_s << u"Twitter Color Emoji"_s << u"Twemoji"_s << u"JoyPixels"_s;
  for (const QString &family : families) {
    if (family.contains("emoji"_L1, Qt::CaseInsensitive) && !candidates.contains(family)) {
      candidates << family;
    }
  }

  for (const QString &candidate : std::as_const(candidates)) {
    if (families.contains(candidate) && HasSupportedColorGlyphs(candidate)) {
      return candidate;
    }
  }

  return QString();

}

void EnableColorEmoji() {

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS) && QT_VERSION < QT_VERSION_CHECK(6, 9, 0)

  const QString emoji_family = ColorEmojiFontFamily();
  if (emoji_family.isEmpty()) {
    qLog(Debug) << "No supported color emoji font found";
    return;
  }

  const QStringList families = QFontDatabase::families();

  // Names like "Sans Serif" are not fonts, even though Qt lists some of them, the system chooses the font for them.
  // That font has to come first, otherwise the emoji font would be used for all text, so it's looked up before anything is substituted.
  const QStringList names = QStringList() << QApplication::font().family() << u"Sans Serif"_s << u"Sans"_s << u"Serif"_s << u"Monospace"_s;
  QStringList aliases;
  for (const QString &name : names) {
    if (name.isEmpty() || aliases.contains(name, Qt::CaseInsensitive)) continue;
    const QString family = QFontInfo(QFont(name)).family();
    if (family.isEmpty() || family.compare(name, Qt::CaseInsensitive) == 0) continue;
    QFont::insertSubstitutions(name, QStringList() << family << emoji_family);
    aliases << name;
  }

  for (const QString &family : families) {
    if (family.compare(emoji_family, Qt::CaseInsensitive) == 0 || aliases.contains(family, Qt::CaseInsensitive)) continue;
    QFont::insertSubstitution(family, emoji_family);
    // Fonts with the same name from different foundries are listed with the foundry.
    const qsizetype foundry = family.indexOf(" ["_L1);
    if (foundry > 0) {
      QFont::insertSubstitution(family.left(foundry), emoji_family);
    }
  }

  qLog(Debug) << "Using" << emoji_family << "for emoji";

#endif

}

}  // namespace Utilities
