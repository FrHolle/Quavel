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
#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QList>
#include <QCoreApplication>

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

QByteArray ReadResource(const QString &filename) {

  QFile file(filename);
  if (!file.open(QIODevice::ReadOnly)) return QByteArray();
  return file.readAll();

}

// The test files have three frames, red, green and blue, each shown for 100 ms, repeated forever.
class AnimatedCoverTest : public ::testing::TestWithParam<QString> {
 protected:
  void SetUp() override {
    if (!QImageReader::supportedImageFormats().contains(GetParam().toLatin1())) {
      GTEST_SKIP() << "The image format plugin is not installed.";
    }
    data_ = ReadResource(u":/covers/animated."_s + GetParam());
    ASSERT_FALSE(data_.isEmpty());
  }

  QByteArray data_;
};

void ProcessEventsFor(const int msec) {

  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < msec) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  }

}

TEST_P(AnimatedCoverTest, FramesArePlayedAndRepeated) {

  AnimatedCover animated_cover;
  QList<QImage> frames;
  QObject::connect(&animated_cover, &AnimatedCover::FrameChanged, &animated_cover, [&frames](const QImage &image) { frames << image; });

  ASSERT_TRUE(animated_cover.SetImageData(data_));
  ProcessEventsFor(800);

  // Three frames of 100 ms each are shown more than twice in 800 ms, so the animation was repeated.
  ASSERT_GE(frames.count(), 6);
  for (const QImage &frame : std::as_const(frames)) {
    EXPECT_EQ(QSize(16, 16), frame.size());
  }
  EXPECT_NE(frames[0].pixelColor(8, 8), frames[1].pixelColor(8, 8));
  EXPECT_EQ(frames[0].pixelColor(8, 8), frames[3].pixelColor(8, 8));

}

TEST_P(AnimatedCoverTest, PausedAnimationSendsNoFrames) {

  AnimatedCover animated_cover;
  animated_cover.SetPaused(true);
  ASSERT_TRUE(animated_cover.SetImageData(data_));

  int frames = 0;
  QObject::connect(&animated_cover, &AnimatedCover::FrameChanged, &animated_cover, [&frames]() { ++frames; });
  ProcessEventsFor(400);
  EXPECT_EQ(0, frames);

  animated_cover.SetPaused(false);
  ProcessEventsFor(400);
  EXPECT_GE(frames, 2);

}

TEST_P(AnimatedCoverTest, ClearStopsTheAnimation) {

  AnimatedCover animated_cover;
  ASSERT_TRUE(animated_cover.SetImageData(data_));
  animated_cover.Clear();
  EXPECT_FALSE(animated_cover.is_playing());

  int frames = 0;
  QObject::connect(&animated_cover, &AnimatedCover::FrameChanged, &animated_cover, [&frames]() { ++frames; });
  ProcessEventsFor(300);
  EXPECT_EQ(0, frames);

}

INSTANTIATE_TEST_SUITE_P(Formats, AnimatedCoverTest, ::testing::ValuesIn(AnimatedFormats()), [](const ::testing::TestParamInfo<QString> &param_info) { return param_info.param.toStdString(); });

TEST(AnimatedCoverStillTest, StillImageIsNotPlayed) {

  QImage image(16, 16, QImage::Format_RGB32);
  image.fill(Qt::red);
  QByteArray data;
  QBuffer buffer(&data);
  ASSERT_TRUE(buffer.open(QIODevice::WriteOnly));
  ASSERT_TRUE(image.save(&buffer, "png"));

  AnimatedCover animated_cover;
  EXPECT_FALSE(animated_cover.SetImageData(data));
  EXPECT_FALSE(animated_cover.is_playing());

}

TEST(AnimatedCoverSizeTest, LargeAnimationIsNotPlayed) {

  QByteArray data = ReadResource(u":/covers/animated.gif"_s);
  ASSERT_GT(data.size(), 10);

  // The size of the canvas and of each frame, 16x16 is replaced with 4096x4096.
  const QByteArray size = QByteArray::fromHex("10001000");
  const QByteArray large_size = QByteArray::fromHex("00100010");
  ASSERT_EQ(size, data.mid(6, 4));
  data.replace(6, 4, large_size);
  data.replace(QByteArray(QByteArray::fromHex("2c00000000") + size), QByteArray(QByteArray::fromHex("2c00000000") + large_size));

  AnimatedCover animated_cover;
  int frames = 0;
  QObject::connect(&animated_cover, &AnimatedCover::FrameChanged, &animated_cover, [&frames]() { ++frames; });
  EXPECT_FALSE(animated_cover.SetImageData(data));
  EXPECT_FALSE(animated_cover.is_playing());
  EXPECT_EQ(0, frames);

}

}  // namespace
