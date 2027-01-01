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

#include "gtest_include.h"

#include <QtGlobal>
#include <QApplication>
#include <QFont>
#include <QFontInfo>
#include <QGlyphRun>
#include <QList>
#include <QRawFont>
#include <QString>
#include <QStringList>
#include <QTextLayout>

#include "test_utils.h"
#include "utilities/fontutils.h"

using namespace Qt::StringLiterals;

namespace {

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)

// Returns the families used to draw the text, and sets missing when a font has no glyph for one of the characters.
QStringList UsedFamilies(const QString &text, const QFont &font, bool &missing) {

  QTextLayout layout(text, font);
  layout.beginLayout();
  layout.createLine();
  layout.endLayout();

  QStringList families;
  missing = false;
  const QList<QGlyphRun> glyph_runs = layout.glyphRuns();
  for (const QGlyphRun &glyph_run : glyph_runs) {
    families << glyph_run.rawFont().familyName();
    if (glyph_run.glyphIndexes().contains(0U)) missing = true;
  }

  return families;

}

TEST(FontUtilsTest, EmojiUseColorFont) {

  const QString emoji_family = Utilities::ColorEmojiFontFamily();
  if (emoji_family.isEmpty()) {
    GTEST_SKIP() << "No supported color emoji font is installed";
  }

  const QFont application_font = QApplication::font();
  const QList<QFont> fonts = QList<QFont>() << application_font << QFont(u"Sans Serif"_s) << QFont(u"Monospace"_s) << QFont(QFontInfo(application_font).family());
  QStringList families_before;
  for (const QFont &font : fonts) {
    families_before << QFontInfo(font).family();
  }

  Utilities::EnableColorEmoji();

  for (qsizetype i = 0; i < fonts.count(); ++i) {
    // A larger size is used, so no font from before the substitution is reused.
    QFont font(fonts.at(i));
    font.setPointSize(23);

    // The font for normal text stays the same.
    EXPECT_EQ(families_before.at(i), QFontInfo(font).family());
    bool missing = false;
    EXPECT_FALSE(UsedFamilies(u"Text 123"_s, font, missing).contains(emoji_family, Qt::CaseInsensitive));
    EXPECT_FALSE(missing);

    // Single emoji, a heart with variation selector, a flag, a skin tone and a family of joined emoji.
    const QStringList emojis = QStringList() << u"\U0001F600"_s << u"\U0001F525"_s << u"\u2764\uFE0F"_s << u"\U0001F1E9\U0001F1EA"_s << u"\U0001F44D\U0001F3FD"_s << u"\U0001F468\u200D\U0001F469\u200D\U0001F467"_s;
    for (const QString &emoji : emojis) {
      const QStringList families = UsedFamilies(u"Text "_s + emoji + u".mp3"_s, font, missing);
      // Some fonts have black and white symbols of their own, like the heart in DejaVu Sans Mono, these are used first.
      if (!QRawFont::fromFont(font).supportsCharacter(emoji.toUcs4().first())) {
        EXPECT_TRUE(families.contains(emoji_family, Qt::CaseInsensitive)) << emoji << " with " << font.family();
      }
      EXPECT_FALSE(missing) << emoji << " with " << font.family();
    }
  }

}

#endif

}  // namespace
