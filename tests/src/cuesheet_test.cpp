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

#include <QByteArray>
#include <QFile>
#include <QSignalSpy>
#include <QString>
#include <QTableWidget>
#include <QTemporaryDir>

#include "tagtable/cuesheet.h"
#include "tagtable/cuesheetdialog.h"

#include "test_utils.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr char kCue[] =
  "REM GENRE Rock\r\n"
  "REM DATE 1999\r\n"
  "REM COMMENT \"Own comment\"\r\n"
  "PERFORMER \"Album artist\"\r\n"
  "TITLE \"Album\"\r\n"
  "FILE \"a.flac\" WAVE\r\n"
  "  TRACK 01 AUDIO\r\n"
  "    TITLE \"One\"\r\n"
  "    PERFORMER \"Artist\"\r\n"
  "    INDEX 01 00:00:00\r\n"
  "  TRACK 02 AUDIO\r\n"
  "    TITLE \"Two\"\r\n"
  "    FLAGS DCP\r\n"
  "    INDEX 00 03:00:00\r\n"
  "    INDEX 01 03:02:00\r\n"
  "FILE \"b.flac\" WAVE\r\n"
  "  TRACK 03 AUDIO\r\n"
  "    INDEX 01 00:00:00\r\n";

class CueSheetTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.isValid());
    filename_ = dir_.filePath(u"album.cue"_s);
    Write(kCue);
  }
  void Write(const QByteArray &data) const {
    QFile file(filename_);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(data.size(), file.write(data));
  }
  QByteArray Read() const {
    QFile file(filename_);
    EXPECT_TRUE(file.open(QIODevice::ReadOnly));
    return file.readAll();
  }
  QTemporaryDir dir_;
  QString filename_;
};

}  // namespace

TEST_F(CueSheetTest, ReadsValues) {

  CueSheet cue_sheet;
  ASSERT_EQ(QString(), cue_sheet.Load(filename_));
  ASSERT_EQ(3, cue_sheet.track_count());
  EXPECT_EQ(u"Album"_s, cue_sheet.Value(CueSheet::kAlbum, CueSheet::Field::Title));
  EXPECT_EQ(u"Album artist"_s, cue_sheet.Value(CueSheet::kAlbum, CueSheet::Field::Performer));
  EXPECT_EQ(u"Rock"_s, cue_sheet.Value(CueSheet::kAlbum, CueSheet::Field::Genre));
  EXPECT_EQ(u"1999"_s, cue_sheet.Value(CueSheet::kAlbum, CueSheet::Field::Date));
  EXPECT_EQ(u"02"_s, cue_sheet.TrackNumber(1));
  EXPECT_EQ(u"Two"_s, cue_sheet.Value(1, CueSheet::Field::Title));
  EXPECT_EQ(QString(), cue_sheet.Value(1, CueSheet::Field::Performer));
  EXPECT_EQ(QString(), cue_sheet.Value(2, CueSheet::Field::Title));

  // Saving without changes keeps every byte.
  ASSERT_EQ(QString(), cue_sheet.Save());
  EXPECT_EQ(QByteArray(kCue), Read());

  EXPECT_NE(QString(), cue_sheet.Load(dir_.filePath(u"missing.cue"_s)));
  Write("no CUE sheet\n");
  EXPECT_NE(QString(), cue_sheet.Load(filename_));

}

TEST_F(CueSheetTest, ChangesOnlyTheValues) {

  CueSheet cue_sheet;
  ASSERT_EQ(QString(), cue_sheet.Load(filename_));
  cue_sheet.SetValue(CueSheet::kAlbum, CueSheet::Field::Title, u"New \"album\"\nname"_s);
  cue_sheet.SetValue(CueSheet::kAlbum, CueSheet::Field::Disc, u"2"_s);
  cue_sheet.SetValue(CueSheet::kAlbum, CueSheet::Field::Genre, QString());
  cue_sheet.SetValue(0, CueSheet::Field::Title, u"Eins \u00e4\u4f60"_s);
  cue_sheet.SetValue(0, CueSheet::Field::Performer, QString());
  cue_sheet.SetValue(1, CueSheet::Field::Genre, u"Jazz"_s);
  cue_sheet.SetValue(2, CueSheet::Field::Title, u"Three"_s);
  ASSERT_EQ(QString(), cue_sheet.Save());

  QByteArray expected(kCue);
  expected.replace("REM GENRE Rock\r\n", "");
  expected.replace("TITLE \"Album\"\r\n", "TITLE \"New 'album' name\"\r\nREM DISCNUMBER 2\r\n");
  expected.replace("    TITLE \"One\"\r\n    PERFORMER \"Artist\"\r\n", u"    TITLE \"Eins \u00e4\u4f60\"\r\n"_s.toUtf8());
  expected.replace("  TRACK 02 AUDIO\r\n", "  TRACK 02 AUDIO\r\n    REM GENRE \"Jazz\"\r\n");
  expected.replace("  TRACK 03 AUDIO\r\n", "  TRACK 03 AUDIO\r\n    TITLE \"Three\"\r\n");
  EXPECT_EQ(expected.toStdString(), Read().toStdString());

  // The changes are the ones the player reads.
  CueSheet saved_cue_sheet;
  ASSERT_EQ(QString(), saved_cue_sheet.Load(filename_));
  EXPECT_EQ(u"New 'album' name"_s, saved_cue_sheet.Value(CueSheet::kAlbum, CueSheet::Field::Title));
  EXPECT_EQ(u"2"_s, saved_cue_sheet.Value(CueSheet::kAlbum, CueSheet::Field::Disc));
  EXPECT_EQ(u"Jazz"_s, saved_cue_sheet.Value(1, CueSheet::Field::Genre));

}

TEST_F(CueSheetTest, KeepsLineEndingsAndMissingLastOne) {

  Write("TITLE A\nTRACK 1 AUDIO\nINDEX 01 00:00:00");
  CueSheet cue_sheet;
  ASSERT_EQ(QString(), cue_sheet.Load(filename_));
  cue_sheet.SetValue(0, CueSheet::Field::Title, u"B"_s);
  ASSERT_EQ(QString(), cue_sheet.Save());
  EXPECT_EQ("TITLE A\nTRACK 1 AUDIO\n  TITLE \"B\"\nINDEX 01 00:00:00", Read().toStdString());

  Write("TRACK 1 AUDIO");
  ASSERT_EQ(QString(), cue_sheet.Load(filename_));
  cue_sheet.SetValue(0, CueSheet::Field::Title, u"B"_s);
  ASSERT_EQ(QString(), cue_sheet.Save());
  EXPECT_EQ("TRACK 1 AUDIO\n  TITLE \"B\"\n", Read().toStdString());

}

TEST_F(CueSheetTest, OtherEncodingIsSavedAsUtf8) {

  // Windows-1252.
  Write("PERFORMER \"Die \xC4rzte\"\nTITLE \"Ger\xE4usch und Gr\xFC\xDF""e\"\nFILE \"a.flac\" WAVE\n  TRACK 01 AUDIO\n    TITLE \"Sch\xF6n\"\n    INDEX 01 00:00:00\n");
  CueSheet cue_sheet;
  ASSERT_EQ(QString(), cue_sheet.Load(filename_));
  EXPECT_TRUE(cue_sheet.converted());
  EXPECT_EQ(u"Sch\u00f6n"_s, cue_sheet.Value(0, CueSheet::Field::Title));
  cue_sheet.SetValue(0, CueSheet::Field::Title, u"\u4f60\u597d"_s);
  ASSERT_EQ(QString(), cue_sheet.Save());
  EXPECT_TRUE(Read().startsWith("\xEF\xBB\xBFPERFORMER"));
  ASSERT_EQ(QString(), cue_sheet.Load(filename_));
  EXPECT_FALSE(cue_sheet.converted());
  EXPECT_EQ(u"\u4f60\u597d"_s, cue_sheet.Value(0, CueSheet::Field::Title));
  EXPECT_EQ(u"Die \u00c4rzte"_s, cue_sheet.Value(CueSheet::kAlbum, CueSheet::Field::Performer));

}

TEST_F(CueSheetTest, ChangedFileIsNotReplaced) {

  CueSheet cue_sheet;
  ASSERT_EQ(QString(), cue_sheet.Load(filename_));
  cue_sheet.SetValue(0, CueSheet::Field::Title, u"New"_s);
  Write("changed");
  EXPECT_NE(QString(), cue_sheet.Save());
  EXPECT_EQ("changed", Read().toStdString());

}

TEST_F(CueSheetTest, Dialog) {

  CueSheet cue_sheet;
  ASSERT_EQ(QString(), cue_sheet.Load(filename_));
  CueSheetDialog dialog(cue_sheet, 2);
  QSignalSpy spy(&dialog, &CueSheetDialog::Saved);
  QTableWidget *table = dialog.findChild<QTableWidget*>();
  ASSERT_TRUE(table);
  EXPECT_EQ(1, table->currentRow());
  EXPECT_FALSE(dialog.HasChanges());
  EXPECT_FALSE(table->item(0, CueSheetDialog::Column_Track)->flags().testFlag(Qt::ItemIsEditable));

  table->item(1, CueSheetDialog::Column_Title)->setText(u"New"_s);
  EXPECT_TRUE(dialog.HasChanges());
  dialog.accept();
  EXPECT_EQ(1, spy.count());
  EXPECT_EQ(QByteArray(kCue).replace("\"Two\"", "\"New\"").toStdString(), Read().toStdString());

}
