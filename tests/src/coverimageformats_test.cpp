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

#include <QtPlugin>
#include <QByteArray>
#include <QString>
#include <QColor>
#include <QColorSpace>
#include <QImage>
#include <QImageReader>
#include <QBuffer>
#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>

#include "utilities/imageutils.h"
#include "utilities/mimeutils.h"
#include "tagger/taggerbase.h"
#include "tagger/savetagcoverdata.h"
#include "tagger/albumcovertagdata.h"
#include "tagger/taggertaglib.h"
#include "test_utils.h"
#include "covermanager/animatedcover.h"

Q_IMPORT_PLUGIN(StrawberryApngImagePlugin)
#ifdef HAVE_AVIF
Q_IMPORT_PLUGIN(StrawberryAvifImagePlugin)
#endif
#ifdef HAVE_JXL
Q_IMPORT_PLUGIN(StrawberryJxlImagePlugin)
#endif

using namespace Qt::Literals::StringLiterals;

namespace {

// Gives the test access to the conversion of covers for embedding in tags.
class CoverTagReader : public TaggerBase {
 public:
  using TaggerBase::LoadAlbumCoverTagData;
};

QImage MakeImage(const bool alpha) {

  QImage image(64, 48, alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
  image.fill(alpha ? QColor(200, 30, 40, 128) : QColor(200, 30, 40));

  return image;

}

class CoverImageFormatsTest : public ::testing::TestWithParam<QString> {
 protected:
  void SetUp() override {

    // WebP comes from the image format plugins of Qt, which are not installed everywhere.
    if (GetParam() == u"webp"_s && !QImageReader::supportedImageFormats().contains("webp")) {
      GTEST_SKIP() << "The WebP plugin of Qt is not installed.";
    }

  }
};

TEST_P(CoverImageFormatsTest, FormatIsSupported) {

  EXPECT_TRUE(ImageUtils::CoverImageFormatSupported(GetParam()));
  EXPECT_TRUE(ImageUtils::CoverImageFormats().contains(GetParam()));
  EXPECT_TRUE(QImageReader::supportedMimeTypes().contains(ImageUtils::CoverImageFormatMimeType(GetParam()).toLatin1()));

}

TEST_P(CoverImageFormatsTest, EncodedImageIsDecodedWithoutFormat) {

  const QByteArray data = ImageUtils::SaveImageToData(MakeImage(false), GetParam(), 90);
  ASSERT_FALSE(data.isEmpty());

  EXPECT_EQ(ImageUtils::CoverImageFormatMimeType(GetParam()), Utilities::MimeTypeFromData(data));

  QImage image;
  ASSERT_TRUE(image.loadFromData(data));
  EXPECT_EQ(QSize(64, 48), image.size());
  const QColor color = image.pixelColor(32, 24);
  EXPECT_NEAR(200, color.red(), 12);
  EXPECT_NEAR(30, color.green(), 12);
  EXPECT_NEAR(40, color.blue(), 12);

}

TEST_P(CoverImageFormatsTest, TransparencyIsKept) {

  const QByteArray data = ImageUtils::SaveImageToData(MakeImage(true), GetParam(), 90);
  ASSERT_FALSE(data.isEmpty());

  QImage image;
  ASSERT_TRUE(image.loadFromData(data));
  EXPECT_TRUE(image.hasAlphaChannel());
  EXPECT_NEAR(128, image.pixelColor(32, 24).alpha(), 12);

}

TEST_P(CoverImageFormatsTest, CorruptDataIsNotDecoded) {

  QByteArray data = ImageUtils::SaveImageToData(MakeImage(false), GetParam(), 90);
  ASSERT_FALSE(data.isEmpty());
  data.truncate(data.size() / 2);

  QImage image;
  EXPECT_FALSE(image.loadFromData(data, GetParam().toLatin1().constData()));

}

// Covers come from tags, files and the web, damaged data must be rejected without crashing.
TEST_P(CoverImageFormatsTest, MutatedDataIsHandled) {

  const QByteArray data = ImageUtils::SaveImageToData(MakeImage(true), GetParam(), 50);
  ASSERT_FALSE(data.isEmpty());

  QRandomGenerator random(1234);
  for (int i = 0; i < 300; ++i) {
    QByteArray mutated = data;
    const int changes = 1 + random.bounded(8);
    for (int c = 0; c < changes; ++c) {
      mutated[random.bounded(static_cast<int>(mutated.size()))] = static_cast<char>(random.bounded(256));
    }
    if (random.bounded(4) == 0) mutated.truncate(random.bounded(static_cast<int>(mutated.size())));
    QImage image;
    if (image.loadFromData(mutated, GetParam().toLatin1().constData())) {
      EXPECT_FALSE(image.isNull());
    }
  }

}

TEST_P(CoverImageFormatsTest, EmbeddedCoverIsConvertedToFormat) {

  const QByteArray jpeg_data = ImageUtils::SaveImageToData(MakeImage(false), u"jpg"_s, 90);
  SaveTagCoverData save_tag_cover_data(jpeg_data, u"image/jpeg"_s);
  save_tag_cover_data.cover_format = GetParam();
  save_tag_cover_data.cover_quality = 80;

  AlbumCoverTagData cover;
  ASSERT_TRUE(CoverTagReader::LoadAlbumCoverTagData(u"test.flac"_s, save_tag_cover_data, cover).success());
  EXPECT_EQ(ImageUtils::CoverImageFormatMimeType(GetParam()), cover.mimetype);
  EXPECT_EQ(cover.mimetype, Utilities::MimeTypeFromData(cover.data));

}

TEST_P(CoverImageFormatsTest, EmbeddedCoverInFormatIsKept) {

  const QByteArray data = ImageUtils::SaveImageToData(MakeImage(false), GetParam(), 90);
  SaveTagCoverData save_tag_cover_data(data);
  save_tag_cover_data.cover_format = GetParam();

  AlbumCoverTagData cover;
  ASSERT_TRUE(CoverTagReader::LoadAlbumCoverTagData(u"test.flac"_s, save_tag_cover_data, cover).success());
  EXPECT_EQ(data, cover.data);

}

TEST_P(CoverImageFormatsTest, EmbeddedCoverWithoutFormatIsConvertedToJpeg) {

  const QByteArray data = ImageUtils::SaveImageToData(MakeImage(false), GetParam(), 90);

  AlbumCoverTagData cover;
  ASSERT_TRUE(CoverTagReader::LoadAlbumCoverTagData(u"test.flac"_s, SaveTagCoverData(data), cover).success());
  EXPECT_EQ(u"image/jpeg"_s, cover.mimetype);

}

// Covers with more colors than sRGB keep their colors, also when the image is saved in another format later.
TEST_P(CoverImageFormatsTest, WideColorsAreKept) {

  const QColorSpace srgb(QColorSpace::SRgb);
  const QColorSpace pro_photo(QColorSpace::ProPhotoRgb);

  for (const QColorSpace::NamedColorSpace named_color_space : { QColorSpace::DisplayP3, QColorSpace::AdobeRgb, QColorSpace::ProPhotoRgb }) {
    for (const int quality : { 90, 100 }) {
      SCOPED_TRACE(QStringLiteral("color space %1 quality %2").arg(static_cast<int>(named_color_space)).arg(quality).toStdString());

      // The colors in ProPhoto RGB are also in the other color spaces.
      QImage image(64, 48, QImage::Format_RGB32);
      image.fill(named_color_space == QColorSpace::ProPhotoRgb ? QColor(170, 70, 50) : QColor(230, 40, 40));
      image.setColorSpace(QColorSpace(named_color_space));

      const QByteArray data = ImageUtils::SaveImageToData(image, GetParam(), quality);
      ASSERT_FALSE(data.isEmpty());
      QImage decoded_image;
      ASSERT_TRUE(decoded_image.loadFromData(data));
      EXPECT_TRUE(decoded_image.colorSpace().isValid());
      EXPECT_NE(srgb, decoded_image.colorSpace());

      // Compared in a color space that has all the colors.
      const QColor expected_color = image.convertedToColorSpace(pro_photo).pixelColor(32, 24);
      const QColor color = decoded_image.convertedToColorSpace(pro_photo).pixelColor(32, 24);
      EXPECT_NEAR(expected_color.red(), color.red(), 4);
      EXPECT_NEAR(expected_color.green(), color.green(), 4);
      EXPECT_NEAR(expected_color.blue(), color.blue(), 4);
    }
  }

}

// Usual covers are written the same with and without the sRGB profile.
TEST_P(CoverImageFormatsTest, SrgbCoversHaveNoProfile) {

  // The WebP plugin of Qt writes every profile.
  if (GetParam() == u"webp"_s) GTEST_SKIP();

  QImage image = MakeImage(false);
  const QByteArray data = ImageUtils::SaveImageToData(image, GetParam(), 90);
  ASSERT_FALSE(data.isEmpty());
  image.setColorSpace(QColorSpace(QColorSpace::SRgb));
  EXPECT_EQ(data, ImageUtils::SaveImageToData(image, GetParam(), 90));

  QImage decoded_image;
  ASSERT_TRUE(decoded_image.loadFromData(data));
  EXPECT_FALSE(decoded_image.colorSpace().isValid());

}

QList<QString> TestedFormats() {

  QList<QString> formats = { u"webp"_s };
#ifdef HAVE_AVIF
  formats << u"avif"_s;
#endif
#ifdef HAVE_JXL
  formats << u"jxl"_s;
#endif

  return formats;

}

INSTANTIATE_TEST_SUITE_P(Formats, CoverImageFormatsTest, ::testing::ValuesIn(TestedFormats()), [](const ::testing::TestParamInfo<QString> &param_info) { return param_info.param.toStdString(); });

TEST(CoverImageFormatsTest, UnsupportedFormatIsNotWritten) {

  EXPECT_FALSE(ImageUtils::CoverImageFormatSupported(u"exe"_s));
  EXPECT_TRUE(ImageUtils::SaveImageToData(MakeImage(false), u"exe"_s).isEmpty());

}

QByteArray ReadFile(const QString &filename) {

  QFile file(filename);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();

}

// Still images are saved like QImage saves them in the format.
TEST(CoverImageFormatsTest, DownloadedStillCoverIsSavedInFormat) {

  QTemporaryDir temp_dir;
  ASSERT_TRUE(temp_dir.isValid());

  const QByteArray data = ImageUtils::SaveImageToData(MakeImage(false), u"png"_s);
  QImage image;
  ASSERT_TRUE(image.loadFromData(data));

  for (const char *format : { "png", "jpeg" }) {
    const QString expected_filename = temp_dir.filePath(u"expected.jpg"_s);
    const QString filename = temp_dir.filePath(u"cover.jpg"_s);
    ASSERT_TRUE(image.save(expected_filename, format));
    ASSERT_TRUE(ImageUtils::SaveDownloadedCover(data, image, filename, format));
    EXPECT_FALSE(ReadFile(filename).isEmpty());
    EXPECT_EQ(ReadFile(expected_filename), ReadFile(filename));
    EXPECT_EQ(QStringLiteral("image/%1").arg(QLatin1String(format)), Utilities::MimeTypeFromData(ReadFile(filename)));
  }

  // Without a format, it's chosen by the file extension.
  const QString filename = temp_dir.filePath(u"without_format.jpg"_s);
  ASSERT_TRUE(ImageUtils::SaveDownloadedCover(data, image, filename, nullptr));
  EXPECT_EQ(u"image/jpeg"_s, Utilities::MimeTypeFromData(ReadFile(filename)));

}

TEST(CoverImageFormatsTest, ExistingCoverIsKeptWhenDownloadedCoverIsNotSaved) {

  QTemporaryDir temp_dir;
  ASSERT_TRUE(temp_dir.isValid());

  const QByteArray data = ImageUtils::SaveImageToData(MakeImage(false), u"png"_s);
  const QString filename = temp_dir.filePath(u"cover.jpg"_s);
  ASSERT_TRUE(ImageUtils::SaveDownloadedCover(data, MakeImage(false), filename, "png"));
  const QByteArray saved_data = ReadFile(filename);

  // Qt can't write GIF.
  EXPECT_FALSE(ImageUtils::SaveDownloadedCover(data, MakeImage(false), filename, "gif"));
  EXPECT_EQ(saved_data, ReadFile(filename));
  EXPECT_FALSE(ImageUtils::SaveDownloadedCover(data, MakeImage(false), temp_dir.filePath(u"missing/cover.jpg"_s), "png"));

}

TEST(CoverImageFormatsTest, JpegWithoutTransparencyIsNotBlack) {

  const QByteArray data = ImageUtils::SaveImageToData(MakeImage(true), u"jpg"_s, 90);
  QImage image;
  ASSERT_TRUE(image.loadFromData(data));
  EXPECT_GT(image.pixelColor(32, 24).red(), 50);

}

#ifdef HAVE_AVIF
class EmbeddedAvifCoverTest : public ::testing::TestWithParam<QString> {};

// AVIF covers are embedded as they are, MP4 files only have types for JPEG and PNG covers, so they get a JPEG cover.
TEST_P(EmbeddedAvifCoverTest, CoverIsEmbeddedAndRead) {

  TemporaryResource r(u":/audio/strawberry."_s + GetParam());
  const bool mp4 = GetParam() == "m4a"_L1;

  SaveTagCoverData save_tag_cover_data(ImageUtils::SaveImageToData(MakeImage(false), u"jpg"_s, 90), u"image/jpeg"_s);
  save_tag_cover_data.cover_format = u"avif"_s;
  save_tag_cover_data.cover_quality = 70;

  const TaggerTagLib tagger;
  ASSERT_TRUE(tagger.SaveEmbeddedCover(r.fileName(), save_tag_cover_data).success());

  QByteArray data;
  ASSERT_TRUE(tagger.LoadEmbeddedCover(r.fileName(), data).success());
  EXPECT_EQ(mp4 ? u"image/jpeg"_s : u"image/avif"_s, Utilities::MimeTypeFromData(data));

  QImage image;
  ASSERT_TRUE(image.loadFromData(data));
  EXPECT_EQ(QSize(64, 48), image.size());

}

INSTANTIATE_TEST_SUITE_P(Files, EmbeddedAvifCoverTest, ::testing::Values(u"flac"_s, u"mp3"_s, u"ogg"_s, u"opus"_s, u"m4a"_s), [](const ::testing::TestParamInfo<QString> &param_info) { return param_info.param.toStdString(); });
#endif

QList<QString> AnimatedFormats() {

  QList<QString> formats = { u"gif"_s, u"png"_s, u"webp"_s };
#ifdef HAVE_AVIF
  formats << u"avif"_s;
#endif
#ifdef HAVE_JXL
  formats << u"jxl"_s;
#endif

  return formats;

}

// The test files have three frames of 16 x 16 pixels, red, green and blue, each shown for 100 ms, repeated forever.
class AnimatedCoverFormatsTest : public ::testing::TestWithParam<QString> {
 protected:
  void SetUp() override {

    if (!QImageReader::supportedImageFormats().contains(GetParam().toLatin1())) {
      GTEST_SKIP() << "The image format plugin is not installed.";
    }

    QFile file(u":/covers/animated."_s + GetParam());
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    data_ = file.readAll();
    ASSERT_FALSE(data_.isEmpty());

  }

  QByteArray data_;
};

bool ColorIsNear(const QColor &color, const QColor &expected) {
  return qAbs(color.red() - expected.red()) <= 8 && qAbs(color.green() - expected.green()) <= 8 && qAbs(color.blue() - expected.blue()) <= 8;
}

TEST_P(AnimatedCoverFormatsTest, AllFramesAreRead) {

  QBuffer buffer(&data_);
  ASSERT_TRUE(buffer.open(QIODevice::ReadOnly));
  QImageReader reader(&buffer);
  ASSERT_TRUE(reader.canRead());
  EXPECT_TRUE(reader.supportsAnimation());
  EXPECT_NE(1, reader.imageCount());
  EXPECT_EQ(-1, reader.loopCount());

  const QList<QColor> colors = { QColor(255, 0, 0), QColor(0, 255, 0), QColor(0, 0, 255) };
  for (const QColor &color : colors) {
    ASSERT_TRUE(reader.canRead());
    const QImage image = reader.read();
    ASSERT_FALSE(image.isNull()) << reader.errorString().toStdString();
    EXPECT_EQ(QSize(16, 16), image.size());
    EXPECT_TRUE(ColorIsNear(image.pixelColor(8, 8), color)) << image.pixelColor(8, 8).name().toStdString();
    EXPECT_EQ(100, reader.nextImageDelay());
  }

  EXPECT_FALSE(reader.canRead());
  EXPECT_TRUE(reader.read().isNull());

}

TEST_P(AnimatedCoverFormatsTest, AnimationIsRepeatedFromTheStart) {

  // Qt's GIF and WebP readers start again with a new reader, the own plugins can go back to the first frame.
  if (GetParam() == u"gif"_s || GetParam() == u"webp"_s) GTEST_SKIP();

  QBuffer buffer(&data_);
  ASSERT_TRUE(buffer.open(QIODevice::ReadOnly));
  QImageReader reader(&buffer);
  for (int i = 0; i < 3; ++i) ASSERT_FALSE(reader.read().isNull());
  EXPECT_FALSE(reader.canRead());

  ASSERT_TRUE(reader.jumpToImage(0));
  EXPECT_TRUE(reader.canRead());
  const QImage image = reader.read();
  ASSERT_FALSE(image.isNull());
  EXPECT_TRUE(ColorIsNear(image.pixelColor(8, 8), QColor(255, 0, 0)));

}

TEST_P(AnimatedCoverFormatsTest, AnimationIsDetected) {

  EXPECT_TRUE(AnimatedCover::IsAnimated(data_));

}

TEST_P(AnimatedCoverFormatsTest, StillImageIsNotAnimated) {

  // Qt can't write GIF.
  if (GetParam() == u"gif"_s) GTEST_SKIP();

  QByteArray data;
  QBuffer buffer(&data);
  ASSERT_TRUE(buffer.open(QIODevice::WriteOnly));
  ASSERT_TRUE(MakeImage(false).save(&buffer, GetParam().toLatin1().constData()));
  buffer.close();

  EXPECT_FALSE(AnimatedCover::IsAnimated(data));

  // Qt's WebP reader is not checked further.
  if (GetParam() == u"webp"_s) return;

  // A still image is read once, like before.
  QBuffer read_buffer(&data);
  ASSERT_TRUE(read_buffer.open(QIODevice::ReadOnly));
  QImageReader reader(&read_buffer);
  EXPECT_FALSE(reader.read().isNull());
  EXPECT_FALSE(reader.canRead());

}

TEST_P(AnimatedCoverFormatsTest, EmbeddedAnimatedCoverIsKeptUnchanged) {

  EXPECT_EQ(GetParam(), ImageUtils::AnimatedCoverImageFormat(data_));

  // The format from the settings is JPEG, the animation is still kept as it is.
  SaveTagCoverData save_tag_cover_data(data_);
  save_tag_cover_data.cover_format = u"jpg"_s;
  AlbumCoverTagData cover;
  ASSERT_TRUE(CoverTagReader::LoadAlbumCoverTagData(u"test.flac"_s, save_tag_cover_data, cover).success());
  EXPECT_EQ(data_, cover.data);
  EXPECT_EQ(ImageUtils::CoverImageFormatMimeType(GetParam()), cover.mimetype);

}

// The filename of a downloaded cover is chosen before the format is known, so the extension can be the one of another format.
TEST_P(AnimatedCoverFormatsTest, DownloadedAnimatedCoverIsSavedUnchanged) {

  QTemporaryDir temp_dir;
  ASSERT_TRUE(temp_dir.isValid());

  QImage image;
  ASSERT_TRUE(image.loadFromData(data_));

  for (const QString &name : { u"cover.jpg"_s, u"cover"_s }) {
    const QString filename = temp_dir.filePath(name);
    // The second time, the existing file is replaced.
    for (int i = 0; i < 2; ++i) {
      ASSERT_TRUE(ImageUtils::SaveDownloadedCover(data_, image, filename, "jpeg"));
      QFile file(filename);
      ASSERT_TRUE(file.open(QIODevice::ReadOnly));
      const QByteArray saved_data = file.readAll();
      EXPECT_EQ(data_, saved_data);
      EXPECT_TRUE(AnimatedCover::IsAnimated(saved_data));
    }
  }

}

TEST_P(AnimatedCoverFormatsTest, AnimatedCoverIsEmbeddedInFileUnchanged) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SaveTagCoverData save_tag_cover_data(data_);
  save_tag_cover_data.cover_format = u"jpg"_s;

  const TaggerTagLib tagger;
  ASSERT_TRUE(tagger.SaveEmbeddedCover(r.fileName(), save_tag_cover_data).success());

  QByteArray data;
  ASSERT_TRUE(tagger.LoadEmbeddedCover(r.fileName(), data).success());
  EXPECT_EQ(data_, data);
  EXPECT_TRUE(ImageUtils::IsAnimatedImage(data));

}

TEST_P(AnimatedCoverFormatsTest, AnimatedCoverInMP4) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);
  SaveTagCoverData save_tag_cover_data(data_);
  save_tag_cover_data.cover_format = u"jpg"_s;

  const TaggerTagLib tagger;
  ASSERT_TRUE(tagger.SaveEmbeddedCover(r.fileName(), save_tag_cover_data).success());

  QByteArray data;
  ASSERT_TRUE(tagger.LoadEmbeddedCover(r.fileName(), data).success());
  // MP4 files have no type for the other formats, they get a still JPEG cover.
  if (GetParam() == u"gif"_s || GetParam() == u"png"_s) {
    EXPECT_EQ(data_, data);
  }
  else {
    EXPECT_EQ(u"image/jpeg"_s, Utilities::MimeTypeFromData(data));
  }

}

TEST_P(AnimatedCoverFormatsTest, CorruptAnimationIsHandled) {

  QRandomGenerator generator(42);
  for (int i = 0; i < 300; ++i) {
    QByteArray data = data_;
    if (i % 3 == 0) data.truncate(generator.bounded(static_cast<int>(data.size())));
    else for (int j = 0; j < 3; ++j) data[generator.bounded(static_cast<int>(data.size()))] = static_cast<char>(generator.bounded(256));
    QBuffer buffer(&data);
    ASSERT_TRUE(buffer.open(QIODevice::ReadOnly));
    QImageReader reader(&buffer);
    for (int frame = 0; frame < 10 && reader.canRead(); ++frame) {
      if (reader.read().isNull()) break;
    }
  }

}

INSTANTIATE_TEST_SUITE_P(Formats, AnimatedCoverFormatsTest, ::testing::ValuesIn(AnimatedFormats()), [](const ::testing::TestParamInfo<QString> &param_info) { return param_info.param.toStdString(); });

#ifdef HAVE_AVIF
TEST(CoverImageFormatsTest, LongAvifFrameIsLimited) {

  QFile file(u":/covers/animated.avif"_s);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  QByteArray data = file.readAll();
  // One unit of the time is a second, and each frame is shown for the largest number of units.
  const qsizetype pos_mdhd = data.indexOf("mdhd");
  const qsizetype pos_stts = data.indexOf("stts");
  ASSERT_GT(pos_mdhd, 0);
  ASSERT_GT(pos_stts, 0);
  data.replace(pos_mdhd + 16, 4, QByteArray("\x00\x00\x00\x01", 4));
  data.replace(pos_stts + 16, 4, QByteArray("\xff\xff\xff\xff", 4));

  QBuffer buffer(&data);
  ASSERT_TRUE(buffer.open(QIODevice::ReadOnly));
  QImageReader reader(&buffer);
  ASSERT_FALSE(reader.read().isNull());
  EXPECT_EQ(60000, reader.nextImageDelay());

}
#endif

#ifdef HAVE_JXL
// These images have five layers without a duration, which are drawn on each other for one frame that is shown.
TEST(CoverImageFormatsTest, JxlLayersAreLimited) {

  const auto read = [](const char *base64) {
    QByteArray data = QByteArray::fromBase64(base64);
    QBuffer buffer(&data);
    buffer.open(QIODevice::ReadOnly);
    return QImageReader(&buffer).read();
  };

  EXPECT_EQ(QSize(32, 32), read("/wpHBE0AYE0IiAAAAAIIIhECAEgASxKlQgVSLB38D8DytAgAyD5CCIgAAAACCCIRAgBIAEsSpUIFUiwd/A/A8rQIAMg+QgiIAAAAAggiEQIASABLEqVCBVIsHfwPwPK0CADIPkIIiAAAAAIIIhECAEgASxKlQgVSLB38D8DytAgAyD5CCIgAAAACCCJRAQBIAEsSpUIFUiwd/A/A8rQIAMg+Qg==").size());
  EXPECT_TRUE(read("/wr6/xE0AYA1AQiIAAAAAggiEQIASABLEqVCBVIsHfwPwPK0CADIPkIIiAAAAAIIIhECAEgASxKlQgVSLB38D8DytAgAyD5CCIgAAAACCCIRAgBIAEsSpUIFUiwd/A/A8rQIAMg+QgiIAAAAAggiEQIASABLEqVCBVIsHfwPwPK0CADIPkIIiAAAAAIIIlEBAEgASxKlQgVSLB38D8DytAgAyD5C").isNull());

}
#endif

// In these files the later frames are only the changed part of the image, a square that moves to the right.
class PartialFramesTest : public ::testing::TestWithParam<QString> {};

TEST_P(PartialFramesTest, FramesArePutTogether) {

  const bool transparent = GetParam().startsWith("transparent"_L1);
  QFile file(u":/covers/"_s + GetParam());
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  // Covers are always read from data, for a file with the extension of PNG Qt would use its own reader without asking the plugins.
  QByteArray data = file.readAll();
  QBuffer buffer(&data);
  ASSERT_TRUE(buffer.open(QIODevice::ReadOnly));
  QImageReader reader(&buffer);

  // The second time checks that nothing is left of the last frame when the animation is repeated.
  for (int repeat = 0; repeat < 2; ++repeat) {
    for (int i = 0; i < 4; ++i) {
      ASSERT_TRUE(reader.canRead());
      const QImage image = reader.read();
      ASSERT_EQ(QSize(32, 32), image.size()) << i << reader.errorString().toStdString();
      for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
          const bool square = x >= 8 * i && x < 8 * i + 8 && y >= 12 && y < 20;
          const QColor color = image.pixelColor(x, y);
          if (transparent) {
            ASSERT_NEAR(square ? 128 : 0, color.alpha(), 1) << "frame " << i << " at " << x << "," << y;
            if (square) {
              ASSERT_TRUE(ColorIsNear(color, QColor(0, 0, 255))) << "frame " << i << " at " << x << "," << y;
            }
          }
          else {
            ASSERT_TRUE(ColorIsNear(color, square ? QColor(0, 0, 255) : QColor(255, 0, 0))) << "frame " << i << " at " << x << "," << y;
          }
        }
      }
    }
    EXPECT_FALSE(reader.canRead());
    ASSERT_TRUE(reader.jumpToImage(0));
  }

}

QList<QString> PartialFrameFiles() {

  QList<QString> files = { u"partial.png"_s, u"transparent.png"_s };
#ifdef HAVE_JXL
  files << u"partial.jxl"_s << u"transparent.jxl"_s;
#endif

  return files;

}

INSTANTIATE_TEST_SUITE_P(Files, PartialFramesTest, ::testing::ValuesIn(PartialFrameFiles()), [](const ::testing::TestParamInfo<QString> &param_info) { return QString(param_info.param).replace(u'.', u'_').toStdString(); });

}  // namespace
