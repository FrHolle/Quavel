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
#include <QImage>
#include <QImageReader>
#include <QRandomGenerator>

#include "utilities/imageutils.h"
#include "utilities/mimeutils.h"
#include "tagreader/tagreaderbase.h"
#include "tagreader/savetagcoverdata.h"
#include "tagreader/albumcovertagdata.h"
#include "tagreader/tagreadertaglib.h"
#include "test_utils.h"

#ifdef HAVE_AVIF
Q_IMPORT_PLUGIN(StrawberryAvifImagePlugin)
#endif
#ifdef HAVE_JXL
Q_IMPORT_PLUGIN(StrawberryJxlImagePlugin)
#endif

using namespace Qt::Literals::StringLiterals;

namespace {

// Gives the test access to the conversion of covers for embedding in tags.
class CoverTagReader : public TagReaderBase {
 public:
  using TagReaderBase::LoadAlbumCoverTagData;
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

  const TagReaderTagLib tagreader;
  ASSERT_TRUE(tagreader.SaveEmbeddedCover(r.fileName(), save_tag_cover_data).success());

  QByteArray data;
  ASSERT_TRUE(tagreader.LoadEmbeddedCover(r.fileName(), data).success());
  EXPECT_EQ(mp4 ? u"image/jpeg"_s : u"image/avif"_s, Utilities::MimeTypeFromData(data));

  QImage image;
  ASSERT_TRUE(image.loadFromData(data));
  EXPECT_EQ(QSize(64, 48), image.size());

}

INSTANTIATE_TEST_SUITE_P(Files, EmbeddedAvifCoverTest, ::testing::Values(u"flac"_s, u"mp3"_s, u"ogg"_s, u"opus"_s, u"m4a"_s), [](const ::testing::TestParamInfo<QString> &param_info) { return param_info.param.toStdString(); });
#endif

}  // namespace
