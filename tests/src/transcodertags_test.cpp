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

#include <tuple>

#include <gst/gst.h>

#include "gtest_include.h"

#include <taglib/attachedpictureframe.h>
#include <taglib/flacfile.h>
#include <taglib/flacpicture.h>
#include <taglib/id3v2tag.h>
#include <taglib/mp4coverart.h>
#include <taglib/mp4file.h>
#include <taglib/mp4item.h>
#include <taglib/mp4tag.h>
#include <taglib/mpegfile.h>
#include <taglib/opusfile.h>
#include <taglib/popularimeterframe.h>
#include <taglib/synchronizedlyricsframe.h>
#include <taglib/textidentificationframe.h>
#include <taglib/tpropertymap.h>
#include <taglib/unsynchronizedlyricsframe.h>
#include <taglib/vorbisfile.h>

#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QFile>
#include <QImage>
#include <QList>
#include <QMap>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include "core/song.h"
#include "engine/gststartup.h"
#include "tagreader/tagreaderresult.h"
#include "tagreader/tagreadertaglib.h"
#include "transcoder/transcoder.h"
#include "utilities/lrcutils.h"
#include "utilities/replaygainutils.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=non-pod-global-static,returning-void-expression

namespace {

const QString kSyncedLyrics = u"[00:00.10]Line one\n[00:00.50]Line two"_s;
const QString kLyrics = u"Line one\nLine two"_s;

using Picture = TagLib::FLAC::Picture;

struct PictureInfo {
  Picture::Type type;
  QString description;
  QString mimetype;
  QByteArray data;
  bool operator==(const PictureInfo &other) const { return type == other.type && description == other.description && mimetype == other.mimetype && data == other.data; }
};

QByteArray ColorPNG(const Qt::GlobalColor color) {

  QImage image(4, 4, QImage::Format_RGB32);
  image.fill(color);
  QByteArray data;
  QBuffer buffer(&data);
  buffer.open(QIODevice::WriteOnly);
  image.save(&buffer, "PNG");
  return data;

}

// The front and back cover, two booklet pages and the medium.
QList<PictureInfo> AllPictures() {

  return QList<PictureInfo>() << PictureInfo{ Picture::FrontCover, u"Front"_s, u"image/png"_s, ColorPNG(Qt::red) }
                              << PictureInfo{ Picture::BackCover, u"Back"_s, u"image/png"_s, ColorPNG(Qt::green) }
                              << PictureInfo{ Picture::LeafletPage, u"Booklet 1"_s, u"image/png"_s, ColorPNG(Qt::blue) }
                              << PictureInfo{ Picture::LeafletPage, u"Booklet 2"_s, u"image/png"_s, ColorPNG(Qt::yellow) }
                              << PictureInfo{ Picture::Media, u"CD"_s, u"image/png"_s, ColorPNG(Qt::black) };

}

TagLib::ByteVector ToByteVector(const QByteArray &data) { return TagLib::ByteVector(data.constData(), static_cast<uint>(data.size())); }

TagLib::String ToTString(const QString &text) { return TagReaderTagLib::QStringToTagLibString(text); }

Picture *NewFLACPicture(const PictureInfo &info) {

  Picture *picture = new Picture();
  picture->setType(info.type);
  picture->setDescription(ToTString(info.description));
  picture->setMimeType(ToTString(info.mimetype));
  picture->setData(ToByteVector(info.data));
  return picture;

}

QMap<QString, QStringList> AllFields() {

  return QMap<QString, QStringList> {
    { u"TITLE"_s, { u"Title"_s } },
    { u"ARTIST"_s, { u"Artist 1"_s, u"Artist 2"_s } },
    { u"ALBUM"_s, { u"Album"_s } },
    { u"ALBUMARTIST"_s, { u"Album artist"_s } },
    { u"GENRE"_s, { u"Rock"_s, u"Pop"_s } },
    { u"DATE"_s, { u"2020-05-17"_s } },
    { u"TRACKNUMBER"_s, { u"3/12"_s } },
    { u"DISCNUMBER"_s, { u"1/2"_s } },
    { u"COMPOSER"_s, { u"Composer 1"_s, u"Composer 2"_s } },
    { u"LYRICIST"_s, { u"Lyricist"_s } },
    { u"CONDUCTOR"_s, { u"Conductor"_s } },
    { u"BPM"_s, { u"128"_s } },
    { u"ISRC"_s, { u"DE1234567890"_s } },
    { u"LABEL"_s, { u"Label"_s } },
    { u"MOOD"_s, { u"Happy"_s } },
    { u"COMMENT"_s, { u"Comment"_s } },
    { u"REPLAYGAIN_TRACK_GAIN"_s, { u"-7.00 dB"_s } },
    { u"REPLAYGAIN_TRACK_PEAK"_s, { u"0.98"_s } },
    { u"REPLAYGAIN_ALBUM_GAIN"_s, { u"+2.50 dB"_s } },
    { u"REPLAYGAIN_ALBUM_PEAK"_s, { u"0.99"_s } },
    { u"MY OWN FIELD"_s, { u"Value 1"_s, u"Value 2"_s } },
  };

}

// The input extension and the output extension.
using TranscoderTagsParam = std::tuple<QString, QString>;

class TranscoderTagsTest : public ::testing::TestWithParam<TranscoderTagsParam> {
 protected:
  void SetUp() override {
    GstStartup::Initialize();
    ASSERT_TRUE(temp_dir_.isValid());
  }

  QString CopyResource(const QString &extension, const QString &basename) const {
    const QString filename = temp_dir_.filePath(basename + u'.' + extension);
    if (!QFile::copy(u":/audio/strawberry."_s + extension, filename)) return QString();
    QFile::setPermissions(filename, QFile::ReadOwner | QFile::WriteOwner);
    return filename;
  }

  // Creates an input file with all the fields, lyrics and pictures the format supports.
  QString CreateInput(const QString &extension) const {

    const QString input = CopyResource(extension, u"input"_s);
    const QByteArray filename = QFile::encodeName(input);
    // Taggers write the other fields of MP4 as freeform items with their own names, the ReplayGain items have lower case names.
    const QStringList freeform_keys = { u"MY OWN FIELD"_s, u"REPLAYGAIN_TRACK_GAIN"_s, u"REPLAYGAIN_TRACK_PEAK"_s, u"REPLAYGAIN_ALBUM_GAIN"_s, u"REPLAYGAIN_ALBUM_PEAK"_s };
    QMap<QString, QStringList> fields = AllFields();
    if (extension == "m4a"_L1) {
      for (const QString &key : freeform_keys) fields.remove(key);
    }
    // Opus files have the R128 gain tags instead of ReplayGain, these are the same gains.
    if (extension == "opus"_L1) {
      fields.removeIf([](const QMap<QString, QStringList>::iterator it) { return it.key().startsWith("REPLAYGAIN_"_L1); });
      fields.insert(u"R128_TRACK_GAIN"_s, QStringList(u"-3072"_s));
      fields.insert(u"R128_ALBUM_GAIN"_s, QStringList(u"-640"_s));
    }
    QStringList unsupported_keys;
    EXPECT_TRUE(tagreader_.WriteProperties(input, fields, &unsupported_keys).success());
    EXPECT_EQ(QStringList(), unsupported_keys);
    EXPECT_TRUE(tagreader_.SaveSongLyrics(input, kLyrics).success());
    if (extension != "m4a"_L1) {
      EXPECT_TRUE(tagreader_.SaveSongSyncedLyrics(input, kSyncedLyrics).success());
    }

    const QList<PictureInfo> pictures = AllPictures();
    if (extension == "mp3"_L1) {
      TagLib::MPEG::File file(filename.constData());
      file.ID3v2Tag(true)->removeFrames("APIC");
      for (const PictureInfo &info : pictures) {
        TagLib::ID3v2::AttachedPictureFrame *frame = new TagLib::ID3v2::AttachedPictureFrame;
        frame->setType(static_cast<TagLib::ID3v2::AttachedPictureFrame::Type>(info.type));
        frame->setDescription(ToTString(info.description));
        // Some taggers write the wrong MIME type.
        frame->setMimeType("image/x-wrong");
        frame->setPicture(ToByteVector(info.data));
        file.ID3v2Tag()->addFrame(frame);
      }
      EXPECT_TRUE(file.save());
    }
    else if (extension == "flac"_L1) {
      TagLib::FLAC::File file(filename.constData());
      file.removePictures();
      for (const PictureInfo &info : pictures) file.addPicture(NewFLACPicture(info));
      EXPECT_TRUE(file.save());
    }
    else if (extension == "ogg"_L1) {
      TagLib::Ogg::Vorbis::File file(filename.constData());
      file.tag()->removeAllPictures();
      for (const PictureInfo &info : pictures) file.tag()->addPicture(NewFLACPicture(info));
      EXPECT_TRUE(file.save());
    }
    else if (extension == "opus"_L1) {
      TagLib::Ogg::Opus::File file(filename.constData());
      file.tag()->removeAllPictures();
      for (const PictureInfo &info : pictures) file.tag()->addPicture(NewFLACPicture(info));
      EXPECT_TRUE(file.save());
    }
    else if (extension == "m4a"_L1) {
      TagLib::MP4::File file(filename.constData());
      TagLib::MP4::CoverArtList covers;
      for (const PictureInfo &info : pictures) covers.append(TagLib::MP4::CoverArt(TagLib::MP4::CoverArt::PNG, ToByteVector(info.data)));
      file.tag()->setItem("covr", covers);
      file.tag()->setItem("----:com.apple.iTunes:iTunSMPB", TagLib::StringList(" 00000000 00000840"));
      const QMap<QString, QStringList> all_fields = AllFields();
      for (const QString &key : freeform_keys) {
        TagLib::StringList values;
        for (const QString &value : all_fields.value(key)) values.append(ToTString(value));
        file.tag()->setItem(ToTString(u"----:com.apple.iTunes:"_s + (key.startsWith("REPLAYGAIN_"_L1) ? key.toLower() : key)), values);
      }
      EXPECT_TRUE(file.save());
    }

    return input;

  }

  static PictureInfo ToPictureInfo(const Picture *picture) {
    return PictureInfo{ picture->type(), TagReaderTagLib::TagLibStringToQString(picture->description()), TagReaderTagLib::TagLibStringToQString(picture->mimeType()), QByteArray(picture->data().data(), picture->data().size()) };
  }

  static QList<PictureInfo> ReadPictures(const QString &filename) {

    QList<PictureInfo> pictures;
    const QByteArray encoded_filename = QFile::encodeName(filename);
    if (filename.endsWith(".opus"_L1)) {
      TagLib::Ogg::Opus::File file(encoded_filename.constData());
      for (const Picture *picture : file.tag()->pictureList()) pictures << ToPictureInfo(picture);
    }
    else if (filename.endsWith(".flac"_L1)) {
      TagLib::FLAC::File file(encoded_filename.constData());
      for (const Picture *picture : file.pictureList()) pictures << ToPictureInfo(picture);
      // The pictures are picture blocks, not in the Vorbis comment.
      EXPECT_TRUE(!file.hasXiphComment() || file.xiphComment()->pictureList().isEmpty());
    }
    else if (filename.endsWith(".m4a"_L1)) {
      TagLib::MP4::File file(encoded_filename.constData());
      const TagLib::MP4::CoverArtList covers = file.tag()->item("covr").toCoverArtList();
      for (const TagLib::MP4::CoverArt &cover : covers) {
        EXPECT_EQ(TagLib::MP4::CoverArt::PNG, cover.format());
        pictures << PictureInfo{ pictures.isEmpty() ? Picture::FrontCover : Picture::Other, QString(), u"image/png"_s, QByteArray(cover.data().data(), cover.data().size()) };
      }
    }
    return pictures;

  }

  QMap<QString, QStringList> ReadProperties(const QString &filename) const {

    QMap<QString, QStringList> properties;
    EXPECT_TRUE(tagreader_.ReadProperties(filename, &properties).success());
    return properties;

  }

  void CheckOutput(const QString &output, const QString &input_extension) const {

    const QMap<QString, QStringList> properties = ReadProperties(output);

    QMap<QString, QStringList> expected = AllFields();
    if (output.endsWith(".m4a"_L1)) {
      // MP4 has the total in the item of the number.
      EXPECT_FALSE(properties.contains(u"TRACKTOTAL"_s));
    }
    else {
      expected[u"TRACKNUMBER"_s] = QStringList(u"3"_s);
      expected[u"TRACKTOTAL"_s] = QStringList(u"12"_s);
      expected[u"DISCNUMBER"_s] = QStringList(u"1"_s);
      expected[u"DISCTOTAL"_s] = QStringList(u"2"_s);
    }
    if (output.endsWith(".opus"_L1)) {
      expected.removeIf([](const QMap<QString, QStringList>::iterator it) { return it.key().startsWith("REPLAYGAIN_"_L1); });
      // -18 LUFS to -23 LUFS is -5 dB, in 1/256 dB.
      expected[u"R128_TRACK_GAIN"_s] = QStringList(u"-3072"_s);
      expected[u"R128_ALBUM_GAIN"_s] = QStringList(u"-640"_s);
      for (const QString &key : properties.keys()) {
        EXPECT_FALSE(key.startsWith("REPLAYGAIN_"_L1)) << key.toStdString();
      }
    }
    else {
      // The R128 gain of an Opus input is converted to ReplayGain, there are no peaks.
      if (input_extension == "opus"_L1) {
        expected[u"REPLAYGAIN_TRACK_GAIN"_s] = QStringList(u"-7.00 dB"_s);
        expected[u"REPLAYGAIN_ALBUM_GAIN"_s] = QStringList(u"+2.50 dB"_s);
        expected.remove(u"REPLAYGAIN_TRACK_PEAK"_s);
        expected.remove(u"REPLAYGAIN_ALBUM_PEAK"_s);
      }
      for (const QString &key : properties.keys()) {
        EXPECT_FALSE(key.startsWith("R128_"_L1)) << key.toStdString();
      }
    }
    for (QMap<QString, QStringList>::const_iterator it = expected.constBegin(); it != expected.constEnd(); ++it) {
      EXPECT_EQ(it.value(), properties.value(it.key())) << it.key().toStdString();
    }
    EXPECT_FALSE(properties.contains(u"ITUNSMPB"_s));

    if (output.endsWith(".m4a"_L1)) {
      // Like other taggers, ReplayGain items have lower case names.
      TagLib::MP4::File file(QFile::encodeName(output).constData());
      EXPECT_TRUE(file.tag()->contains("----:com.apple.iTunes:replaygain_track_gain"));
      EXPECT_TRUE(file.tag()->contains("----:com.apple.iTunes:FMPS_Rating") || !properties.contains(u"FMPS_RATING"_s));
    }

    QList<PictureInfo> expected_pictures = AllPictures();
    if (input_extension == "m4a"_L1 || output.endsWith(".m4a"_L1)) {
      // MP4 only has the pictures, without types and descriptions.
      for (PictureInfo &info : expected_pictures) {
        info.description.clear();
        if (info.type != Picture::FrontCover) info.type = Picture::Other;
      }
    }
    EXPECT_EQ(expected_pictures, ReadPictures(output));

  }

  QTemporaryDir temp_dir_;
  TagReaderTagLib tagreader_;
};

Song::FileType FileTypeForExtension(const QString &extension) {

  if (extension == "opus"_L1) return Song::FileType::OggOpus;
  if (extension == "flac"_L1) return Song::FileType::FLAC;
  return Song::FileType::MP4;

}

}  // namespace

// The whole transcode with GStreamer.
TEST_P(TranscoderTagsTest, TranscodeKeepsTags) {

  const auto &[input_extension, output_extension] = GetParam();
  TranscoderPreset preset = Transcoder::PresetForFileType(FileTypeForExtension(output_extension));
  if (Transcoder::BestElementForMimeType(GST_ELEMENT_FACTORY_TYPE_ENCODER, preset.codec_mimetype_).isEmpty()) {
    GTEST_SKIP() << "No GStreamer encoder for " << output_extension.toStdString() << " is installed.";
  }

  const QString input = CreateInput(input_extension);
  const QString output = temp_dir_.filePath(u"output."_s + output_extension);
  Transcoder transcoder(nullptr, u"_transcodertagstest"_s);
  QSignalSpy spy(&transcoder, &Transcoder::JobComplete);
  transcoder.AddJob(input, preset, output);
  transcoder.Start();
  ASSERT_TRUE(spy.count() > 0 || spy.wait(60000));
  if (!spy.at(0).at(2).toBool()) {
    GTEST_SKIP() << "No GStreamer decoder for " << input_extension.toStdString() << " is installed.";
  }

  CheckOutput(output, input_extension);

  Song song;
  ASSERT_TRUE(tagreader_.ReadFile(output, &song).success());
  EXPECT_EQ(kLyrics, song.lyrics());
  if (input_extension == "m4a"_L1) {
    EXPECT_TRUE(song.synced_lyrics().isEmpty());
  }
  else if (output_extension == "m4a"_L1) {
    // MP4 can't store synchronized lyrics in its tags, they are saved in an LRC file next to the output.
    EXPECT_EQ(kSyncedLyrics, Utilities::ReadLRCFile(Utilities::LRCFilename(output)));
  }
  else {
    EXPECT_EQ(kSyncedLyrics, song.synced_lyrics());
  }

  // Opus and FLAC have plain lyrics in LYRICS, unless it has the synchronized lyrics.
  const QMap<QString, QStringList> properties = ReadProperties(output);
  if (output_extension != "m4a"_L1) {
    if (input_extension == "m4a"_L1) {
      EXPECT_EQ(QStringList(kLyrics), properties.value(u"LYRICS"_s));
      EXPECT_FALSE(properties.contains(u"UNSYNCEDLYRICS"_s));
    }
    else {
      EXPECT_EQ(QStringList(kSyncedLyrics), properties.value(u"LYRICS"_s));
      EXPECT_EQ(QStringList(kLyrics), properties.value(u"UNSYNCEDLYRICS"_s));
    }
  }
  else if (output_extension == "m4a"_L1) {
    EXPECT_EQ(QStringList(kLyrics), properties.value(u"LYRICS"_s));
  }

}

// The tags are copied without GStreamer too, the output is a file with other tags.
TEST_P(TranscoderTagsTest, CopyTags) {

  const auto &[input_extension, output_extension] = GetParam();
  const QString input = CreateInput(input_extension);
  const QString output = CopyResource(output_extension, u"output"_s);
  QStringList unsupported_keys;
  ASSERT_TRUE(tagreader_.CopyTags(input, output, &unsupported_keys).success());
  EXPECT_EQ(QStringList(), unsupported_keys);
  CheckOutput(output, input_extension);

}

INSTANTIATE_TEST_SUITE_P(Formats, TranscoderTagsTest, ::testing::Combine(::testing::Values(u"mp3"_s, u"flac"_s, u"m4a"_s, u"ogg"_s, u"opus"_s), ::testing::Values(u"opus"_s, u"flac"_s, u"m4a"_s)), [](const ::testing::TestParamInfo<TranscoderTagsParam> &param_info) { return QString(std::get<0>(param_info.param) + u"_to_"_s + std::get<1>(param_info.param)).toStdString(); });

// Frames which only ID3v2 has are saved in the fields which are used for them in Vorbis comments.
TEST_F(TranscoderTagsTest, CopyID3v2Frames) {

  const QString input = CopyResource(u"mp3"_s, u"input"_s);
  {
    TagLib::MPEG::File file(QFile::encodeName(input).constData());
    ASSERT_TRUE(file.strip());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->setTitle("Title");
    TagLib::ID3v2::TextIdentificationFrame *grouping = new TagLib::ID3v2::TextIdentificationFrame("TIT1", TagLib::String::UTF8);
    grouping->setText("Grouping");
    tag->addFrame(grouping);
    TagLib::ID3v2::TextIdentificationFrame *musicians = new TagLib::ID3v2::TextIdentificationFrame("TMCL", TagLib::String::UTF8);
    TagLib::StringList credits;
    credits.append("violin");
    credits.append("Violinist");
    musicians->setText(credits);
    tag->addFrame(musicians);
    TagLib::ID3v2::PopularimeterFrame *popularimeter = new TagLib::ID3v2::PopularimeterFrame;
    popularimeter->setRating(255);
    popularimeter->setCounter(7);
    tag->addFrame(popularimeter);
    ASSERT_TRUE(file.save());
  }
  const QString output = CopyResource(u"opus"_s, u"output"_s);
  ASSERT_TRUE(tagreader_.CopyTags(input, output).success());

  const QMap<QString, QStringList> properties = ReadProperties(output);
  EXPECT_EQ(QStringList(u"Grouping"_s), properties.value(u"GROUPING"_s));
  EXPECT_EQ(QStringList(u"Violinist (violin)"_s), properties.value(u"PERFORMER"_s));

  Song song;
  ASSERT_TRUE(tagreader_.ReadFile(output, &song).success());
  EXPECT_FLOAT_EQ(1.0F, song.rating());
  EXPECT_EQ(7U, song.playcount());

}

// R128 gain tags of an Opus input are kept, they win over ReplayGain tags.
TEST_F(TranscoderTagsTest, KeepsR128GainOfOpusInput) {

  const QString input = CopyResource(u"opus"_s, u"input"_s);
  ASSERT_TRUE(tagreader_.WriteProperties(input, { { u"R128_TRACK_GAIN"_s, { u"-573"_s } }, { u"REPLAYGAIN_TRACK_GAIN"_s, { u"9.00 dB"_s } }, { u"R128_ALBUM_GAIN"_s, { u"invalid"_s } } }).success());
  const QString output = temp_dir_.filePath(u"output.opus"_s);
  ASSERT_TRUE(QFile::copy(input, output));
  ASSERT_TRUE(tagreader_.CopyTags(input, output).success());

  const QMap<QString, QStringList> properties = ReadProperties(output);
  EXPECT_EQ(QStringList(u"-573"_s), properties.value(u"R128_TRACK_GAIN"_s));
  EXPECT_FALSE(properties.contains(u"REPLAYGAIN_TRACK_GAIN"_s));

}

// A picture type after the last type of ID3v2 is saved as other picture, a picture in a FLAC file both as picture block and in the Vorbis comment is saved once.
TEST_F(TranscoderTagsTest, CopiesPicturesWithInvalidTypeAndDuplicates) {

  const QString mp3_input = CopyResource(u"mp3"_s, u"input"_s);
  {
    TagLib::MPEG::File file(QFile::encodeName(mp3_input).constData());
    ASSERT_TRUE(file.strip());
    TagLib::ID3v2::AttachedPictureFrame *frame = new TagLib::ID3v2::AttachedPictureFrame;
    // The type is one byte in the file, TagLib keeps values without a type.
    frame->setType(static_cast<TagLib::ID3v2::AttachedPictureFrame::Type>(0xFF));
    frame->setMimeType("image/png");
    frame->setPicture(ToByteVector(ColorPNG(Qt::red)));
    file.ID3v2Tag(true)->addFrame(frame);
    ASSERT_TRUE(file.save());
  }
  const QString flac_output = CopyResource(u"flac"_s, u"output"_s);
  ASSERT_TRUE(tagreader_.CopyTags(mp3_input, flac_output).success());
  {
    TagLib::FLAC::File file(QFile::encodeName(flac_output).constData());
    ASSERT_EQ(1U, file.pictureList().size());
    EXPECT_EQ(Picture::Other, file.pictureList().front()->type());
    EXPECT_EQ(ToByteVector(ColorPNG(Qt::red)), file.pictureList().front()->data());
  }

  const QString flac_input = CopyResource(u"flac"_s, u"input"_s);
  {
    TagLib::FLAC::File file(QFile::encodeName(flac_input).constData());
    file.removePictures();
    const PictureInfo info{ Picture::FrontCover, u"Front"_s, u"image/png"_s, ColorPNG(Qt::blue) };
    file.addPicture(NewFLACPicture(info));
    file.xiphComment(true)->addPicture(NewFLACPicture(info));
    ASSERT_TRUE(file.save());
  }
  const QString opus_output = CopyResource(u"opus"_s, u"output"_s);
  ASSERT_TRUE(tagreader_.CopyTags(flac_input, opus_output).success());
  {
    TagLib::Ogg::Opus::File file(QFile::encodeName(opus_output).constData());
    ASSERT_EQ(1U, file.tag()->pictureList().size());
    EXPECT_EQ(Picture::FrontCover, file.tag()->pictureList().front()->type());
  }

}

// MP4 can't store links to pictures, the cover of the output is kept when the input only has links.
TEST_F(TranscoderTagsTest, KeepsMP4CoverWithOnlyPictureLinks) {

  const QString input = CopyResource(u"flac"_s, u"input"_s);
  {
    TagLib::FLAC::File file(QFile::encodeName(input).constData());
    file.removePictures();
    if (file.xiphComment()) file.xiphComment()->removeAllPictures();
    file.addPicture(NewFLACPicture(PictureInfo{ Picture::FrontCover, u"Link"_s, u"-->"_s, QByteArray("https://example.org/cover.png") }));
    ASSERT_TRUE(file.save());
  }
  const QString output = CopyResource(u"m4a"_s, u"output"_s);
  const TagLib::ByteVector cover = ToByteVector(ColorPNG(Qt::green));
  {
    TagLib::MP4::File file(QFile::encodeName(output).constData());
    ASSERT_TRUE(file.tag());
    TagLib::MP4::CoverArtList covers;
    covers.append(TagLib::MP4::CoverArt(TagLib::MP4::CoverArt::PNG, cover));
    file.tag()->setItem("covr", covers);
    ASSERT_TRUE(file.save());
  }
  ASSERT_TRUE(tagreader_.CopyTags(input, output).success());

  TagLib::MP4::File file(QFile::encodeName(output).constData());
  ASSERT_TRUE(file.tag() && file.tag()->contains("covr"));
  const TagLib::MP4::CoverArtList covers = file.tag()->item("covr").toCoverArtList();
  ASSERT_EQ(1U, covers.size());
  EXPECT_EQ(cover, covers.front().data());

}

TEST_F(TranscoderTagsTest, FailsForOtherOutputs) {

  const QString input = CopyResource(u"mp3"_s, u"input"_s);
  const QString output = CopyResource(u"mp3"_s, u"output"_s);
  EXPECT_FALSE(tagreader_.CopyTags(input, output).success());

}

TEST(ReplayGainUtilsTest, ReplayGainToR128Gain) {

  EXPECT_EQ(-1280, Utilities::ReplayGainToR128Gain(u"0.00 dB"_s));
  EXPECT_EQ(0, Utilities::ReplayGainToR128Gain(u"+5 dB"_s));
  EXPECT_EQ(-3072, Utilities::ReplayGainToR128Gain(u"-7,00"_s));
  EXPECT_EQ(-3072, Utilities::ReplayGainToR128Gain(u"-7.00 dB"_s, u"89.0 dB"_s));
  EXPECT_EQ(-3072, Utilities::ReplayGainToR128Gain(u"-7.00 dB"_s, u"-18.00 LUFS"_s));
  EXPECT_EQ(-1792, Utilities::ReplayGainToR128Gain(u"-7.00 dB"_s, u"-23.00 LUFS"_s));
  EXPECT_EQ(-32768, Utilities::ReplayGainToR128Gain(u"-500 dB"_s));
  EXPECT_FALSE(Utilities::ReplayGainToR128Gain(QString()).has_value());
  EXPECT_FALSE(Utilities::ReplayGainToR128Gain(u"loud"_s).has_value());
  EXPECT_FALSE(Utilities::ParseR128Gain(u"40000"_s).has_value());
  EXPECT_DOUBLE_EQ(-7.0, Utilities::R128GainToReplayGain(-3072));

}
