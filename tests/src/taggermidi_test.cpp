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

#include <optional>

#include <QtGlobal>
#ifdef Q_OS_LINUX
#  include <sys/resource.h>
#endif

#include "gtest_include.h"

#include <gst/gst.h>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QThread>

#include "constants/timeconstants.h"
#include "core/song.h"
#include "engine/gstmidi.h"
#include "tagger/taggerclient.h"
#include "tagger/taggermidi.h"
#include "tagger/taggertaglib.h"
#include "transcoder/transcoder.h"

using namespace Qt::Literals::StringLiterals;

namespace {

QByteArray BigEndian(const quint32 value, const int size) {
  QByteArray data;
  for (int i = size - 1; i >= 0; --i) {
    data.append(static_cast<char>((value >> (8 * i)) & 0xFF));
  }
  return data;
}

QByteArray Number(quint32 value) {
  QByteArray data(1, static_cast<char>(value & 0x7F));
  while (value >>= 7) {
    data.prepend(static_cast<char>((value & 0x7F) | 0x80));
  }
  return data;
}

QByteArray Header(const quint16 format, const quint16 tracks, const quint16 division) {
  return "MThd" + BigEndian(6, 4) + BigEndian(format, 2) + BigEndian(tracks, 2) + BigEndian(division, 2);
}

QByteArray Track(const QByteArray &events) {
  return "MTrk" + BigEndian(static_cast<quint32>(events.size()), 4) + events;
}

QByteArray Meta(const quint32 delta, const char type, const QByteArray &value) {
  return Number(delta) + '\xFF' + type + Number(static_cast<quint32>(value.size())) + value;
}

QByteArray Tempo(const quint32 delta, const quint32 tempo) { return Meta(delta, '\x51', BigEndian(tempo, 3)); }
QByteArray End(const quint32 delta = 0) { return Meta(delta, '\x2F', QByteArray()); }
QByteArray Note(const quint32 length) { return Number(0) + QByteArray("\x90\x3C\x64") + Number(length) + QByteArray("\x80\x3C\x00", 3); }

double LengthSec(const QByteArray &data) {
  const std::optional<MIDI::Info> info = MIDI::Parse(data);
  return info.has_value() ? static_cast<double>(info->length_nanosec) / static_cast<double>(kNsecPerSec) : -1.0;
}

QString WriteFile(const QTemporaryDir &dir, const QString &name, const QByteArray &data) {
  const QString filename = dir.filePath(name);
  QFile file(filename);
  EXPECT_TRUE(file.open(QIODevice::WriteOnly));
  EXPECT_EQ(data.size(), file.write(data));
  return filename;
}

}  // namespace

TEST(TaggerMidiTest, TitleAndLength) {

  const std::optional<MIDI::Info> info = MIDI::Parse(Header(0, 1, 480) + Track(Meta(0, '\x03', "Test Song") + Note(480) + Note(480) + End()));
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(u"Test Song"_s, info->title);
  EXPECT_TRUE(info->artist.isEmpty());
  // Two quarter notes with the default of 120 BPM.
  EXPECT_EQ(kNsecPerSec, info->length_nanosec);

}

// The tempo changes of the first track apply to the longer second track, whose name is the one of an instrument.
TEST(TaggerMidiTest, TempoChangesInOtherTrack) {

  const QByteArray data = Header(1, 2, 100) + Track(Tempo(0, 1000000) + Tempo(200, 250000) + End()) + Track(Meta(0, '\x03', "Piano") + Note(600) + End());
  EXPECT_DOUBLE_EQ(3.0, LengthSec(data));
  EXPECT_TRUE(MIDI::Parse(data)->title.isEmpty());

}

TEST(TaggerMidiTest, FramesPerSecond) {

  // 25 frames per second with 40 ticks each, the tempo is not used.
  EXPECT_DOUBLE_EQ(2.0, LengthSec(Header(0, 1, 0xE728) + Track(Tempo(0, 1000000) + Note(2000) + End())));
  // Without ticks per frame.
  EXPECT_DOUBLE_EQ(0.0, LengthSec(Header(0, 1, 0xE700) + Track(Note(2000) + End())));

}

TEST(TaggerMidiTest, RunningStatusAndOtherEvents) {

  const QByteArray events = Number(0) + QByteArray("\xC0\x05", 2) +           // Program change
                            Number(0) + QByteArray("\xF0\x03\x01\x02\xF7") +  // System exclusive
                            Number(0) + QByteArray("\x90\x3C\x64") +
                            Number(960) + QByteArray("\x3C\x00", 2) +         // Note with running status
                            End();
  EXPECT_DOUBLE_EQ(1.0, LengthSec(Header(0, 1, 480) + Track(events)));

}

TEST(TaggerMidiTest, KaraokeTitleAndArtist) {

  const QByteArray data = Header(1, 2, 480) + Track(Meta(0, '\x03', "Soft Karaoke") + End()) + Track(Meta(0, '\x01', "@LENGL") + Meta(0, '\x01', "@TThe Title") + Meta(0, '\x01', "@TThe Artist") + Meta(0, '\x01', "@TMore") + End());
  const std::optional<MIDI::Info> info = MIDI::Parse(data);
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(u"The Title"_s, info->title);
  EXPECT_EQ(u"The Artist"_s, info->artist);

}

TEST(TaggerMidiTest, TextEncoding) {

  const auto title = [](const QByteArray &text) { return MIDI::Parse(Header(0, 1, 480) + Track(Meta(0, '\x03', text) + End()))->title; };
  EXPECT_EQ(u"Für Elise"_s, title("F\xC3\xBCr Elise"));
  EXPECT_EQ(u"Für Elise"_s, title("F\xFCr Elise"));
  EXPECT_EQ(u"A B"_s, title(QByteArray(" A\0\x1B\nB ", 7)));
  EXPECT_EQ(MIDI::kMaxTextLength, title(QByteArray(100000, 'x')).size());

}

// No part of a valid file is a reason to crash or to read past the end, the length is never longer than the one of the whole file.
TEST(TaggerMidiTest, TruncatedFiles) {

  const QByteArray data = Header(1, 2, 480) + Track(Meta(0, '\x03', "Test") + Tempo(0, 500000) + End()) + Track(Note(480) + Note(480) + End());
  EXPECT_DOUBLE_EQ(1.0, LengthSec(data));
  for (qsizetype size = 0; size < data.size(); ++size) {
    EXPECT_LE(LengthSec(data.left(size)), 1.0) << size;
  }

}

// Replaces each byte with values which are the limits of sizes and events.
TEST(TaggerMidiTest, DamagedFiles) {

  const QByteArray data = Header(1, 2, 480) + Track(Meta(0, '\x03', "Test") + Tempo(0, 500000) + End()) + Track(Note(480) + Note(480) + End());
  for (qsizetype i = 0; i < data.size(); ++i) {
    for (const char value : { '\x00', '\x01', '\x7F', '\x80', '\xF0', '\xF1', '\xFF' }) {
      QByteArray damaged = data;
      damaged[i] = value;
      const std::optional<MIDI::Info> info = MIDI::Parse(damaged);
      if (!info.has_value()) continue;
      EXPECT_GE(info->length_nanosec, 0) << i;
      EXPECT_LE(info->length_nanosec, MIDI::kMaxLengthSec * kNsecPerSec) << i;
      EXPECT_LE(info->title.size(), MIDI::kMaxTextLength) << i;
      const QByteArray normalized = MIDI::Normalize(damaged);
      if (!normalized.isEmpty()) {
        EXPECT_NEAR(static_cast<double>(info->length_nanosec) / static_cast<double>(kNsecPerSec), LengthSec(normalized), 0.0001) << i;
      }
    }
  }

}

TEST(TaggerMidiTest, InvalidFiles) {

  EXPECT_FALSE(MIDI::Parse(QByteArray()).has_value());
  EXPECT_FALSE(MIDI::Parse("MThd").has_value());
  EXPECT_FALSE(MIDI::Parse(Header(0, 1, 480)).has_value());
  EXPECT_FALSE(MIDI::Parse("RIFF" + Track(Note(480))).has_value());
  // A header with a size past the end, and one which is too short.
  EXPECT_FALSE(MIDI::Parse("MThd" + BigEndian(0xFFFFFFFF, 4) + QByteArray(6, '\0') + Track(Note(480))).has_value());
  EXPECT_FALSE(MIDI::Parse("MThd" + BigEndian(2, 4) + QByteArray(6, '\0') + Track(Note(480))).has_value());
  // Without a division the length is not known.
  EXPECT_DOUBLE_EQ(0.0, LengthSec(Header(0, 1, 0) + Track(Note(480) + End())));

}

// The ticks multiplied by the tempo don't fit into 64 bits, and the length is not usable.
TEST(TaggerMidiTest, LengthTooLong) {

  QByteArray events = Tempo(0, 0xFFFFFF);
  for (int i = 0; i < 10000; ++i) events += End(0x0FFFFFFF).replace('\x2F', '\x06');
  EXPECT_DOUBLE_EQ(0.0, LengthSec(Header(0, 1, 1) + Track(events)));

}

// A small file can have many hours of audio.
TEST(TaggerMidiTest, MaximumLength) {

  // One tick is one second.
  const auto file = [](const quint32 seconds) -> QByteArray { return Header(0, 1, 1) + Track(Tempo(0, 1000000) + Note(seconds) + End()); };
  constexpr quint32 kMaxLengthSec = static_cast<quint32>(MIDI::kMaxLengthSec);
  EXPECT_DOUBLE_EQ(static_cast<double>(kMaxLengthSec), LengthSec(file(kMaxLengthSec)));
  EXPECT_FALSE(MIDI::Normalize(file(kMaxLengthSec)).isEmpty());
  EXPECT_DOUBLE_EQ(0.0, LengthSec(file(kMaxLengthSec + 1)));
  EXPECT_TRUE(MIDI::Normalize(file(kMaxLengthSec + 1)).isEmpty());

  EXPECT_FALSE(MIDI::Normalize(file(100), 100).isEmpty());
  EXPECT_TRUE(MIDI::Normalize(file(101), 100).isEmpty());

}

// The largest file, with the shortest possible events.
TEST(TaggerMidiTest, MemoryForManyEvents) {

  const int count = static_cast<int>((MIDI::kMaxFileSize - 100) / 2);
  const QByteArray data = Header(0, 1, 480) + Track(QByteArray("\x00\xC0\x01", 3) + QByteArray("\x00\x02", 2).repeated(count) + Number(480) + QByteArray("\xC0\x03") + End());
  ASSERT_LE(data.size(), MIDI::kMaxFileSize);

#ifdef Q_OS_LINUX
  struct rusage before{};
  ASSERT_EQ(0, getrusage(RUSAGE_SELF, &before));
#endif
  const QByteArray normalized = MIDI::Normalize(data);
#ifdef Q_OS_LINUX
  struct rusage after{};
  ASSERT_EQ(0, getrusage(RUSAGE_SELF, &after));
  // In KiB, it was more than 400 MiB with allocated data for each event.
  EXPECT_LT(after.ru_maxrss - before.ru_maxrss, 256 * 1024);
#endif

  // Each event has the status again.
  EXPECT_GT(normalized.size(), 3 * static_cast<qsizetype>(count));
  EXPECT_DOUBLE_EQ(0.5, LengthSec(normalized));

}

// The number of tracks and the size of the track in the file are wrong.
TEST(TaggerMidiTest, WrongSizes) {

  EXPECT_DOUBLE_EQ(0.5, LengthSec(Header(1, 0xFFFF, 480) + "MTrk" + BigEndian(0xFFFFFFFF, 4) + Note(480) + End()));
  // Unknown chunks are skipped.
  EXPECT_DOUBLE_EQ(0.5, LengthSec(Header(1, 1, 480) + "XFIH" + BigEndian(4, 4) + "abcd" + Track(Note(480) + End())));

}

// The normalized file has the same length, but with one track, one tempo and only valid events.
TEST(TaggerMidiTest, Normalize) {

  const QByteArray tempo_track = Track(Tempo(0, 1000000) + Tempo(200, 250000) + End());
  const QByteArray data = Header(1, 2, 100) + tempo_track + Track(Number(0) + QByteArray("\xF0\x05\x7E\x7F\x09\x01\xF7") + Number(300) + QByteArray("\x90\x3C\x64") + Number(300) + QByteArray("\x3C\x00", 2) + End());
  // The note starts after 2.25 seconds and has 0.75 seconds, with 50 microseconds for each tick.
  const QByteArray events = Tempo(0, 500000) + Number(0) + QByteArray("\xF0\x05\x7E\x7F\x09\x01\xF7") + Number(45000) + QByteArray("\x90\x3C\x64") + Number(15000) + QByteArray("\x90\x3C\x00", 3) + End();
  EXPECT_EQ(Header(0, 1, 10000) + Track(events), MIDI::Normalize(data));

  // Frames instead of a tempo, and a truncated file.
  EXPECT_DOUBLE_EQ(2.0, LengthSec(MIDI::Normalize(Header(0, 1, 0xE728) + Track(Note(2000) + End()))));
  EXPECT_DOUBLE_EQ(0.5, LengthSec(MIDI::Normalize(Header(0, 1, 480) + "MTrk" + BigEndian(1000, 4) + Note(480) + QByteArray("\x00\x90", 2))));

  // A pause which is too long for one delta time.
  const QByteArray pause = Header(0, 1, 1) + Track(Note(40000) + End());
  EXPECT_DOUBLE_EQ(20000.0, LengthSec(pause));
  EXPECT_DOUBLE_EQ(20000.0, LengthSec(MIDI::Normalize(pause)));

  EXPECT_TRUE(MIDI::Normalize("This is not a MIDI file.").isEmpty());
  EXPECT_TRUE(MIDI::Normalize(Header(0, 1, 480) + Track(End())).isEmpty());
  EXPECT_TRUE(MIDI::Normalize(Header(0, 1, 0) + Track(Note(480) + End())).isEmpty());

}

// The client reads MIDI files, with the values for the file, and only the ones with the content of a MIDI file.
TEST(TaggerMidiTest, ReadWithTaggerClient) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QByteArray data = Header(0, 1, 480) + Track(Meta(0, '\x03', "Test Song") + Note(960) + End());
  const QString filename = WriteFile(dir, u"tëst.MID"_s, data);
  const QString other_filename = WriteFile(dir, u"other.mid"_s, "This is not a MIDI file.");

  TaggerClient client;
  QThread thread;
  client.moveToThread(&thread);
  thread.start();

  EXPECT_TRUE(client.IsMediaFileBlocking(filename));
  EXPECT_FALSE(client.IsMediaFileBlocking(other_filename));

  Song song(Song::Source::Collection);
  song.set_title(u"Old title"_s);
  song.set_album(u"Old album"_s);
  EXPECT_TRUE(client.ReadFileBlocking(filename, song).success());
  EXPECT_TRUE(song.is_valid());
  EXPECT_EQ(Song::FileType::MIDI, song.filetype());
  EXPECT_EQ(u"Test Song"_s, song.title());
  EXPECT_TRUE(song.album().isEmpty());
  EXPECT_EQ(kNsecPerSec, song.length_nanosec());
  EXPECT_EQ(QUrl::fromLocalFile(filename), song.url());
  EXPECT_EQ(data.size(), song.filesize());
  EXPECT_FALSE(song.write_tags_supported());
  EXPECT_FALSE(song.rating_supported());

  Song other_song;
  EXPECT_FALSE(client.ReadFileBlocking(other_filename, other_song).success());

  thread.quit();
  thread.wait();

}

// TagLib would add a tag when it takes the events for the frames of an MPEG file, also when the file has another extension.
TEST(TaggerMidiTest, FileIsNeverWritten) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  QByteArray data = Header(0, 1, 480) + Track(Note(480) + End());
  for (int i = 0; i < 50; ++i) data += QByteArray("\xFF\xFB\x90\x64", 4) + QByteArray(413, '\0');

  for (const QString &name : { u"test.mid"_s, u"test.kar"_s, u"test.mp3"_s }) {
    const QString filename = WriteFile(dir, name, data);
    Song song;
    song.set_title(u"New title"_s);
    song.set_rating(0.8F);
    const TaggerTagLib tagger;
    EXPECT_FALSE(tagger.WriteFile(filename, song, SaveTagsOption::Tags, SaveTagCoverData(), TagID3v2Version::V4).success());
    EXPECT_FALSE(tagger.SaveSongRating(filename, 0.8F).success());
    EXPECT_FALSE(tagger.SaveSongPlaycount(filename, 5).success());
    QFile file(filename);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(data, file.readAll());
  }

}

// A missing sound font is reported as a missing plugin for the notes, other missing plugins are not about MIDI.
TEST(GstMidiTest, MissingPluginMessage) {

  gst_init(nullptr, nullptr);

  const auto is_midi = [](const char *type) {
    GstCaps *caps = gst_caps_new_empty_simple(type);
    GstMessage *message = gst_message_new_element(nullptr, gst_structure_new("missing-plugin", "type", G_TYPE_STRING, "decoder", "detail", GST_TYPE_CAPS, caps, nullptr));
    const bool result = GstMidi::IsMissingPluginMessage(message);
    gst_message_unref(message);
    gst_caps_unref(caps);
    return result;
  };
  EXPECT_TRUE(is_midi("audio/midi"));
  EXPECT_TRUE(is_midi("audio/x-midi-event"));
  EXPECT_FALSE(is_midi("audio/x-opus"));

  GstMessage *message = gst_message_new_element(nullptr, gst_structure_new("missing-plugin", "detail", G_TYPE_STRING, "audio/midi", nullptr));
  EXPECT_FALSE(GstMidi::IsMissingPluginMessage(message));
  gst_message_unref(message);

  EXPECT_FALSE(GstMidi::MissingPluginText().isEmpty());

}

// The selected sound font is set when the synthesizer is added inside of another bin, like by decodebin, but not one which doesn't exist.
TEST(GstMidiTest, SoundFontIsSet) {

  gst_init(nullptr, nullptr);
  GstElementFactory *factory = gst_element_factory_find("fluiddec");
  if (!factory) GTEST_SKIP() << "The FluidSynth plugin is not installed.";
  gst_object_unref(factory);

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString filename = WriteFile(dir, u"tëst.sf2"_s, "RIFF");

  const auto sound_font_of_synthesizer = []() {
    GstElement *pipeline = gst_pipeline_new(nullptr);
    GstMidi::Connect(pipeline);
    GstElement *bin = gst_bin_new(nullptr);
    gst_bin_add(GST_BIN(pipeline), bin);
    GstElement *synthesizer = gst_element_factory_make("fluiddec", nullptr);
    gst_bin_add(GST_BIN(bin), synthesizer);
    gchar *value = nullptr;
    g_object_get(G_OBJECT(synthesizer), "soundfont", &value, nullptr);
    const QString result = value ? QFile::decodeName(value) : QString();
    g_free(value);
    gst_object_unref(pipeline);
    return result;
  };

  GstMidi::SetSoundFont(filename);
  EXPECT_EQ(filename, sound_font_of_synthesizer());
  GstMidi::SetSoundFont(dir.filePath(u"missing.sf2"_s));
  EXPECT_TRUE(sound_font_of_synthesizer().isEmpty());
  GstMidi::SetSoundFont(QString());
  EXPECT_TRUE(sound_font_of_synthesizer().isEmpty());

}

namespace {

// Plays the file as fast as possible, returns the length of the audio in seconds, or -1 when there was an error.
double PlayedLengthSec(const QString &filename, const char *source, const qint64 max_length_sec = MIDI::kMaxLengthSec) {

  const QByteArray description = QByteArray(source) + " ! decodebin ! audioconvert ! fakesink name=sink sync=false";
  GstElement *pipeline = gst_parse_launch(description.constData(), nullptr);
  if (!pipeline) return -1.0;
  GstElement *src = gst_bin_get_by_name(GST_BIN(pipeline), "src");
  g_object_set(G_OBJECT(src), "location", QFile::encodeName(filename).constData(), nullptr);
  gst_object_unref(src);
  GstMidi::Connect(pipeline, max_length_sec);
  gst_element_set_state(pipeline, GST_STATE_PLAYING);

  double length = -1.0;
  GstBus *bus = gst_element_get_bus(pipeline);
  GstMessage *message = gst_bus_timed_pop_filtered(bus, 30 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
  if (message && GST_MESSAGE_TYPE(message) == GST_MESSAGE_EOS) {
    gint64 position = 0;
    GstElement *sink = gst_bin_get_by_name(GST_BIN(pipeline), "sink");
    if (gst_element_query_position(sink, GST_FORMAT_TIME, &position)) length = static_cast<double>(position) / GST_SECOND;
    // With a decoding time, the sink would play at the wrong speed after "scaletempo".
    GstSample *sample = nullptr;
    g_object_get(G_OBJECT(sink), "last-sample", &sample, nullptr);
    EXPECT_TRUE(sample);
    if (sample) {
      EXPECT_TRUE(GST_BUFFER_PTS_IS_VALID(gst_sample_get_buffer(sample)));
      EXPECT_FALSE(GST_BUFFER_DTS_IS_VALID(gst_sample_get_buffer(sample)));
      gst_sample_unref(sample);
    }
    gst_object_unref(sink);
  }
  if (message) gst_message_unref(message);
  gst_object_unref(bus);
  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_object_unref(pipeline);

  return length;

}

}  // namespace

// The tempo changes in the middle, and the file is truncated. GStreamer plays such files too short or not at all on its own, also when it doesn't read the file on its own, like for streams.
TEST(GstMidiTest, PlaysWithTheRightLength) {

  gst_init(nullptr, nullptr);

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString valid_filename = WriteFile(dir, u"valid.mid"_s, Header(0, 1, 480) + Track(Note(960) + End()));
  if (PlayedLengthSec(valid_filename, "filesrc name=src") < 0.0) GTEST_SKIP() << "The plugins for MIDI or a sound font are not installed.";

  const QString filename = WriteFile(dir, u"tempo.mid"_s, Header(1, 2, 100) + Track(Tempo(0, 1000000) + Tempo(200, 250000) + End()) + "MTrk" + BigEndian(1000, 4) + Note(600));
  EXPECT_NEAR(3.0, PlayedLengthSec(filename, "filesrc name=src"), 0.05);
  EXPECT_NEAR(3.0, PlayedLengthSec(filename, "filesrc name=src ! queue"), 0.05);

  // Longer than allowed, like for the analysis in the background.
  EXPECT_NEAR(3.0, PlayedLengthSec(filename, "filesrc name=src", 3), 0.05);
  EXPECT_LT(PlayedLengthSec(filename, "filesrc name=src", 2), 0.0);

  const QString damaged_filename = WriteFile(dir, u"damaged.mid"_s, Header(0, 1, 480) + "MTrk");
  EXPECT_LT(PlayedLengthSec(damaged_filename, "filesrc name=src"), 0.0);

}

// A MIDI file has no tags which could be copied, the title and the artist are from its content.
TEST(GstMidiTest, TranscodeKeepsTitleAndArtist) {

  gst_init(nullptr, nullptr);

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString filename = WriteFile(dir, u"test.kar"_s, Header(1, 2, 480) + Track(Meta(0, 0x01, "@TThe title") + Meta(0, 0x01, "@TThe artist") + End()) + Track(Note(960) + End()));
  if (PlayedLengthSec(filename, "filesrc name=src") < 0.0) GTEST_SKIP() << "The plugins for MIDI or a sound font are not installed.";

  const TranscoderPreset preset = Transcoder::PresetForFileType(Song::FileType::FLAC);
  if (Transcoder::BestElementForMimeType(GST_ELEMENT_FACTORY_TYPE_AUDIO_ENCODER, preset.codec_mimetype_).isEmpty()) GTEST_SKIP() << "The FLAC encoder is not installed.";

  const QString output = dir.filePath(u"test.flac"_s);
  Transcoder transcoder(nullptr, u"_taggermiditest"_s);
  QSignalSpy spy(&transcoder, &Transcoder::JobComplete);
  transcoder.AddJob(filename, preset, output);
  transcoder.Start();
  ASSERT_TRUE(spy.count() > 0 || spy.wait(30000));
  ASSERT_TRUE(spy.at(0).at(2).toBool());

  Song song;
  ASSERT_TRUE(TaggerTagLib().ReadFile(output, song).success());
  EXPECT_EQ(u"The title"_s, song.title());
  EXPECT_EQ(u"The artist"_s, song.artist());
  EXPECT_EQ(1000000000LL, song.length_nanosec());

}
