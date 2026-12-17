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

#include <QUrl>
#include <QString>
#include <QDir>

#include "core/song.h"
#include "tagtable/tagtablemodel.h"
#include "tagtable/tagactions.h"
#include "tagtable/tagexport.h"
#include "tagtable/tagplaylist.h"

using namespace Qt::Literals::StringLiterals;
using TagActions::Action;
using TagActions::Type;
using TagActions::CaseMode;

// clazy:excludeall=returning-void-expression

namespace {

class TagActionsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    SongList songs;
    Song a;
    a.set_url(QUrl::fromLocalFile(u"/music/01_sexy_boy.mp3"_s));
    a.set_title(u"sexy   boy "_s);
    a.set_artist(u"Air ft. Beck"_s);
    a.set_album(u"MOON SAFARI"_s);
    a.set_track(1);
    a.set_valid(true);
    songs << a;
    Song b;
    b.set_url(QUrl::fromLocalFile(u"/music/02_all_i_need.mp3"_s));
    b.set_title(u"all i need"_s);
    b.set_artist(u"Air"_s);
    b.set_album(u"Moon Safari"_s);
    b.set_comment(u"Ripped with \"x\", 2024"_s);
    b.set_track(2);
    b.set_valid(true);
    songs << b;
    model_.SetSongs(songs);
  }

  TagTableModel model_;
};

}  // namespace

TEST(TagActionsCaseTest, ChangeCase) {
  EXPECT_EQ(TagActions::ChangeCase(u"moon SAFARI"_s, CaseMode::Lower), u"moon safari"_s);
  EXPECT_EQ(TagActions::ChangeCase(u"moon safari"_s, CaseMode::Upper), u"MOON SAFARI"_s);
  EXPECT_EQ(TagActions::ChangeCase(u"(moon) safari"_s, CaseMode::FirstLetter), u"(Moon) safari"_s);
  EXPECT_EQ(TagActions::ChangeCase(u"MOON SAFARI"_s, CaseMode::Sentence), u"Moon safari"_s);
  EXPECT_EQ(TagActions::ChangeCase(u"don't stop-me now (live/remix)"_s, CaseMode::Title), u"Don't Stop-Me Now (Live/Remix)"_s);
  EXPECT_EQ(TagActions::ChangeCase(u"über älles"_s, CaseMode::Title), u"Über Älles"_s);
  EXPECT_EQ(TagActions::CleanWhitespace(u"  a   b \t c "_s), u"a b c"_s);
}

TEST(TagActionsCaseTest, JsonRoundTrip) {
  Action action;
  action.type = Type::ReplaceRegex;
  action.field = u"artist"_s;
  action.search = u"(\\w+) ft\\."_s;
  action.replace = u"$1 feat."_s;
  action.case_sensitive = true;
  action.case_mode = CaseMode::Upper;
  action.format = u"%title%"_s;
  TagActions::Group group;
  group.name = u"Test"_s;
  group.actions << action;
  const TagActions::Group copy = TagActions::Group::FromJson(group.ToJson());
  ASSERT_EQ(copy.actions.count(), 1);
  EXPECT_EQ(copy.name, u"Test"_s);
  EXPECT_EQ(copy.actions.first().type, Type::ReplaceRegex);
  EXPECT_EQ(copy.actions.first().field, u"artist"_s);
  EXPECT_EQ(copy.actions.first().search, action.search);
  EXPECT_EQ(copy.actions.first().replace, action.replace);
  EXPECT_TRUE(copy.actions.first().case_sensitive);
  EXPECT_EQ(copy.actions.first().case_mode, CaseMode::Upper);
  EXPECT_FALSE(copy.actions.first().Description().isEmpty());
}

TEST_F(TagActionsTest, ReplaceAllFields) {
  Action action;
  action.type = Type::Replace;
  action.search = u"air"_s;
  action.replace = u"AIR"_s;
  const QList<TagTableModel::Change> changes = TagActions::Apply({action}, &model_, {0, 1});
  // Artist of both files, case insensitive, the other fields don't contain it.
  ASSERT_EQ(changes.count(), 2);
  EXPECT_EQ(changes.at(0).field, u"artist"_s);
  EXPECT_EQ(changes.at(0).value, u"AIR ft. Beck"_s);
  EXPECT_EQ(changes.at(1).value, u"AIR"_s);
}

TEST_F(TagActionsTest, ReplaceRegexWithGroups) {
  Action action;
  action.type = Type::ReplaceRegex;
  action.field = u"artist"_s;
  action.search = u"^(.+?)\\s+(?:ft|feat)\\.?\\s+(.+)$"_s;
  action.replace = u"$1 feat. \\2"_s;
  const QList<TagTableModel::Change> changes = TagActions::Apply({action}, &model_, {0, 1});
  ASSERT_EQ(changes.count(), 1);
  EXPECT_EQ(changes.first().value, u"Air feat. Beck"_s);

  // An invalid regular expression changes nothing.
  action.search = u"(unclosed"_s;
  EXPECT_TRUE(TagActions::Apply({action}, &model_, {0, 1}).isEmpty());
}

TEST_F(TagActionsTest, ActionsInOrderAndFilename) {
  Action whitespace;
  whitespace.type = Type::Whitespace;
  Action title_case;
  title_case.type = Type::Case;
  title_case.field = u"title"_s;
  title_case.case_mode = CaseMode::Title;
  Action underscores;
  underscores.type = Type::Replace;
  underscores.field = u"filename"_s;
  underscores.search = u"_"_s;
  underscores.replace = u" "_s;
  Action format;
  format.type = Type::Format;
  format.field = u"comment"_s;
  format.format = u"%track2% %title%"_s;

  const QList<TagTableModel::Change> changes = TagActions::Apply({whitespace, title_case, underscores, format}, &model_, {0});
  QMap<QString, QString> values;
  for (const TagTableModel::Change &change : changes) values.insert(change.field, change.value);
  EXPECT_EQ(values.value(u"title"_s), u"Sexy Boy"_s);
  EXPECT_EQ(values.value(u"filename"_s), u"01 sexy boy"_s);
  // The format sees the title changed by the actions before it.
  EXPECT_EQ(values.value(u"comment"_s), u"01 Sexy Boy"_s);
  EXPECT_FALSE(values.contains(u"album"_s));
}

TEST_F(TagActionsTest, Clear) {
  Action action;
  action.type = Type::Clear;
  action.field = u"comment"_s;
  const QList<TagTableModel::Change> changes = TagActions::Apply({action}, &model_, {0, 1});
  ASSERT_EQ(changes.count(), 1);
  EXPECT_EQ(changes.first().row, 1);
  EXPECT_TRUE(changes.first().value.isEmpty());
}

TEST_F(TagActionsTest, DefaultGroups) {
  const QList<TagActions::Group> groups = TagActions::DefaultGroups();
  ASSERT_FALSE(groups.isEmpty());
  const QList<TagTableModel::Change> changes = TagActions::Apply(groups.first().actions, &model_, {0, 1});
  ASSERT_EQ(changes.count(), 1);
  EXPECT_EQ(changes.first().value, u"Air feat. Beck"_s);
}

TEST_F(TagActionsTest, ExportCsv) {
  const QString csv = TagExport::ToCsv(&model_, {1, 0}, {TagTableModel::Column_Title, TagTableModel::Column_Comment, TagTableModel::Column_Track}, u';');
  const QStringList lines = csv.split(u"\r\n"_s);
  ASSERT_GE(lines.count(), 3);
  EXPECT_EQ(lines.at(0), u"Title;Comment;Track"_s);
  EXPECT_EQ(lines.at(1), u"all i need;\"Ripped with \"\"x\"\", 2024\";2"_s);
  EXPECT_EQ(lines.at(2), u"sexy   boy ;;1"_s);
  EXPECT_EQ(TagExport::CsvValue(u"a,b"_s, u','), u"\"a,b\""_s);
  EXPECT_EQ(TagExport::CsvValue(u"a,b"_s, u';'), u"a,b"_s);
  // Values which a spreadsheet would run as a formula are kept as text.
  EXPECT_EQ(TagExport::CsvValue(u"=HYPERLINK(\"x\")"_s, u';'), u"\"'=HYPERLINK(\"\"x\"\")\""_s);
  EXPECT_EQ(TagExport::CsvValue(u"+1"_s, u';'), u"\"'+1\""_s);
  EXPECT_EQ(TagExport::CsvValue(u"@SUM(A1)"_s, u';'), u"\"'@SUM(A1)\""_s);
  EXPECT_EQ(TagExport::CsvValue(u"a=b"_s, u';'), u"a=b"_s);
}

TEST_F(TagActionsTest, ExportHtml) {
  const QString html = TagExport::ToHtml(&model_, {0, 1}, {TagTableModel::Column_Filename, TagTableModel::Column_Comment}, u"Tags <test>"_s);
  EXPECT_TRUE(html.contains(u"<title>Tags &lt;test&gt;</title>"_s));
  EXPECT_TRUE(html.contains(u"<th>Filename</th><th>Comment</th>"_s));
  EXPECT_TRUE(html.contains(u"<td>01_sexy_boy.mp3</td>"_s));
  EXPECT_TRUE(html.contains(u"Ripped with &quot;x&quot;, 2024"_s));
}

TEST_F(TagActionsTest, ExportTemplate) {
  TagExport::Template export_template{u"Test"_s, u"txt"_s, TagExport::Escape::None, u"Files: %_total%\n$loop()%_counter%. $num(%track%,2) $caps(%title%) [%_filename%]\n$loopend()End %_title%"_s};
  EXPECT_EQ(TagExport::ToTemplate(&model_, {1, 0}, export_template, u"T"_s), u"Files: 2\n1. 02 All I Need [02_all_i_need.mp3]\n2. 01 Sexy   Boy  [01_sexy_boy.mp3]\nEnd T"_s);
  // Without $loop() the whole template is written for each file.
  export_template.text = u"%artist%;"_s;
  EXPECT_EQ(TagExport::ToTemplate(&model_, {0, 1}, export_template, u"T"_s), u"Air ft. Beck;Air;"_s);
  // Without $loopend() the rest is written for each file.
  export_template.text = u"<$loop()%track%"_s;
  EXPECT_EQ(TagExport::ToTemplate(&model_, {0, 1}, export_template, u"T"_s), u"<12"_s);
}

TEST_F(TagActionsTest, ExportTemplateEscapesValues) {
  // The values are escaped, the text of the template is not.
  TagExport::Template export_template{u"Test"_s, u"html"_s, TagExport::Escape::Html, u"<p>%comment%</p>"_s};
  EXPECT_EQ(TagExport::ToTemplate(&model_, {1}, export_template, u"T"_s), u"<p>Ripped with &quot;x&quot;, 2024</p>"_s);
  export_template.escape = TagExport::Escape::Json;
  export_template.text = u"{\"c\": \"%comment%\"}"_s;
  EXPECT_EQ(TagExport::ToTemplate(&model_, {1}, export_template, u"T"_s), u"{\"c\": \"Ripped with \\\"x\\\", 2024\"}"_s);
  export_template.escape = TagExport::Escape::Csv;
  export_template.text = u"%comment%;%artist%"_s;
  EXPECT_EQ(TagExport::ToTemplate(&model_, {1}, export_template, u"T"_s), u"\"Ripped with \"\"x\"\", 2024\";Air"_s);
  EXPECT_EQ(TagExport::EscapeValue(u"a;b"_s, TagExport::Escape::Csv), u"\"a;b\""_s);
  EXPECT_EQ(TagExport::EscapeValue(u"=1+1"_s, TagExport::Escape::Csv), u"\"'=1+1\""_s);
  EXPECT_EQ(TagExport::EscapeValue(u"a\nb\u0001\\"_s, TagExport::Escape::Json), u"a\\nb\\u0001\\\\"_s);
}

TEST_F(TagActionsTest, DefaultTemplatesWork) {
  const QList<TagExport::Template> templates = TagExport::DefaultTemplates();
  ASSERT_EQ(templates.count(), 3);
  const QString json = TagExport::ToTemplate(&model_, {0, 1}, templates.at(2), u"T"_s);
  EXPECT_TRUE(json.startsWith(u"[\n  {\"artist\": \"Air ft. Beck\""_s));
  // The comma is only between the entries.
  EXPECT_TRUE(json.contains(u"01_sexy_boy.mp3\"},\n"_s));
  EXPECT_TRUE(json.endsWith(u"02_all_i_need.mp3\"}\n]\n"_s));
  const QString html = TagExport::ToTemplate(&model_, {0}, templates.at(1), u"<T>"_s);
  EXPECT_TRUE(html.contains(u"<title>&lt;T&gt;</title>"_s));
  EXPECT_TRUE(html.contains(u"<li>Air ft. Beck - sexy   boy  <i>(MOON SAFARI)</i></li>"_s));
}

TEST(TagPlaylistTest, ToM3u8) {
  QList<TagPlaylist::Entry> entries;
  entries << TagPlaylist::Entry{u"/music/Air/01 Sexy Boy.mp3"_s, 298, u"Air"_s, u"Sexy Boy"_s};
  entries << TagPlaylist::Entry{u"/other/x.flac"_s, -1, QString(), QString()};
  // A tag with a line break doesn't start a new entry.
  entries << TagPlaylist::Entry{u"/music/b.ogg"_s, 10, u"A\n/etc/passwd"_s, u"T"_s};
  // A path with a line break is left out.
  entries << TagPlaylist::Entry{u"/music/c\nd.ogg"_s, 10, u"A"_s, u"T"_s};
  const QString m3u = TagPlaylist::ToM3u8(entries, u"/music"_s);
  // The paths have the separators of the system.
  EXPECT_EQ(QDir::fromNativeSeparators(m3u), u"#EXTM3U\n#EXTINF:298,Air - Sexy Boy\nAir/01 Sexy Boy.mp3\n#EXTINF:-1,x\n../other/x.flac\n#EXTINF:10,A /etc/passwd - T\nb.ogg\n"_s);
}
