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

#include <optional>

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QTemporaryDir>

#include "songeditor/lyricstab.h"
#include "utilities/lrcutils.h"
#include "utilities/strutils.h"
#include "utilities/transcriptutils.h"

#include "test_utils.h"

using namespace Qt::Literals::StringLiterals;

namespace {

// The same cases are used by the tests of the Android app.
QJsonArray TestCases(const QString &name) {

  QFile file(u":/transcripts.json"_s);
  EXPECT_TRUE(file.open(QIODevice::ReadOnly));
  const QJsonArray cases = QJsonDocument::fromJson(file.readAll()).object()[name].toArray();
  EXPECT_FALSE(cases.isEmpty());
  return cases;

}

TEST(TranscriptTest, ToLRC) {

  const QJsonArray cases = TestCases(u"to_lrc"_s);
  for (const QJsonValue &value : cases) {
    const QJsonObject test = value.toObject();
    SCOPED_TRACE(test["name"_L1].toString().toStdString());
    const QString lrc = Utilities::TranscriptToLRC(test["input"_L1].toString());
    EXPECT_EQ(lrc, test["lrc"_L1].toString());
    EXPECT_TRUE(Utilities::ParseLRC(lrc).has_value());
  }

}

TEST(TranscriptTest, FromLRC) {

  const QJsonArray cases = TestCases(u"from_lrc"_s);
  for (const QJsonValue &value : cases) {
    const QJsonObject test = value.toObject();
    SCOPED_TRACE(test["name"_L1].toString().toStdString());
    const QString lrc = test["lrc"_L1].toString();
    const qint64 length_ms = test["length_ms"_L1].toInteger();
    EXPECT_EQ(Utilities::LRCToSRT(lrc, length_ms), test["srt"_L1].toString());
    EXPECT_EQ(Utilities::LRCToVTT(lrc, length_ms), test["vtt"_L1].toString());
    EXPECT_EQ(Utilities::LRCToText(lrc), test["text"_L1].toString());
  }

}

TEST(TranscriptTest, ReadTranscriptFile) {

  QTemporaryDir temp_dir;
  ASSERT_TRUE(temp_dir.isValid());
  const QString filename = temp_dir.filePath(u"Kapitel 1.SRT"_s);
  QFile file(filename);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write("1\n00:00:01,000 --> 00:00:02,000\nHallo\n");
  file.close();
  EXPECT_EQ(Utilities::ReadLRCFile(filename), u"[00:01.00]Hallo"_s);

}

TEST(TranscriptTest, ImportedLyrics) {

  const QString srt = u"1\n00:00:01,000 --> 00:00:02,000\nHallo\n\n2\n00:00:02,000 --> 00:00:03,000\nWelt\n"_s;
  EXPECT_EQ(LyricsTab::ImportedLyrics(srt, true), u"[00:01.00]Hallo\n[00:02.00]Welt"_s);
  EXPECT_EQ(LyricsTab::ImportedLyrics(srt, false), u"Hallo\nWelt"_s);
  EXPECT_EQ(LyricsTab::ImportedLyrics(u"[00:01.00]Hallo\n"_s, true), u"[00:01.00]Hallo"_s);
  EXPECT_EQ(LyricsTab::ImportedLyrics(u"[00:01.00]Hallo\n"_s, false), u"Hallo"_s);
  EXPECT_TRUE(LyricsTab::ImportedLyrics(u"Hallo\nWelt\n"_s, true).isEmpty());
  EXPECT_EQ(LyricsTab::ImportedLyrics(u"Hallo\r\nWelt\r\n"_s, false), u"Hallo\nWelt"_s);

}

// These take minutes when the time grows with the square of the size.
TEST(TranscriptTest, LargeLines) {

  const QString cue = u"00:00:01.000 --> 00:00:02.000\n"_s;
  EXPECT_EQ(Utilities::TranscriptToLRC(cue + "<v"_L1 + QString(1000000, u' ') + u'\n'), u"[00:01.00]<v"_s);
  EXPECT_EQ(Utilities::TranscriptToLRC(cue + "<v   Anna>Hallo\n"_L1), u"[00:01.00]Anna: Hallo"_s);

  const std::optional<Utilities::LRCLines> lines = Utilities::ParseLRC(QStringLiteral("[00:01] ").repeated(200000) + "Hallo"_L1);
  ASSERT_TRUE(lines.has_value());
  EXPECT_EQ(lines->count(), 200000);
  EXPECT_EQ(lines->last().text, u"Hallo"_s);

  EXPECT_TRUE(Utilities::LRCToSRT(QStringLiteral("[00:01.00]a\n").repeated(200000), 0).endsWith("200000\n00:00:01,000 --> 00:00:11,000\na\n"_L1));

}

TEST(TranscriptTest, PlainTextForRichWidget) {

  EXPECT_EQ(Utilities::PlainTextForRichWidget(u"A & B\nC"_s), u"A & B\nC"_s);
  EXPECT_EQ(Utilities::PlainTextForRichWidget(u"<img src=\"a\">"_s), u"<p style=\"white-space:pre-wrap\">&lt;img src=&quot;a&quot;&gt;</p>"_s);

}

}  // namespace
