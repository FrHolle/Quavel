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

#include "config.h"

#include <gst/gst.h>

#include "gtest_include.h"

#include <QString>
#include <QStringList>
#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QCoreApplication>
#include <QList>
#include <QVariant>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "engine/gststartup.h"
#include "tagreader/tagreadertaglib.h"
#include "tagreader/tagreaderresult.h"
#include "transcoder/transcoder.h"

using std::make_shared;
using namespace Qt::Literals::StringLiterals;

class TranscoderTest {
 public:
  // Adds a running job without starting a pipeline, so a job can be finished with an output which was not transcoded.
  static quint64 AddRunningJob(Transcoder &transcoder, const QString &input, const QString &output) {
    Transcoder::Job job;
    job.input = input;
    job.output = output;
    job.output_key = Transcoder::OutputKey(job.output);
    SharedPtr<Transcoder::JobState> state = make_shared<Transcoder::JobState>(++transcoder.next_job_id_, job, &transcoder);
    state->output_existed_ = QFileInfo::exists(job.output);
    state->pipeline_ = gst_pipeline_new(nullptr);
    transcoder.current_jobs_ << state;
    transcoder.ReserveOutput(job.output_key);
    return state->id_;
  }

  // Handles the posted finished events, and waits until the tags and lyrics of the finished jobs are copied in the other thread.
  static void ProcessFinished(Transcoder &transcoder) {
    QCoreApplication::sendPostedEvents(&transcoder);
    transcoder.WaitForFinishingJobs();
  }

  static void PostFinished(Transcoder &transcoder, const quint64 job_id, const bool success) {
    for (const SharedPtr<Transcoder::JobState> &state : std::as_const(transcoder.current_jobs_)) {
      if (state->id_ == job_id) {
        state->PostFinished(success);
        return;
      }
    }
  }

  static QStringList CopyLyrics(const QString &input, const QString &output) { return Transcoder::CopyLyrics(input, output); }
};

namespace {

const QString kLyrics = u"Strawberry fields\nNothing is real"_s;
const QString kSyncedLyrics = u"[00:01.00]Strawberry fields\n[00:02.50]Nothing is real"_s;
const QString kOtherSyncedLyrics = u"[00:03.00]Living is easy\n[00:04.00]With eyes closed"_s;

class TranscoderLyricsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    GstStartup::Initialize();
    ASSERT_TRUE(temp_dir_.isValid());
  }

  // Copies a test file from the resources to the temporary directory, writable, since resources are read-only.
  QString CopyResource(const QString &extension, const QString &basename) const {
    const QString filename = temp_dir_.filePath(basename + u'.' + extension);
    if (!QFile::copy(u":/audio/strawberry."_s + extension, filename)) return QString();
    QFile::setPermissions(filename, QFile::ReadOwner | QFile::WriteOwner);
    return filename;
  }

  Song ReadSong(const QString &filename) const {
    Song song;
    const TagReaderResult result = tagreader_.ReadFile(filename, &song);
    EXPECT_TRUE(result.success()) << filename.toStdString() << ": " << result.error_string().toStdString();
    return song;
  }

  // The input file, a FLAC file with the lyrics and synchronized lyrics in its tags.
  // The test file has lyrics, so they are always saved, empty lyrics clear them.
  QString CreateInput(const QString &lyrics, const QString &synced_lyrics) const {
    const QString input = CopyResource(u"flac"_s, u"input"_s);
    if (input.isEmpty()) return QString();
    EXPECT_TRUE(tagreader_.SaveSongLyrics(input, lyrics).success());
    if (!synced_lyrics.isEmpty()) {
      EXPECT_TRUE(tagreader_.SaveSongSyncedLyrics(input, synced_lyrics).success());
    }
    return input;
  }

  static bool WriteFile(const QString &filename, const QByteArray &data) {
    QFile file(filename);
    if (!file.open(QIODevice::WriteOnly)) return false;
    const bool success = file.write(data) == data.size();
    file.close();
    return success;
  }

  static QByteArray ReadFileData(const QString &filename) {
    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly)) return QByteArray();
    return file.readAll();
  }

  QTemporaryDir temp_dir_;
  TagReaderTagLib tagreader_;
};

}  // namespace

// A successful job copies the lyrics and synchronized lyrics of the input to the output, which only got the tags GStreamer copies.
TEST_F(TranscoderLyricsTest, SuccessfulJobCopiesLyrics) {

  const QString input = CreateInput(kLyrics, kSyncedLyrics);
  ASSERT_FALSE(input.isEmpty());
  const QString output = CopyResource(u"mp3"_s, u"output"_s);
  ASSERT_FALSE(output.isEmpty());

  Transcoder transcoder;
  QSignalSpy log_spy(&transcoder, &Transcoder::LogLine);
  QSignalSpy complete_spy(&transcoder, &Transcoder::JobComplete);
  const quint64 job_id = TranscoderTest::AddRunningJob(transcoder, input, output);
  TranscoderTest::PostFinished(transcoder, job_id, true);
  TranscoderTest::ProcessFinished(transcoder);

  ASSERT_EQ(1, complete_spy.count());
  EXPECT_TRUE(complete_spy.at(0).at(2).toBool());
  // Only the line for the written file, no problems with the lyrics.
  for (const QList<QVariant> &arguments : std::as_const(log_spy)) {
    EXPECT_FALSE(arguments.at(0).toString().contains(u"lyrics"_s, Qt::CaseInsensitive)) << arguments.at(0).toString().toStdString();
  }

  const Song song = ReadSong(output);
  EXPECT_EQ(kLyrics, song.lyrics());
  EXPECT_EQ(kSyncedLyrics, song.synced_lyrics());

}

// A failed job doesn't touch the lyrics, its output is removed.
TEST_F(TranscoderLyricsTest, FailedJobDoesNotCopyLyrics) {

  const QString input = CreateInput(kLyrics, kSyncedLyrics);
  ASSERT_FALSE(input.isEmpty());
  const QString output = temp_dir_.filePath(u"output.mp3"_s);

  Transcoder transcoder;
  QSignalSpy log_spy(&transcoder, &Transcoder::LogLine);
  const quint64 job_id = TranscoderTest::AddRunningJob(transcoder, input, output);
  ASSERT_TRUE(WriteFile(output, "partial"));
  TranscoderTest::PostFinished(transcoder, job_id, false);
  TranscoderTest::ProcessFinished(transcoder);

  EXPECT_FALSE(QFile::exists(output));
  for (const QList<QVariant> &arguments : std::as_const(log_spy)) {
    EXPECT_FALSE(arguments.at(0).toString().contains(u"lyrics"_s, Qt::CaseInsensitive)) << arguments.at(0).toString().toStdString();
  }

}

// The lyrics are saved in the tags of each output format that can store them.
TEST_F(TranscoderLyricsTest, CopiesLyricsToEachFormat) {

  const QString input = CreateInput(kLyrics, kSyncedLyrics);
  ASSERT_FALSE(input.isEmpty());

  const QStringList extensions = { u"mp3"_s, u"flac"_s, u"ogg"_s, u"oga"_s, u"opus"_s, u"spx"_s, u"wv"_s, u"aif"_s, u"wav"_s };
  for (const QString &extension : extensions) {
    SCOPED_TRACE(extension.toStdString());
    const QString output = CopyResource(extension, u"output"_s);
    ASSERT_FALSE(output.isEmpty());

    EXPECT_EQ(QStringList(), TranscoderTest::CopyLyrics(input, output));

    const Song song = ReadSong(output);
    EXPECT_EQ(kLyrics, song.lyrics());
    EXPECT_EQ(kSyncedLyrics, song.synced_lyrics());
    EXPECT_FALSE(QFile::exists(temp_dir_.filePath(u"output.lrc"_s)));
  }

}

// Synchronized lyrics in an LRC file next to the input are embedded in the output, so they stay with the converted file.
TEST_F(TranscoderLyricsTest, CopiesSyncedLyricsFromLrcFile) {

  const QString input = CreateInput(kLyrics, QString());
  ASSERT_FALSE(input.isEmpty());
  ASSERT_TRUE(WriteFile(temp_dir_.filePath(u"input.lrc"_s), kSyncedLyrics.toUtf8()));
  const QString output = CopyResource(u"mp3"_s, u"output"_s);
  ASSERT_FALSE(output.isEmpty());

  EXPECT_EQ(QStringList(), TranscoderTest::CopyLyrics(input, output));

  const Song song = ReadSong(output);
  EXPECT_EQ(kLyrics, song.lyrics());
  EXPECT_EQ(kSyncedLyrics, song.synced_lyrics());
  EXPECT_FALSE(QFile::exists(temp_dir_.filePath(u"output.lrc"_s)));

}

// Like in the collection, the synchronized lyrics in the tags take precedence over an LRC file next to the input.
TEST_F(TranscoderLyricsTest, SyncedLyricsInTagsTakePrecedenceOverLrcFile) {

  const QString input = CreateInput(QString(), kSyncedLyrics);
  ASSERT_FALSE(input.isEmpty());
  ASSERT_TRUE(WriteFile(temp_dir_.filePath(u"input.lrc"_s), kOtherSyncedLyrics.toUtf8()));
  const QString output = CopyResource(u"ogg"_s, u"output"_s);
  ASSERT_FALSE(output.isEmpty());

  EXPECT_EQ(QStringList(), TranscoderTest::CopyLyrics(input, output));

  EXPECT_EQ(kSyncedLyrics, ReadSong(output).synced_lyrics());

}

// MP4 and ASF can't store synchronized lyrics in their tags, so they are saved to an LRC file next to the output.
TEST_F(TranscoderLyricsTest, SyncedLyricsSavedToLrcFileForFormatsWithoutSyncedLyrics) {

  const QString input = CreateInput(kLyrics, kSyncedLyrics);
  ASSERT_FALSE(input.isEmpty());

  for (const QString &extension : { u"m4a"_s, u"asf"_s }) {
    SCOPED_TRACE(extension.toStdString());
    const QString output = CopyResource(extension, u"output_"_s + extension);
    ASSERT_FALSE(output.isEmpty());

    EXPECT_EQ(QStringList(), TranscoderTest::CopyLyrics(input, output));

    EXPECT_EQ(kLyrics, ReadSong(output).lyrics());
    EXPECT_EQ(kSyncedLyrics.toUtf8(), ReadFileData(temp_dir_.filePath(u"output_"_s + extension + u".lrc"_s)));
  }

}

// An existing LRC file next to the output is never overwritten, it is reported when it has other lyrics.
TEST_F(TranscoderLyricsTest, ExistingLrcFileIsKept) {

  const QString input = CreateInput(kLyrics, kSyncedLyrics);
  ASSERT_FALSE(input.isEmpty());

  // Another LRC file is kept and reported.
  const QString output = CopyResource(u"m4a"_s, u"output"_s);
  ASSERT_FALSE(output.isEmpty());
  const QString lrc_filename = temp_dir_.filePath(u"output.lrc"_s);
  ASSERT_TRUE(WriteFile(lrc_filename, kOtherSyncedLyrics.toUtf8()));

  const QStringList messages = TranscoderTest::CopyLyrics(input, output);
  ASSERT_EQ(1, messages.count());
  EXPECT_TRUE(messages.first().contains(QDir::toNativeSeparators(lrc_filename)));
  EXPECT_EQ(kOtherSyncedLyrics.toUtf8(), ReadFileData(lrc_filename));
  // The plain lyrics are saved still.
  EXPECT_EQ(kLyrics, ReadSong(output).lyrics());

  // An LRC file with the same lyrics is not reported.
  const QString output_same = CopyResource(u"m4a"_s, u"output_same"_s);
  ASSERT_FALSE(output_same.isEmpty());
  const QString lrc_filename_same = temp_dir_.filePath(u"output_same.lrc"_s);
  ASSERT_TRUE(WriteFile(lrc_filename_same, kSyncedLyrics.toUtf8()));

  EXPECT_EQ(QStringList(), TranscoderTest::CopyLyrics(input, output_same));
  EXPECT_EQ(kSyncedLyrics.toUtf8(), ReadFileData(lrc_filename_same));

}

// Regression test: GStreamer can copy synchronized lyrics in LYRICS as plain lyrics, those are cleared when the input has no plain lyrics.
TEST_F(TranscoderLyricsTest, ClearsSyncedLyricsCopiedAsPlainLyrics) {

  const QString input = CreateInput(QString(), kSyncedLyrics);
  ASSERT_FALSE(input.isEmpty());
  const QString output = CopyResource(u"mp3"_s, u"output"_s);
  ASSERT_FALSE(output.isEmpty());
  ASSERT_TRUE(tagreader_.SaveSongLyrics(output, kSyncedLyrics).success());
  ASSERT_EQ(kSyncedLyrics, ReadSong(output).lyrics());

  EXPECT_EQ(QStringList(), TranscoderTest::CopyLyrics(input, output));

  const Song song = ReadSong(output);
  EXPECT_EQ(QString(), song.lyrics());
  EXPECT_EQ(kSyncedLyrics, song.synced_lyrics());

}

// An input without lyrics leaves the output alone.
TEST_F(TranscoderLyricsTest, InputWithoutLyricsLeavesOutputAlone) {

  const QString input = CreateInput(QString(), QString());
  ASSERT_FALSE(input.isEmpty());
  const QString output = CopyResource(u"mp3"_s, u"output"_s);
  ASSERT_FALSE(output.isEmpty());
  const QByteArray data = ReadFileData(output);

  EXPECT_EQ(QStringList(), TranscoderTest::CopyLyrics(input, output));

  EXPECT_EQ(data, ReadFileData(output));

}

// A failure is reported for the log, the job still succeeded.
TEST_F(TranscoderLyricsTest, ReportsOutputWhichCanNotBeRead) {

  const QString input = CreateInput(kLyrics, QString());
  ASSERT_FALSE(input.isEmpty());

  const QStringList messages = TranscoderTest::CopyLyrics(input, temp_dir_.filePath(u"missing.mp3"_s));
  EXPECT_EQ(1, messages.count());

}

// The whole transcode with GStreamer, for the encoders which are installed.
TEST_F(TranscoderLyricsTest, TranscodeCopiesLyrics) {

  const QString input = CreateInput(kLyrics, kSyncedLyrics);
  ASSERT_FALSE(input.isEmpty());

  int transcoded = 0;
  for (const Song::FileType filetype : { Song::FileType::MPEG, Song::FileType::OggVorbis, Song::FileType::FLAC }) {
    const TranscoderPreset preset = Transcoder::PresetForFileType(filetype);
    SCOPED_TRACE(preset.name_.toStdString());
    if (Transcoder::BestElementForMimeType(GST_ELEMENT_FACTORY_TYPE_AUDIO_ENCODER, preset.codec_mimetype_).isEmpty()) continue;
    if (!preset.muxer_mimetype_.isEmpty() && Transcoder::BestElementForMimeType(GST_ELEMENT_FACTORY_TYPE_MUXER, preset.muxer_mimetype_).isEmpty()) continue;

    const QString output = temp_dir_.filePath(u"transcoded."_s + preset.extension_);
    Transcoder transcoder(nullptr, u"_transcoderlyricstest"_s);
    QSignalSpy spy(&transcoder, &Transcoder::JobComplete);
    // The messages of GStreamer, for a failed job.
    QSignalSpy log_spy(&transcoder, &Transcoder::LogLine);
    transcoder.AddJob(input, preset, output);
    transcoder.Start();
    ASSERT_TRUE(spy.count() > 0 || spy.wait(60000));
    QStringList log;
    for (const QList<QVariant> &arguments : std::as_const(log_spy)) log << arguments.value(0).toString();
    // An encoder can be installed without the plugins it needs for the input, then the format is not tested here.
    if (!spy.at(0).at(2).toBool() && log.join(u'\n').contains(u"missing a plug-in"_s)) continue;
    ASSERT_TRUE(spy.at(0).at(2).toBool()) << log.join(u'\n').toStdString();

    const Song song = ReadSong(output);
    EXPECT_EQ(kLyrics, song.lyrics());
    EXPECT_EQ(kSyncedLyrics, song.synced_lyrics());
    ++transcoded;
  }

  if (transcoded == 0) {
    GTEST_SKIP() << "No GStreamer encoder for MP3, Ogg Vorbis or FLAC with all needed plugins is installed.";
  }

}
