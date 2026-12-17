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

#include "gtest_include.h"

#include <QMap>
#include <QString>

#include "tagtable/tagformatparser.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=returning-void-expression

TEST(TagFormatParserTest, Placeholders) {
  EXPECT_EQ(TagFormatParser::Placeholders(u"%track% - %Artist% - %title%"_s), QStringList({u"track"_s, u"artist"_s, u"title"_s}));
  EXPECT_TRUE(TagFormatParser::Placeholders(u"no placeholders"_s).isEmpty());
}

TEST(TagFormatParserTest, IsValidPattern) {
  const QStringList known = {u"artist"_s, u"title"_s};
  EXPECT_TRUE(TagFormatParser::IsValidPattern(u"%artist% - %title%"_s, known));
  EXPECT_TRUE(TagFormatParser::IsValidPattern(u"%dummy% %title%"_s, known));
  EXPECT_FALSE(TagFormatParser::IsValidPattern(u"%album%"_s, known));
  EXPECT_FALSE(TagFormatParser::IsValidPattern(u"plain"_s, known));
}

TEST(TagFormatParserTest, ParseFilenameSimple) {
  const auto values = TagFormatParser::ParseFilename(u"%track% - %artist% - %title%"_s, u"/music/x/03 - Daft Punk - One More Time.mp3"_s);
  ASSERT_TRUE(values.has_value());
  EXPECT_EQ(values->value(u"track"_s), u"03"_s);
  EXPECT_EQ(values->value(u"artist"_s), u"Daft Punk"_s);
  EXPECT_EQ(values->value(u"title"_s), u"One More Time"_s);
}

TEST(TagFormatParserTest, ParseFilenameKeepsDashesInLastField) {
  const auto values = TagFormatParser::ParseFilename(u"%artist% - %title%"_s, u"/a/Artist - Title - Remix.flac"_s);
  ASSERT_TRUE(values.has_value());
  EXPECT_EQ(values->value(u"artist"_s), u"Artist"_s);
  EXPECT_EQ(values->value(u"title"_s), u"Title - Remix"_s);
}

TEST(TagFormatParserTest, ParseFilenameWithDirectories) {
  const auto values = TagFormatParser::ParseFilename(u"%artist%/%album%/%track% %title%"_s, u"/music/Air/Moon Safari/01 La femme d'argent.ogg"_s);
  ASSERT_TRUE(values.has_value());
  EXPECT_EQ(values->value(u"artist"_s), u"Air"_s);
  EXPECT_EQ(values->value(u"album"_s), u"Moon Safari"_s);
  EXPECT_EQ(values->value(u"track"_s), u"01"_s);
  EXPECT_EQ(values->value(u"title"_s), u"La femme d'argent"_s);
}

TEST(TagFormatParserTest, ParseFilenameBackslashSeparator) {
  const auto values = TagFormatParser::ParseFilename(u"%album%\\%title%"_s, u"/music/Album Name/Song.mp3"_s);
  ASSERT_TRUE(values.has_value());
  EXPECT_EQ(values->value(u"album"_s), u"Album Name"_s);
  EXPECT_EQ(values->value(u"title"_s), u"Song"_s);
}

TEST(TagFormatParserTest, ParseFilenameDummy) {
  const auto values = TagFormatParser::ParseFilename(u"%dummy% - %title%"_s, u"/x/ignored - Title.mp3"_s);
  ASSERT_TRUE(values.has_value());
  EXPECT_FALSE(values->contains(u"dummy"_s));
  EXPECT_EQ(values->value(u"title"_s), u"Title"_s);
}

TEST(TagFormatParserTest, ParseFilenameNoMatch) {
  EXPECT_FALSE(TagFormatParser::ParseFilename(u"%track% - %title%"_s, u"/x/NoSeparator.mp3"_s).has_value());
  EXPECT_FALSE(TagFormatParser::ParseFilename(u"%a%/%b%/%c%"_s, u"file.mp3"_s).has_value());
  EXPECT_FALSE(TagFormatParser::ParseFilename(u"%artist%/%title%"_s, u"Song.mp3"_s).has_value());
  EXPECT_FALSE(TagFormatParser::ParseFilename(u"%artist%/%title%"_s, u"./Song.mp3"_s).has_value());
  EXPECT_FALSE(TagFormatParser::ParseFilename(u"%artist%/%title%"_s, u"/Song.mp3"_s).has_value());
}

TEST(TagFormatParserTest, ParseFilenameRelativePath) {
  const auto values = TagFormatParser::ParseFilename(u"%artist%/%title%"_s, u"Air/Song.mp3"_s);
  ASSERT_TRUE(values.has_value());
  EXPECT_EQ(values->value(u"artist"_s), u"Air"_s);
  EXPECT_EQ(values->value(u"title"_s), u"Song"_s);
}

TEST(TagFormatParserTest, ParseFilenameRegexCharsAreLiteral) {
  const auto values = TagFormatParser::ParseFilename(u"(%year%) [%album%]"_s, u"/x/(1998) [Moon.Safari].mp3"_s);
  ASSERT_TRUE(values.has_value());
  EXPECT_EQ(values->value(u"year"_s), u"1998"_s);
  EXPECT_EQ(values->value(u"album"_s), u"Moon.Safari"_s);
}

TEST(TagFormatParserTest, Format) {
  const auto value = [](const QString &field) -> std::optional<QString> {
    if (field == u"artist"_s) return u"Air"_s;
    if (field == u"title"_s) return u"Sexy Boy"_s;
    return std::nullopt;
  };
  EXPECT_EQ(TagFormatParser::Format(u"%artist% - %Title%"_s, value), u"Air - Sexy Boy"_s);
  EXPECT_EQ(TagFormatParser::Format(u"100%% %artist%"_s, value), u"100% Air"_s);
  EXPECT_EQ(TagFormatParser::Format(u"%unknown% %artist%"_s, value), u"%unknown% Air"_s);
  EXPECT_EQ(TagFormatParser::Format(u"50% off"_s, value), u"50% off"_s);
  EXPECT_EQ(TagFormatParser::Format(u"%unknown%%artist%"_s, value), u"%unknown%Air"_s);
  EXPECT_EQ(TagFormatParser::Format(u"50% off %artist%"_s, value), u"50% off Air"_s);
}

namespace {

std::optional<QString> FunctionTestValue(const QString &field) {
  if (field == u"artist"_s) return u"the beatles"_s;
  if (field == u"title"_s) return u"Don't Let Me Down"_s;
  if (field == u"track"_s) return u"3/12"_s;
  if (field == u"disc"_s) return u"2"_s;
  if (field == u"album"_s) return QString();
  if (field == u"year"_s) return u"1969"_s;
  return std::nullopt;
}

QString F(const QString &format) {
  return TagFormatParser::Format(format, FunctionTestValue);
}

}  // namespace

TEST(TagFormatParserTest, FormatFunctionIf) {
  EXPECT_EQ(F(u"$if(%disc%,%disc%-)$num(%track%,2)"_s), u"2-03"_s);
  EXPECT_EQ(F(u"$if(%album%,%album%,no album)"_s), u"no album"_s);
  EXPECT_EQ(F(u"$if(%album%,x)"_s), QString());
  // An unknown placeholder is empty in a function, so the condition is false.
  EXPECT_EQ(F(u"$if(%discnumber%,yes,no)"_s), u"no"_s);
  EXPECT_EQ(F(u"$if2(%album%,%unknown%,%year%,x)"_s), u"1969"_s);
  EXPECT_EQ(F(u"$ifgreater(%year%,1965,late,early)"_s), u"late"_s);
  EXPECT_EQ(F(u"$if($and(%disc%,%year%),both,-)$if($or(%album%,%year%),one,-)"_s), u"bothone"_s);
  EXPECT_EQ(F(u"$if($not(%album%),empty,-)$if($eql(%disc%,2),two,-)"_s), u"emptytwo"_s);
}

TEST(TagFormatParserTest, FormatFunctionText) {
  EXPECT_EQ(F(u"$caps(%artist%)"_s), u"The Beatles"_s);
  EXPECT_EQ(F(u"$caps(%title%)"_s), u"Don't Let Me Down"_s);
  EXPECT_EQ(F(u"$caps2(McCARTNEY paul)"_s), u"McCARTNEY Paul"_s);
  EXPECT_EQ(F(u"$upper(%artist%) $lower(ABC)"_s), u"THE BEATLES abc"_s);
  EXPECT_EQ(F(u"$left(%year%,2)$right(%year%,2)$mid(%year%,2,2)$len(%year%)"_s), u"1969964"_s);
  EXPECT_EQ(F(u"$mid(abcdef,3)"_s), u"cdef"_s);
  EXPECT_EQ(F(u"[$trim(  x  )]"_s), u"[x]"_s);
  EXPECT_EQ(F(u"$replace(%artist%,the ,,beatles,Beatles)"_s), u"Beatles"_s);
  EXPECT_EQ(F(u"$regexp(%title%,^(\\w+).*,$1)"_s), u"Don"_s);
  EXPECT_EQ(F(u"$regexp(x,[,y)"_s), u"x"_s);
}

TEST(TagFormatParserTest, FormatFunctionNumbers) {
  EXPECT_EQ(F(u"$num(%track%,3)"_s), u"003"_s);
  EXPECT_EQ(F(u"$num(%album%,2)"_s), QString());
  EXPECT_EQ(F(u"$add(%track%,10) $sub(%year%,1900)"_s), u"13 69"_s);
  // A too large number of digits doesn't fill the memory.
  EXPECT_EQ(F(u"$num(1,99999999)"_s).length(), 64);
}

TEST(TagFormatParserTest, FormatFunctionSyntax) {
  // Quoted text in a function is taken as it is.
  EXPECT_EQ(F(u"$if(%disc%,'(CD %disc%, live)')"_s), u"(CD %disc%, live)"_s);
  EXPECT_EQ(F(u"$if(%disc%,'it''s')"_s), u"it's"_s);
  // Parentheses can be nested in an argument.
  EXPECT_EQ(F(u"$if(%disc%,(live))"_s), u"(live)"_s);
  // Outside of functions "$", quotes, commas and parentheses are text.
  EXPECT_EQ(F(u"Ke$ha, (it's) $$5"_s), u"Ke$ha, (it's) $5"_s);
  EXPECT_EQ(F(u"$unknown(x) $if(x"_s), u"$unknown(x) $if(x"_s);
  EXPECT_EQ(F(u"$IF(%disc%,yes)"_s), u"yes"_s);
  // Too deeply nested functions are kept as text instead of overflowing the stack.
  QString nested;
  for (int i = 0; i < 100; ++i) nested += u"$if(1,"_s;
  nested += u'x';
  for (int i = 0; i < 100; ++i) nested += u')';
  EXPECT_FALSE(F(nested).isEmpty());
  EXPECT_TRUE(TagFormatParser::FunctionNames().contains(u"if"_s));
}

TEST(TagFormatParserTest, SanitizeFilename) {
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"AC/DC: Back?"_s), u"AC\u2215DC\uA789 Back\uFF1F"_s);
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"\\*\"<>|"_s), u"\u2216\u2217\u2033\u2039\u203A\u2223"_s);
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"Name. "_s), u"Name"_s);
  EXPECT_TRUE(TagFormatParser::SanitizeFilename(u".."_s).isEmpty());
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"../x"_s), u"..\u2215x"_s);
  // A right-to-left override would make the name look like it had another extension.
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"abc\u202Egpj"_s), u"abc_gpj"_s);
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"a\u2028b\u007Fc\tc"_s), u"a_b_c_c"_s);
  // Joiners of emoji and some scripts are kept.
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"a\u200Db"_s), u"a\u200Db"_s);
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"CON"_s), u"_CON"_s);
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"nul.txt"_s), u"_nul.txt"_s);
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"Concerto"_s), u"Concerto"_s);
  EXPECT_LE(TagFormatParser::SanitizeFilename(QString(300, u'\u00E4')).toUtf8().size(), 240);
}

TEST(TagFormatParserTest, SanitizeFilenameCharacters) {
  using TagFormatParser::FilenameCharacters;
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"AC/DC: Back?"_s, FilenameCharacters::Similar), u"AC\u2215DC\uA789 Back\uFF1F"_s);
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"AC/DC: Back?"_s, FilenameCharacters::Ascii), u"AC-DC - Back"_s);
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"At 12:30 \"Live\""_s, FilenameCharacters::Ascii), u"At 12-30 'Live'"_s);
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"AC/DC: Back?"_s, FilenameCharacters::Underscore), u"AC_DC_ Back_"_s);
  // The reserved names are handled for every replacement.
  EXPECT_EQ(TagFormatParser::SanitizeFilename(u"CON?"_s, FilenameCharacters::Ascii), u"_CON"_s);
}
