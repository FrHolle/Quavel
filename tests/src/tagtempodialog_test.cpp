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


#include "config.h"

#include "gtest_include.h"

#include <atomic>
#include <cmath>
#include <numbers>

#include <QApplication>
#include <QByteArray>
#include <QDataStream>
#include <QElapsedTimer>
#include <QFile>
#include <QIODevice>
#include <QList>
#include <QPushButton>
#include <QSignalSpy>
#include <QString>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QUrl>

#include "core/song.h"
#include "engine/tempoanalysis.h"
#include "tagtable/tagtablemodel.h"
#include "tagtable/tagtempodialog.h"
#include "tagtable/tempotapper.h"
#include "gststartup_test_utils.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr int kTimeoutMsec = 60000;

class TagTempoDialogTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.isValid());
    InitializeGStreamer();
  }

  // Writes a WAV file with short tones, or silence with a tempo of 0.
  QString WriteWav(const QString &name, const double bpm, const int seconds = 20) const {

    constexpr int kRate = 22050;
    const qint64 count = static_cast<qint64>(kRate) * seconds;
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    const quint32 size = static_cast<quint32>(count * 2);
    stream.writeRawData("RIFF", 4);
    stream << static_cast<quint32>(36 + size);
    stream.writeRawData("WAVEfmt ", 8);
    stream << static_cast<quint32>(16) << static_cast<quint16>(1) << static_cast<quint16>(1) << static_cast<quint32>(kRate) << static_cast<quint32>(kRate * 2) << static_cast<quint16>(2) << static_cast<quint16>(16);
    stream.writeRawData("data", 4);
    stream << size;
    for (qint64 i = 0; i < count; ++i) {
      double value = 0.0;
      if (bpm > 0.0) {
        const double time = std::fmod(static_cast<double>(i) / kRate, 60.0 / bpm);
        value = std::sin(2.0 * std::numbers::pi * 220.0 * time) * std::exp(-time * 20.0) * 20000.0;
      }
      stream << static_cast<qint16>(value);
    }

    const QString filename = dir_.filePath(name);
    QFile file(filename);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(data);
    return filename;

  }

  static Song MakeSong(const QString &filename, const float bpm = -1) {
    Song song;
    song.set_url(QUrl::fromLocalFile(filename));
    song.set_filetype(Song::FileType::WAV);
    song.set_bpm(bpm);
    song.set_valid(true);
    return song;
  }

  static QString NewBpm(const TagTempoDialog &dialog, const int row) { return Table(dialog)->item(row, TagTempoDialog::Column_New)->text(); }
  static bool IsChecked(const TagTempoDialog &dialog, const int row) { return Table(dialog)->item(row, TagTempoDialog::Column_File)->checkState() == Qt::Checked; }
  static QTableWidget *Table(const TagTempoDialog &dialog) { return dialog.findChild<QTableWidget*>(); }
  static QPushButton *Button(const TagTempoDialog &dialog, const QString &text) {
    const QList<QPushButton*> buttons = dialog.findChildren<QPushButton*>();
    for (QPushButton *button : buttons) {
      if (button->text().startsWith(text)) return button;
    }
    return nullptr;
  }

  QTemporaryDir dir_;
};

TEST_F(TagTempoDialogTest, AnalysisOfFiles) {

  const std::atomic<bool> cancelled = false;

  const TempoAnalysis::Result result = TempoAnalysis::Compute(WriteWav(u"120 Ä #1.wav"_s, 120.0), cancelled);
  ASSERT_EQ(result.status, TempoAnalysis::Status::Success);
  EXPECT_NEAR(result.estimate.bpm, 120.0, 0.5);

  EXPECT_EQ(TempoAnalysis::Compute(WriteWav(u"silence.wav"_s, 0.0), cancelled).status, TempoAnalysis::Status::NoTempo);
  EXPECT_EQ(TempoAnalysis::Compute(WriteWav(u"short.wav"_s, 120.0, 3), cancelled).status, TempoAnalysis::Status::NoTempo);
  EXPECT_EQ(TempoAnalysis::Compute(dir_.filePath(u"missing.wav"_s), cancelled).status, TempoAnalysis::Status::Error);

  QFile file(dir_.filePath(u"text.mp3"_s));
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write(QByteArray("This is not audio. ").repeated(1000));
  file.close();
  EXPECT_EQ(TempoAnalysis::Compute(file.fileName(), cancelled).status, TempoAnalysis::Status::Error);

  const std::atomic<bool> already_cancelled = true;
  EXPECT_EQ(TempoAnalysis::Compute(dir_.filePath(u"silence.wav"_s), already_cancelled).status, TempoAnalysis::Status::Cancelled);

}

TEST_F(TagTempoDialogTest, SuggestionsAndChanges) {

  TagTableModel model;
  model.SetSongs(SongList() << MakeSong(WriteWav(u"other.wav"_s, 0.0)) << MakeSong(WriteWav(u"a.wav"_s, 120.0)) << MakeSong(WriteWav(u"b.wav"_s, 100.0), 99) << MakeSong(WriteWav(u"c.wav"_s, 0.0)));

  TagTempoDialog dialog(&model, QList<int>() << 1 << 2 << 3);
  QSignalSpy spy(&dialog, &TagTempoDialog::AnalysisFinished);
  ASSERT_TRUE(spy.count() > 0 || spy.wait(kTimeoutMsec));

  // Only the file without BPM is checked, the BPM of the other one are kept.
  EXPECT_EQ(NewBpm(dialog, 0), u"120"_s);
  EXPECT_TRUE(IsChecked(dialog, 0));
  EXPECT_EQ(NewBpm(dialog, 1), u"100"_s);
  EXPECT_FALSE(IsChecked(dialog, 1));
  EXPECT_EQ(NewBpm(dialog, 2), QString());
  EXPECT_FALSE(IsChecked(dialog, 2));

  QList<TagTableModel::Change> changes = dialog.Changes();
  ASSERT_EQ(changes.count(), 1);
  EXPECT_EQ(changes.first().row, 1);
  EXPECT_EQ(changes.first().field, u"bpm"_s);
  EXPECT_EQ(changes.first().value, u"120"_s);

  // Half and double
  Table(dialog)->selectRow(0);
  QPushButton *button_half = Button(dialog, u"Half"_s);
  QPushButton *button_double = Button(dialog, u"Double"_s);
  ASSERT_NE(button_half, nullptr);
  ASSERT_NE(button_double, nullptr);
  button_half->click();
  EXPECT_EQ(NewBpm(dialog, 0), u"60"_s);
  button_double->click();
  button_double->click();
  EXPECT_EQ(NewBpm(dialog, 0), u"240"_s);
  // There is nothing above the highest tempo.
  for (int i = 0; i < 5; ++i) button_double->click();
  EXPECT_EQ(NewBpm(dialog, 0), u"960"_s);

  // Typing a tempo checks the file, a text which is not a tempo removes it.
  QTableWidgetItem *item = Table(dialog)->item(2, TagTempoDialog::Column_New);
  item->setText(u"92,5"_s);
  EXPECT_EQ(NewBpm(dialog, 2), u"92.5"_s);
  EXPECT_TRUE(IsChecked(dialog, 2));
  item->setText(u"fast"_s);
  EXPECT_EQ(NewBpm(dialog, 2), QString());
  EXPECT_FALSE(IsChecked(dialog, 2));

  // The tempo of the file is replaced when it's checked, and one step undoes it.
  Table(dialog)->item(1, TagTempoDialog::Column_File)->setCheckState(Qt::Checked);
  changes = dialog.Changes();
  EXPECT_EQ(changes.count(), 2);
  model.ApplyChanges(changes, dialog.windowTitle());
  EXPECT_EQ(model.Value(1, u"bpm"_s), u"960"_s);
  EXPECT_EQ(model.Value(2, u"bpm"_s), u"100"_s);
  EXPECT_EQ(model.Value(3, u"bpm"_s), QString());

}

TEST_F(TagTempoDialogTest, TypedTempoIsKeptWhenTheAnalysisFinishes) {

  TagTableModel model;
  model.SetSongs(SongList() << MakeSong(WriteWav(u"a.wav"_s, 120.0)));
  TagTempoDialog dialog(&model, QList<int>() << 0);
  QSignalSpy spy(&dialog, &TagTempoDialog::AnalysisFinished);
  // The result is delivered by the event loop, so it's always after this.
  Table(dialog)->item(0, TagTempoDialog::Column_New)->setText(u"77"_s);
  ASSERT_TRUE(spy.wait(kTimeoutMsec));
  EXPECT_EQ(NewBpm(dialog, 0), u"77"_s);
  EXPECT_TRUE(IsChecked(dialog, 0));

}

// Closing the dialog must not wait for all files.
TEST_F(TagTempoDialogTest, ClosingCancelsTheAnalysis) {

  const QString filename = WriteWav(u"long.wav"_s, 120.0, 300);
  SongList songs;
  QList<int> rows;
  for (int i = 0; i < 200; ++i) {
    songs << MakeSong(filename);
    rows << i;
  }
  TagTableModel model;
  model.SetSongs(songs);

  QElapsedTimer timer;
  {
    TagTempoDialog dialog(&model, rows);
    dialog.show();
    QApplication::processEvents();
    timer.start();
  }
  EXPECT_LT(timer.elapsed(), 10000);

}

TEST(TempoTapperTest, MeasuresTempo) {

  TempoTapper tapper;
  EXPECT_FALSE(tapper.Bpm().has_value());
  // 120 BPM with inaccurate taps in between
  for (const qint64 msec : { 1000, 1520, 1980, 2510, 3000 }) tapper.AddTap(msec);
  ASSERT_TRUE(tapper.Bpm().has_value());
  EXPECT_DOUBLE_EQ(*tapper.Bpm(), 120.0);

  // A pause starts again.
  tapper.AddTap(3000 + TempoTapper::kMaxPauseMsec + 1);
  EXPECT_EQ(tapper.count(), 1);
  EXPECT_FALSE(tapper.Bpm().has_value());

  // Two taps at the same time count once.
  tapper.Reset();
  for (const qint64 msec : { 0, 0, 0, 0 }) tapper.AddTap(msec);
  EXPECT_EQ(tapper.count(), 1);

}

}  // namespace
