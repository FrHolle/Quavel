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

#include <memory>

#include <QtGlobal>
#include <QIODevice>
#include <QByteArray>
#include <QColorSpace>
#include <QImage>
#include <QSize>
#include <QThread>
#include <QVariant>

#include <avif/avif.h>

#include "core/logging.h"
#include "imagecolorspace.h"
#include "imagelimits.h"
#include "avifimagehandler.h"

namespace {

constexpr int kDefaultQuality = 80;
// The file type box with the brands is at the start of the file, a few compatible brands fit in this.
constexpr qint64 kPeekSize = 256;

struct DecoderDeleter {
  void operator()(avifDecoder *decoder) const { avifDecoderDestroy(decoder); }
};

struct EncoderDeleter {
  void operator()(avifEncoder *encoder) const { avifEncoderDestroy(encoder); }
};

struct ImageDeleter {
  void operator()(avifImage *image) const { avifImageDestroy(image); }
};

int ThreadCount() {
  return qBound(1, QThread::idealThreadCount(), 8);
}

// Images shown shorter than this are shown this long, like browsers do, so a broken sequence can't keep the processor busy.
constexpr int kMinFrameDelayMs = 20;

// The color space of a decoded image, invalid for sRGB and for color spaces which are not supported.
QColorSpace ReadColorSpace(const avifImage *image) {

  QColorSpace color_space;
  // An ICC profile comes before the color description.
  if (image->icc.size > 0) {
    color_space = QColorSpace::fromIccProfile(QByteArray(reinterpret_cast<const char*>(image->icc.data), static_cast<qsizetype>(image->icc.size)));
  }
  else if (image->colorPrimaries == AVIF_COLOR_PRIMARIES_SMPTE432 && image->transferCharacteristics == AVIF_TRANSFER_CHARACTERISTICS_SRGB) {
    color_space = QColorSpace(QColorSpace::DisplayP3);
  }

  return ImageColorSpace::NeedsProfile(color_space) ? color_space : QColorSpace();

}

}  // namespace

struct AvifImageHandler::ReadState {
  QByteArray data;
  std::unique_ptr<avifDecoder, DecoderDeleter> decoder;
  bool failed = false;
  int next_index = 0;
  int current_index = -1;
  int next_delay = 0;
};

AvifImageHandler::AvifImageHandler() : quality_(kDefaultQuality) {}

AvifImageHandler::~AvifImageHandler() = default;

bool AvifImageHandler::CanRead(QIODevice *device) {

  if (!device) return false;

  const QByteArray header = device->peek(kPeekSize);
  if (header.size() < 12) return false;

  avifROData data;
  data.data = reinterpret_cast<const uint8_t*>(header.constData());
  data.size = static_cast<size_t>(header.size());

  return avifPeekCompatibleFileType(&data) == AVIF_TRUE;

}

bool AvifImageHandler::canRead() const {

  // While reading a sequence the data is already read from the device, it can be read as long as images are left.
  if (read_state_) return !read_state_->failed && read_state_->next_index < read_state_->decoder->imageCount;

  if (CanRead(device())) {
    setFormat("avif");
    return true;
  }

  return false;

}

bool AvifImageHandler::StartReading() const {

  if (read_state_) return !read_state_->failed;

  if (!device()) return false;

  read_state_ = std::make_unique<ReadState>();
  ReadState &state = *read_state_;
  state.failed = true;

  // The whole file is needed for decoding, an AVIF file is a container with the image data anywhere in it.
  state.data = device()->readAll();
  if (state.data.isEmpty()) return false;

  state.decoder.reset(avifDecoderCreate());
  if (!state.decoder) return false;

  avifDecoder *decoder = state.decoder.get();
  decoder->maxThreads = ThreadCount();
  decoder->imageSizeLimit = static_cast<uint32_t>(ImageLimits::kMaxPixels);
  decoder->imageDimensionLimit = ImageLimits::kMaxDimension;
  // Files written by other programs don't always follow the specification exactly, the image is still decoded.
  decoder->strictFlags = AVIF_STRICT_DISABLED;
  decoder->ignoreExif = AVIF_TRUE;
  decoder->ignoreXMP = AVIF_TRUE;

  avifResult result = avifDecoderSetIOMemory(decoder, reinterpret_cast<const uint8_t*>(state.data.constData()), static_cast<size_t>(state.data.size()));
  if (result != AVIF_RESULT_OK) {
    qLog(Error) << "Could not read AVIF data:" << avifResultToString(result);
    return false;
  }

  result = avifDecoderParse(decoder);
  if (result != AVIF_RESULT_OK) {
    qLog(Error) << "Could not parse AVIF image:" << avifResultToString(result);
    return false;
  }

  if (decoder->imageCount < 1) return false;

  state.failed = false;
  return true;

}

bool AvifImageHandler::read(QImage *image) {

  if (!image || !StartReading()) return false;

  ReadState &state = *read_state_;
  avifDecoder *decoder = state.decoder.get();
  if (state.next_index >= decoder->imageCount) return false;

  // The next image of a sequence is decoded directly after the previous one, other images from the keyframe before them.
  avifResult result = avifDecoderNthImage(decoder, static_cast<uint32_t>(state.next_index));
  if (result != AVIF_RESULT_OK) {
    qLog(Error) << "Could not decode AVIF image:" << avifResultToString(result);
    state.failed = true;
    return false;
  }

  const avifImage *avif_image = decoder->image;
  if (!ImageLimits::SizeAllowed(avif_image->width, avif_image->height)) {
    qLog(Error) << "AVIF image size" << avif_image->width << "x" << avif_image->height << "is not supported";
    state.failed = true;
    return false;
  }

  // The image is converted to 8 bit RGBA directly into the image data, so no second copy of the pixels is needed.
  QImage rgba_image(static_cast<int>(avif_image->width), static_cast<int>(avif_image->height), QImage::Format_RGBA8888);
  if (rgba_image.isNull()) {
    state.failed = true;
    return false;
  }

  avifRGBImage rgb;
  avifRGBImageSetDefaults(&rgb, avif_image);
  rgb.format = AVIF_RGB_FORMAT_RGBA;
  rgb.depth = 8;
  rgb.pixels = rgba_image.bits();
  rgb.rowBytes = static_cast<uint32_t>(rgba_image.bytesPerLine());

  result = avifImageYUVToRGB(avif_image, &rgb);
  if (result != AVIF_RESULT_OK) {
    qLog(Error) << "Could not convert AVIF image:" << avifResultToString(result);
    state.failed = true;
    return false;
  }

  state.current_index = state.next_index;
  ++state.next_index;
  const double duration_ms = decoder->imageTiming.duration * 1000.0;
  state.next_delay = static_cast<int>(qBound(static_cast<double>(kMinFrameDelayMs), duration_ms + 0.5, 60000.0));

  *image = avif_image->alphaPlane ? rgba_image : rgba_image.convertToFormat(QImage::Format_RGB32);
  const QColorSpace color_space = ReadColorSpace(avif_image);
  if (color_space.isValid()) image->setColorSpace(color_space);

  return true;

}

int AvifImageHandler::imageCount() const {

  if (!StartReading()) return 0;

  return read_state_->decoder->imageCount;

}

int AvifImageHandler::loopCount() const {

  if (!StartReading() || read_state_->decoder->imageCount <= 1) return 0;

  // Like Qt, libavif counts how often the sequence is repeated after it was shown once.
  const int repetition_count = read_state_->decoder->repetitionCount;
  if (repetition_count < 0) return -1;

  return repetition_count;

}

int AvifImageHandler::nextImageDelay() const {

  return read_state_ ? read_state_->next_delay : 0;

}

int AvifImageHandler::currentImageNumber() const {

  return read_state_ ? read_state_->current_index : -1;

}

bool AvifImageHandler::jumpToImage(const int image_number) {

  if (!StartReading() || image_number < 0 || image_number >= read_state_->decoder->imageCount) return false;

  read_state_->next_index = image_number;

  return true;

}

bool AvifImageHandler::write(const QImage &image) {

  if (image.isNull() || !device()) return false;
  if (!ImageLimits::SizeAllowed(static_cast<quint64>(image.width()), static_cast<quint64>(image.height()))) return false;

  const bool has_alpha = image.hasAlphaChannel();
  const QImage rgb_image = image.convertToFormat(has_alpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
  if (rgb_image.isNull()) return false;

  // 4:4:4 keeps the colors of small details in covers, like text, which 4:2:0 blurs, the files are only slightly larger.
  std::unique_ptr<avifImage, ImageDeleter> avif_image(avifImageCreate(static_cast<uint32_t>(rgb_image.width()), static_cast<uint32_t>(rgb_image.height()), 8, AVIF_PIXEL_FORMAT_YUV444));
  if (!avif_image) return false;
  avif_image->colorPrimaries = AVIF_COLOR_PRIMARIES_BT709;
  avif_image->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_SRGB;
  avif_image->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_BT601;
  avif_image->yuvRange = AVIF_RANGE_FULL;

  const QColorSpace color_space = image.colorSpace();
  if (ImageColorSpace::NeedsProfile(color_space)) {
    if (color_space == QColorSpace(QColorSpace::DisplayP3)) {
      avif_image->colorPrimaries = AVIF_COLOR_PRIMARIES_SMPTE432;
    }
    else {
      const QByteArray icc_profile = color_space.iccProfile();
      if (!icc_profile.isEmpty()) {
        const avifResult icc_result = avifImageSetProfileICC(avif_image.get(), reinterpret_cast<const uint8_t*>(icc_profile.constData()), static_cast<size_t>(icc_profile.size()));
        if (icc_result != AVIF_RESULT_OK) {
          qLog(Error) << "Could not set the color profile for AVIF:" << avifResultToString(icc_result);
          return false;
        }
        avif_image->colorPrimaries = AVIF_COLOR_PRIMARIES_UNSPECIFIED;
        avif_image->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_UNSPECIFIED;
      }
    }
  }

  avifRGBImage rgb;
  avifRGBImageSetDefaults(&rgb, avif_image.get());
  rgb.format = has_alpha ? AVIF_RGB_FORMAT_RGBA : AVIF_RGB_FORMAT_RGB;
  rgb.depth = 8;
  rgb.pixels = const_cast<uint8_t*>(rgb_image.constBits());
  rgb.rowBytes = static_cast<uint32_t>(rgb_image.bytesPerLine());

  avifResult result = avifImageRGBToYUV(avif_image.get(), &rgb);
  if (result != AVIF_RESULT_OK) {
    qLog(Error) << "Could not convert image for AVIF:" << avifResultToString(result);
    return false;
  }

  std::unique_ptr<avifEncoder, EncoderDeleter> encoder(avifEncoderCreate());
  if (!encoder) return false;
  encoder->maxThreads = ThreadCount();
  encoder->speed = 6;
  encoder->quality = qBound(0, quality_, 100);
  encoder->qualityAlpha = encoder->quality;

  avifRWData output = AVIF_DATA_EMPTY;
  result = avifEncoderWrite(encoder.get(), avif_image.get(), &output);
  if (result != AVIF_RESULT_OK) {
    qLog(Error) << "Could not encode AVIF image:" << avifResultToString(result);
    avifRWDataFree(&output);
    return false;
  }

  const qint64 written = device()->write(reinterpret_cast<const char*>(output.data), static_cast<qint64>(output.size));
  const bool success = written == static_cast<qint64>(output.size);
  avifRWDataFree(&output);

  return success;

}

bool AvifImageHandler::supportsOption(const ImageOption option) const {
  return option == Quality || option == Animation;
}

QVariant AvifImageHandler::option(const ImageOption option) const {

  if (option == Quality) return quality_;
  // Qt asks whether this image is a sequence, a still image is read once.
  if (option == Animation) return StartReading() && read_state_->decoder->imageCount > 1;

  return QVariant();

}

void AvifImageHandler::setOption(const ImageOption option, const QVariant &value) {

  if (option == Quality) {
    const int quality = value.toInt();
    // Qt passes -1 when no quality is set.
    quality_ = quality < 0 ? kDefaultQuality : qMin(quality, 100);
  }

}
