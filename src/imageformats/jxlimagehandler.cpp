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

#include <array>
#include <cstring>
#include <memory>
#include <cmath>
#include <limits>
#include <vector>

#include <QtGlobal>
#include <QIODevice>
#include <QByteArray>
#include <QColorSpace>
#include <QImage>
#include <QThread>
#include <QVariant>

#include <jxl/decode.h>
#include <jxl/encode.h>
#include <jxl/thread_parallel_runner.h>
#include <jxl/version.h>

#include "core/logging.h"
#include "imagecolorspace.h"
#include "imagelimits.h"
#include "jxlimagehandler.h"

namespace {

constexpr int kDefaultQuality = 90;
// The signature of a bare codestream is 2 bytes, the one of a container 12 bytes.
constexpr qint64 kPeekSize = 12;
constexpr size_t kOutputChunkSize = 64 * 1024;
// Profiles of RGB images are a few kilobytes large, larger ones are ignored.
constexpr size_t kMaxIccProfileSize = 4 * 1024 * 1024;

struct DecoderDeleter {
  void operator()(JxlDecoder *decoder) const { JxlDecoderDestroy(decoder); }
};

struct EncoderDeleter {
  void operator()(JxlEncoder *encoder) const { JxlEncoderDestroy(encoder); }
};

struct RunnerDeleter {
  void operator()(void *runner) const { JxlThreadParallelRunnerDestroy(runner); }
};

using RunnerPtr = std::unique_ptr<void, RunnerDeleter>;

RunnerPtr CreateRunner() {
  return RunnerPtr(JxlThreadParallelRunnerCreate(nullptr, static_cast<size_t>(qBound(1, QThread::idealThreadCount(), 8))));
}

// The same mapping of quality to distance as the cjxl tool, quality 100 is lossless.
float DistanceFromQuality(const int quality) {

  if (quality >= 100) return 0.0F;
  if (quality >= 30) return 0.1F + static_cast<float>(100 - quality) * 0.09F;

  return 6.4F + static_cast<float>(std::pow(2.5, (30 - quality) / 5.0)) / 6.25F;

}

// Frames shown shorter than this are shown this long, like browsers do, so a broken animation can't keep the processor busy.
constexpr int kMinFrameDelayMs = 20;

using DecoderPtr = std::unique_ptr<JxlDecoder, DecoderDeleter>;

// The layers of a shown frame are drawn on the whole image one after another, this is the largest number of pixels drawn for one shown frame.
constexpr quint64 kMaxLayerPixels = 256ULL * 1024ULL * 1024ULL;

// JPEG XL can keep four earlier frames that later frames are drawn on.
constexpr size_t kMaxReferenceFrames = 4;

int MultiplyChannel(const int a, const int b) {
  return (a * b + 127) / 255;
}

// Goes through the headers of the frames, without decoding them, and checks that none of the shown frames has too many layers.
bool LayersAllowed(const QByteArray &data) {

  const DecoderPtr decoder(JxlDecoderCreate(nullptr));
  if (!decoder) return false;
  if (JxlDecoderSetCoalescing(decoder.get(), JXL_FALSE) != JXL_DEC_SUCCESS) return false;
  if (JxlDecoderSubscribeEvents(decoder.get(), JXL_DEC_BASIC_INFO | JXL_DEC_FRAME) != JXL_DEC_SUCCESS) return false;
  if (JxlDecoderSetInput(decoder.get(), reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())) != JXL_DEC_SUCCESS) return false;
  JxlDecoderCloseInput(decoder.get());

  quint64 image_pixels = 0;
  quint64 layer_pixels = 0;
  for (;;) {
    switch (JxlDecoderProcessInput(decoder.get())) {
      case JXL_DEC_BASIC_INFO:{
        JxlBasicInfo info{};
        if (JxlDecoderGetBasicInfo(decoder.get(), &info) != JXL_DEC_SUCCESS || !ImageLimits::SizeAllowed(info.xsize, info.ysize)) return false;
        image_pixels = static_cast<quint64>(info.xsize) * info.ysize;
        break;
      }
      case JXL_DEC_FRAME:{
        JxlFrameHeader frame_header{};
        if (JxlDecoderGetFrameHeader(decoder.get(), &frame_header) != JXL_DEC_SUCCESS) return false;
        layer_pixels += image_pixels;
        if (layer_pixels > kMaxLayerPixels) return false;
        if (frame_header.duration > 0) layer_pixels = 0;
        break;
      }
      default:
        // Either all frames are checked, or decoding the image stops at the same place.
        return true;
    }
  }

}

// Draws a frame, which can be only a part of the image, on the canvas, both are RGBA8888 without premultiplied alpha.
void BlendFrame(QImage *canvas, const QImage &frame, const JxlLayerInfo &layer_info, const bool premultiplied) {

  const qint64 x0 = layer_info.have_crop ? layer_info.crop_x0 : 0;
  const qint64 y0 = layer_info.have_crop ? layer_info.crop_y0 : 0;
  const JxlBlendMode mode = layer_info.blend_info.blendmode;

  // The frame can reach over the edges of the image.
  const qint64 x_begin = qMax(static_cast<qint64>(0), x0);
  const qint64 y_begin = qMax(static_cast<qint64>(0), y0);
  const qint64 x_end = qMin(static_cast<qint64>(canvas->width()), x0 + frame.width());
  const qint64 y_end = qMin(static_cast<qint64>(canvas->height()), y0 + frame.height());
  if (x_begin >= x_end) return;

  for (qint64 y = y_begin; y < y_end; ++y) {
    uchar *dst = canvas->scanLine(static_cast<int>(y)) + x_begin * 4;
    const uchar *src = frame.constScanLine(static_cast<int>(y - y0)) + (x_begin - x0) * 4;
    if (mode == JXL_BLEND_REPLACE) {
      std::memcpy(dst, src, static_cast<size_t>(x_end - x_begin) * 4);
      continue;
    }
    for (qint64 x = x_begin; x < x_end; ++x, dst += 4, src += 4) {
      const int src_alpha = src[3];
      const int dst_alpha = dst[3];
      if (mode == JXL_BLEND_BLEND) {
        const int dst_weight = MultiplyChannel(dst_alpha, 255 - src_alpha);
        const int alpha = src_alpha + dst_weight;
        for (int i = 0; i < 3; ++i) {
          if (premultiplied) dst[i] = static_cast<uchar>(qMin(255, src[i] + MultiplyChannel(dst[i], 255 - src_alpha)));
          else dst[i] = alpha == 0 ? 0 : static_cast<uchar>((src[i] * src_alpha + dst[i] * dst_weight + alpha / 2) / alpha);
        }
        dst[3] = static_cast<uchar>(alpha);
      }
      else {
        // These modes combine the colors, the alpha channel of the image is kept.
        for (int i = 0; i < 3; ++i) {
          if (mode == JXL_BLEND_MUL) dst[i] = static_cast<uchar>(MultiplyChannel(dst[i], src[i]));
          else dst[i] = static_cast<uchar>(qMin(255, dst[i] + (mode == JXL_BLEND_MULADD ? MultiplyChannel(src[i], src_alpha) : src[i])));
        }
      }
    }
  }

}

// Whether the color space of the image is described without an ICC profile.
bool HasEncodedProfile(const JxlDecoder *decoder) {

#if JPEGXL_NUMERIC_VERSION >= JPEGXL_COMPUTE_NUMERIC_VERSION(0, 9, 0)
  return JxlDecoderGetColorAsEncodedProfile(decoder, JXL_COLOR_PROFILE_TARGET_ORIGINAL, nullptr) == JXL_DEC_SUCCESS;
#else
  return JxlDecoderGetColorAsEncodedProfile(decoder, nullptr, JXL_COLOR_PROFILE_TARGET_ORIGINAL, nullptr) == JXL_DEC_SUCCESS;
#endif

}

// The color space of the decoded pixels, invalid for sRGB and for color spaces which are not supported.
QColorSpace ReadColorSpace(const JxlDecoder *decoder, const JxlBasicInfo &info) {

  // The pixels of grayscale images are decoded as RGB, their profile doesn't fit.
  if (info.num_color_channels != 3) return QColorSpace();

  size_t icc_size = 0;
#if JPEGXL_NUMERIC_VERSION >= JPEGXL_COMPUTE_NUMERIC_VERSION(0, 9, 0)
  if (JxlDecoderGetICCProfileSize(decoder, JXL_COLOR_PROFILE_TARGET_DATA, &icc_size) != JXL_DEC_SUCCESS) return QColorSpace();
#else
  if (JxlDecoderGetICCProfileSize(decoder, nullptr, JXL_COLOR_PROFILE_TARGET_DATA, &icc_size) != JXL_DEC_SUCCESS) return QColorSpace();
#endif
  if (icc_size == 0 || icc_size > kMaxIccProfileSize) return QColorSpace();

  QByteArray icc_profile(static_cast<qsizetype>(icc_size), Qt::Uninitialized);
  uint8_t *icc_data = reinterpret_cast<uint8_t*>(icc_profile.data());
#if JPEGXL_NUMERIC_VERSION >= JPEGXL_COMPUTE_NUMERIC_VERSION(0, 9, 0)
  if (JxlDecoderGetColorAsICCProfile(decoder, JXL_COLOR_PROFILE_TARGET_DATA, icc_data, icc_size) != JXL_DEC_SUCCESS) return QColorSpace();
#else
  if (JxlDecoderGetColorAsICCProfile(decoder, nullptr, JXL_COLOR_PROFILE_TARGET_DATA, icc_data, icc_size) != JXL_DEC_SUCCESS) return QColorSpace();
#endif

  const QColorSpace color_space = QColorSpace::fromIccProfile(icc_profile);

  return ImageColorSpace::NeedsProfile(color_space) ? color_space : QColorSpace();

}

// Describes the color space for the encoder, returns false when only an ICC profile can describe it.
bool ColorEncodingFromColorSpace(const QColorSpace &color_space, JxlColorEncoding *color_encoding) {

  JxlColorEncodingSetToSRGB(color_encoding, JXL_FALSE);

  switch (color_space.primaries()) {
    case QColorSpace::Primaries::SRgb:
      break;
    case QColorSpace::Primaries::DciP3D65:
      color_encoding->primaries = JXL_PRIMARIES_P3;
      break;
    case QColorSpace::Primaries::AdobeRgb:
      color_encoding->primaries = JXL_PRIMARIES_CUSTOM;
      color_encoding->primaries_red_xy[0] = 0.64;
      color_encoding->primaries_red_xy[1] = 0.33;
      color_encoding->primaries_green_xy[0] = 0.21;
      color_encoding->primaries_green_xy[1] = 0.71;
      color_encoding->primaries_blue_xy[0] = 0.15;
      color_encoding->primaries_blue_xy[1] = 0.06;
      break;
    default:
      return false;
  }

  switch (color_space.transferFunction()) {
    case QColorSpace::TransferFunction::SRgb:
      return true;
    case QColorSpace::TransferFunction::Linear:
      color_encoding->transfer_function = JXL_TRANSFER_FUNCTION_LINEAR;
      return true;
    case QColorSpace::TransferFunction::Gamma:
      if (color_space.gamma() < 1.0F) return false;
      color_encoding->transfer_function = JXL_TRANSFER_FUNCTION_GAMMA;
      color_encoding->gamma = 1.0 / static_cast<double>(color_space.gamma());
      return true;
    default:
      return false;
  }

}

}  // namespace

struct JxlImageHandler::ReadState {
  QByteArray data;
  DecoderPtr decoder;
  RunnerPtr runner;
  JxlBasicInfo info{};
  bool failed = false;
  bool finished = false;
  bool last_frame = false;
  // Whether the frames of an animation are put together here instead of by the decoder.
  bool compose = false;
  bool layers_checked = false;
  JxlFrameHeader frame_header{};
  std::array<QImage, kMaxReferenceFrames> reference_frames;
  int frame_delay = 0;
  int next_delay = 0;
  int current_frame = -1;
};

JxlImageHandler::JxlImageHandler() : quality_(kDefaultQuality) {}

JxlImageHandler::~JxlImageHandler() = default;

bool JxlImageHandler::CanRead(QIODevice *device) {

  if (!device) return false;

  const QByteArray header = device->peek(kPeekSize);
  if (header.size() < 2) return false;

  const JxlSignature signature = JxlSignatureCheck(reinterpret_cast<const uint8_t*>(header.constData()), static_cast<size_t>(header.size()));

  return signature == JXL_SIG_CODESTREAM || signature == JXL_SIG_CONTAINER;

}

bool JxlImageHandler::canRead() const {

  // While reading an animation the data is already read from the device, it can be read as long as frames are left.
  if (read_state_) return !read_state_->failed && !read_state_->finished;

  if (CanRead(device())) {
    setFormat("jxl");
    return true;
  }

  return false;

}

bool JxlImageHandler::StartReading() const {

  if (read_state_) return !read_state_->failed;

  if (!device()) return false;

  read_state_ = std::make_unique<ReadState>();
  read_state_->data = device()->readAll();

  return CreateDecoder();

}

bool JxlImageHandler::CreateDecoder() const {

  ReadState &state = *read_state_;
  state.decoder.reset();
  state.failed = true;
  state.finished = false;
  state.last_frame = false;
  state.frame_header = JxlFrameHeader{};
  state.reference_frames.fill(QImage());
  state.frame_delay = 0;
  state.next_delay = 0;
  state.current_frame = -1;

  if (state.data.isEmpty()) return false;

  if (!state.runner) state.runner = CreateRunner();

  if (!StartDecoder()) return false;

  if (!state.layers_checked) {
    if (!LayersAllowed(state.data)) {
      qLog(Error) << "JPEG XL image has too many layers";
      return false;
    }
    state.layers_checked = true;
  }

  // The decoder of libjxl 0.7 fails for animations where a frame is only a part of the image, when they are written by cjxl 0.7.
  // It can still decode the parts, so they are put together here.
  // With an orientation the position of the parts would have to be turned too, this is left to the decoder.
  if (!state.compose && state.info.have_animation && state.info.orientation == JXL_ORIENT_IDENTITY) {
    state.compose = true;
    if (!StartDecoder()) return false;
  }

  state.failed = false;
  return true;

}

bool JxlImageHandler::StartDecoder() const {

  ReadState &state = *read_state_;

  state.decoder.reset(JxlDecoderCreate(nullptr));
  if (!state.decoder) return false;

  if (state.runner && JxlDecoderSetParallelRunner(state.decoder.get(), JxlThreadParallelRunner, state.runner.get()) != JXL_DEC_SUCCESS) {
    return false;
  }

  if (state.compose && JxlDecoderSetCoalescing(state.decoder.get(), JXL_FALSE) != JXL_DEC_SUCCESS) {
    return false;
  }

  if (JxlDecoderSubscribeEvents(state.decoder.get(), JXL_DEC_BASIC_INFO | JXL_DEC_COLOR_ENCODING | JXL_DEC_FRAME | JXL_DEC_FULL_IMAGE) != JXL_DEC_SUCCESS) {
    return false;
  }

  if (JxlDecoderSetInput(state.decoder.get(), reinterpret_cast<const uint8_t*>(state.data.constData()), static_cast<size_t>(state.data.size())) != JXL_DEC_SUCCESS) {
    return false;
  }
  JxlDecoderCloseInput(state.decoder.get());

  // The basic info tells the size and whether the image is animated, before any frame is decoded.
  if (JxlDecoderProcessInput(state.decoder.get()) != JXL_DEC_BASIC_INFO) {
    qLog(Error) << "Could not read JPEG XL image";
    return false;
  }
  if (JxlDecoderGetBasicInfo(state.decoder.get(), &state.info) != JXL_DEC_SUCCESS) return false;
  if (!ImageLimits::SizeAllowed(state.info.xsize, state.info.ysize)) {
    qLog(Error) << "JPEG XL image size" << state.info.xsize << "x" << state.info.ysize << "is not supported";
    return false;
  }

  return true;

}

bool JxlImageHandler::read(QImage *image) {

  if (!image || !StartReading()) return false;

  ReadState &state = *read_state_;
  if (state.finished) return false;

  JxlDecoder *decoder = state.decoder.get();
  const JxlBasicInfo &info = state.info;
  QImage rgba_image;
  JxlPixelFormat pixel_format = { 4, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0 };

  for (;;) {
    const JxlDecoderStatus status = JxlDecoderProcessInput(decoder);
    switch (status) {
      case JXL_DEC_COLOR_ENCODING:
        // A lossy image with an ICC profile the decoder can't describe would be decoded as linear RGB, which is too dark and has too few steps with 8 bit.
        if (!info.uses_original_profile && !HasEncodedProfile(decoder)) {
          JxlColorEncoding color_encoding;
          JxlColorEncodingSetToSRGB(&color_encoding, info.num_color_channels == 1 ? JXL_TRUE : JXL_FALSE);
          if (JxlDecoderSetPreferredColorProfile(decoder, &color_encoding) != JXL_DEC_SUCCESS) {
            qLog(Warning) << "Could not set the color profile for decoding JPEG XL image";
          }
        }
        break;
      case JXL_DEC_FRAME:{
        JxlFrameHeader frame_header{};
        if (JxlDecoderGetFrameHeader(decoder, &frame_header) != JXL_DEC_SUCCESS) {
          state.failed = true;
          return false;
        }
        state.frame_header = frame_header;
        state.last_frame = frame_header.is_last == JXL_TRUE;
        state.frame_delay = 0;
        if (info.have_animation && info.animation.tps_numerator > 0) {
          const quint64 delay = static_cast<quint64>(frame_header.duration) * 1000ULL * info.animation.tps_denominator / info.animation.tps_numerator;
          state.frame_delay = static_cast<int>(qMin(delay, static_cast<quint64>(60000)));
        }
        break;
      }
      case JXL_DEC_NEED_IMAGE_OUT_BUFFER:{
        // The orientation is applied by the decoder, so the size of the output can be swapped compared to the basic info.
        // Each frame gets its own image, the images of earlier frames can still be in use.
        const bool swapped = info.orientation >= JXL_ORIENT_TRANSPOSE;
        const JxlLayerInfo &layer_info = state.frame_header.layer_info;
        if (state.compose && !ImageLimits::SizeAllowed(layer_info.xsize, layer_info.ysize)) {
          qLog(Error) << "JPEG XL frame size" << layer_info.xsize << "x" << layer_info.ysize << "is not supported";
          state.failed = true;
          return false;
        }
        const int width = static_cast<int>(state.compose ? layer_info.xsize : swapped ? info.ysize : info.xsize);
        const int height = static_cast<int>(state.compose ? layer_info.ysize : swapped ? info.xsize : info.ysize);
        rgba_image = QImage(width, height, QImage::Format_RGBA8888);
        if (rgba_image.isNull()) {
          state.failed = true;
          return false;
        }
        pixel_format.align = static_cast<size_t>(rgba_image.bytesPerLine());
        size_t buffer_size = 0;
        if (JxlDecoderImageOutBufferSize(decoder, &pixel_format, &buffer_size) != JXL_DEC_SUCCESS || buffer_size > static_cast<size_t>(rgba_image.sizeInBytes())) {
          qLog(Error) << "JPEG XL image buffer size" << buffer_size << "does not match the image";
          state.failed = true;
          return false;
        }
        if (JxlDecoderSetImageOutBuffer(decoder, &pixel_format, rgba_image.bits(), buffer_size) != JXL_DEC_SUCCESS) {
          state.failed = true;
          return false;
        }
        break;
      }
      case JXL_DEC_FULL_IMAGE:
        if (rgba_image.isNull()) {
          state.failed = true;
          return false;
        }
        if (state.compose) {
          const JxlLayerInfo &layer_info = state.frame_header.layer_info;
          QImage canvas = state.reference_frames[layer_info.blend_info.source % kMaxReferenceFrames];
          // cjxl 0.7 saves the frames as reference 1, but writes that the next frame is drawn on reference 0, which is never saved.
          if (canvas.isNull() && layer_info.blend_info.source == 0) canvas = state.reference_frames[1];
          if (canvas.isNull()) {
            canvas = QImage(static_cast<int>(info.xsize), static_cast<int>(info.ysize), QImage::Format_RGBA8888);
            if (canvas.isNull()) {
              state.failed = true;
              return false;
            }
            canvas.fill(Qt::transparent);
          }
          BlendFrame(&canvas, rgba_image, layer_info, info.alpha_premultiplied == JXL_TRUE);
          // A frame that is shown is only kept for later frames when it isn't saved as the first reference.
          if (!state.last_frame && (state.frame_header.duration == 0 || layer_info.save_as_reference != 0)) {
            state.reference_frames[layer_info.save_as_reference % kMaxReferenceFrames] = canvas;
          }
          // A frame without a duration is a layer of the next frame that is shown.
          if (state.frame_header.duration == 0 && !state.last_frame) break;
          rgba_image = canvas;
        }
        ++state.current_frame;
        state.next_delay = qMax(kMinFrameDelayMs, state.frame_delay);
        if (!info.have_animation || state.last_frame) state.finished = true;
        *image = info.alpha_bits > 0 ? rgba_image : rgba_image.convertToFormat(QImage::Format_RGB32);
        {
          const QColorSpace color_space = ReadColorSpace(decoder, info);
          if (color_space.isValid()) image->setColorSpace(color_space);
        }
        return true;
      case JXL_DEC_SUCCESS:
        state.finished = true;
        return false;
      case JXL_DEC_NEED_MORE_INPUT:
        qLog(Error) << "JPEG XL data is truncated";
        state.failed = true;
        return false;
      case JXL_DEC_ERROR:
      default:
        qLog(Error) << "Could not decode JPEG XL image";
        state.failed = true;
        return false;
    }
  }

}

int JxlImageHandler::imageCount() const {

  if (!StartReading()) return 0;

  // The number of frames of an animation is only known after decoding all of them, 0 means unknown.
  return read_state_->info.have_animation ? 0 : 1;

}

int JxlImageHandler::loopCount() const {

  if (!StartReading() || !read_state_->info.have_animation) return 0;

  // JPEG XL counts how often the animation is played, Qt how often it is repeated, 0 plays it forever.
  const uint32_t num_loops = read_state_->info.animation.num_loops;
  if (num_loops == 0) return -1;

  return static_cast<int>(qMin(num_loops - 1, static_cast<uint32_t>(std::numeric_limits<int>::max())));

}

int JxlImageHandler::nextImageDelay() const {

  return read_state_ ? read_state_->next_delay : 0;

}

int JxlImageHandler::currentImageNumber() const {

  return read_state_ ? read_state_->current_frame : -1;

}

bool JxlImageHandler::jumpToImage(const int image_number) {

  if (!StartReading()) return false;

  // Going back to the start, to repeat the animation, decodes the data again from the start.
  if (image_number == 0) return CreateDecoder();

  return image_number == read_state_->current_frame + 1 && !read_state_->finished;

}

bool JxlImageHandler::write(const QImage &image) {

  if (image.isNull() || !device()) return false;
  if (!ImageLimits::SizeAllowed(static_cast<quint64>(image.width()), static_cast<quint64>(image.height()))) return false;

  const bool lossless = quality_ >= 100;

  QImage source_image = image;
  JxlColorEncoding color_encoding;
  JxlColorEncodingSetToSRGB(&color_encoding, JXL_FALSE);
  QByteArray icc_profile;
  if (ImageColorSpace::NeedsProfile(image.colorSpace()) && !ColorEncodingFromColorSpace(image.colorSpace(), &color_encoding)) {
    JxlColorEncodingSetToSRGB(&color_encoding, JXL_FALSE);
    if (lossless) {
      icc_profile = image.colorSpace().iccProfile();
    }
    else {
      // Decoders can't give back the colors of a lossy image in any ICC profile, Display P3 keeps more colors than sRGB.
      const QColorSpace display_p3(QColorSpace::DisplayP3);
      const QImage converted_image = image.convertedToColorSpace(display_p3);
      if (!converted_image.isNull()) {
        source_image = converted_image;
        ColorEncodingFromColorSpace(display_p3, &color_encoding);
      }
    }
  }

  const bool has_alpha = source_image.hasAlphaChannel();
  const QImage rgb_image = source_image.convertToFormat(has_alpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
  if (rgb_image.isNull()) return false;

  std::unique_ptr<JxlEncoder, EncoderDeleter> encoder(JxlEncoderCreate(nullptr));
  if (!encoder) return false;

  RunnerPtr runner = CreateRunner();
  if (runner && JxlEncoderSetParallelRunner(encoder.get(), JxlThreadParallelRunner, runner.get()) != JXL_ENC_SUCCESS) {
    return false;
  }

  JxlBasicInfo info;
  JxlEncoderInitBasicInfo(&info);
  info.xsize = static_cast<uint32_t>(rgb_image.width());
  info.ysize = static_cast<uint32_t>(rgb_image.height());
  info.bits_per_sample = 8;
  info.num_color_channels = 3;
  info.alpha_bits = has_alpha ? 8 : 0;
  info.num_extra_channels = has_alpha ? 1 : 0;
  info.uses_original_profile = lossless ? JXL_TRUE : JXL_FALSE;
  if (JxlEncoderSetBasicInfo(encoder.get(), &info) != JXL_ENC_SUCCESS) return false;

  if (icc_profile.isEmpty()) {
    if (JxlEncoderSetColorEncoding(encoder.get(), &color_encoding) != JXL_ENC_SUCCESS) return false;
  }
  else if (JxlEncoderSetICCProfile(encoder.get(), reinterpret_cast<const uint8_t*>(icc_profile.constData()), static_cast<size_t>(icc_profile.size())) != JXL_ENC_SUCCESS) {
    qLog(Error) << "Could not set the color profile for JPEG XL";
    return false;
  }

  JxlEncoderFrameSettings *frame_settings = JxlEncoderFrameSettingsCreate(encoder.get(), nullptr);
  if (!frame_settings) return false;
  JxlEncoderFrameSettingsSetOption(frame_settings, JXL_ENC_FRAME_SETTING_EFFORT, 7);
  if (lossless) {
    if (JxlEncoderSetFrameLossless(frame_settings, JXL_TRUE) != JXL_ENC_SUCCESS) return false;
  }
  else if (JxlEncoderSetFrameDistance(frame_settings, DistanceFromQuality(quality_)) != JXL_ENC_SUCCESS) {
    return false;
  }

  // The rows of the image data are padded, the encoder gets the padding as alignment.
  const size_t channels = has_alpha ? 4 : 3;
  const JxlPixelFormat pixel_format = { static_cast<uint32_t>(channels), JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, static_cast<size_t>(rgb_image.bytesPerLine()) };
  const size_t data_size = static_cast<size_t>(rgb_image.bytesPerLine()) * static_cast<size_t>(rgb_image.height() - 1) + static_cast<size_t>(rgb_image.width()) * channels;
  if (JxlEncoderAddImageFrame(frame_settings, &pixel_format, rgb_image.constBits(), data_size) != JXL_ENC_SUCCESS) {
    qLog(Error) << "Could not add image to JPEG XL encoder";
    return false;
  }
  JxlEncoderCloseInput(encoder.get());

  std::vector<uint8_t> output(kOutputChunkSize);
  uint8_t *next_out = output.data();
  size_t avail_out = output.size();
  JxlEncoderStatus status = JXL_ENC_NEED_MORE_OUTPUT;
  while (status == JXL_ENC_NEED_MORE_OUTPUT) {
    status = JxlEncoderProcessOutput(encoder.get(), &next_out, &avail_out);
    if (status == JXL_ENC_NEED_MORE_OUTPUT) {
      const size_t offset = static_cast<size_t>(next_out - output.data());
      output.resize(output.size() + kOutputChunkSize);
      next_out = output.data() + offset;
      avail_out = output.size() - offset;
    }
  }
  if (status != JXL_ENC_SUCCESS) {
    qLog(Error) << "Could not encode JPEG XL image";
    return false;
  }
  output.resize(static_cast<size_t>(next_out - output.data()));

  return device()->write(reinterpret_cast<const char*>(output.data()), static_cast<qint64>(output.size())) == static_cast<qint64>(output.size());

}

bool JxlImageHandler::supportsOption(const ImageOption option) const {
  return option == Quality || option == Animation;
}

QVariant JxlImageHandler::option(const ImageOption option) const {

  if (option == Quality) return quality_;
  // Qt asks whether this image is animated, a still image is read once.
  if (option == Animation) return StartReading() && read_state_->info.have_animation;

  return QVariant();

}

void JxlImageHandler::setOption(const ImageOption option, const QVariant &value) {

  if (option == Quality) {
    const int quality = value.toInt();
    // Qt passes -1 when no quality is set.
    quality_ = quality < 0 ? kDefaultQuality : qMin(quality, 100);
  }

}
