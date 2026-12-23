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
#include <memory>

#include <QtGlobal>
#include <QtEndian>
#include <QByteArray>
#include <QIODevice>
#include <QImage>
#include <QList>
#include <QPainter>
#include <QRect>
#include <QVariant>

#include "core/logging.h"
#include "imagelimits.h"
#include "apngimagehandler.h"

namespace {

constexpr char kPngSignature[] = "\x89PNG\r\n\x1a\n";
constexpr qsizetype kPngSignatureSize = 8;
// The length and type before the data of a chunk, and the checksum after it.
constexpr qsizetype kChunkHeaderSize = 8;
constexpr qsizetype kChunkOverhead = 12;
constexpr qsizetype kImageHeaderSize = 13;
constexpr qsizetype kFrameControlSize = 26;
constexpr qint64 kFirstPeekSize = 4096;
// The chunk with the animation is before the image data, only a color profile and texts can be before it.
constexpr qint64 kMaxPeekSize = 4 * 1024 * 1024;
// Frames shown shorter than this are shown this long, so a broken animation can't keep the processor busy.
constexpr int kMinFrameDelayMs = 20;

enum class DisposeOp : quint8 {
  None = 0,
  Background = 1,
  Previous = 2,
};

struct Frame {
  QRect rect;
  int delay = 0;
  DisposeOp dispose_op = DisposeOp::None;
  bool blend_over = false;
  // The compressed image data, without the headers of the chunks.
  QByteArray data;
};

quint16 ReadUInt16(const QByteArray &data, const qsizetype pos) {
  return static_cast<quint16>(static_cast<quint8>(data.at(pos)) << 8U | static_cast<quint8>(data.at(pos + 1)));
}

quint32 ReadUInt32(const QByteArray &data, const qsizetype pos) {
  return static_cast<quint32>(ReadUInt16(data, pos)) << 16U | ReadUInt16(data, pos + 2);
}

void AppendUInt32(QByteArray &data, const quint32 value) {

  const quint32 big_endian_value = qToBigEndian(value);
  data.append(reinterpret_cast<const char*>(&big_endian_value), sizeof(big_endian_value));

}

quint32 Crc32(const char *data, const qsizetype size) {

  static const std::array<quint32, 256> table = []() {
    std::array<quint32, 256> result{};
    for (quint32 i = 0; i < 256; ++i) {
      quint32 value = i;
      for (int bit = 0; bit < 8; ++bit) value = (value & 1U) ? 0xEDB88320U ^ (value >> 1U) : value >> 1U;
      result[i] = value;
    }
    return result;
  }();

  quint32 crc = 0xFFFFFFFFU;
  for (qsizetype i = 0; i < size; ++i) crc = table[(crc ^ static_cast<quint8>(data[i])) & 0xFFU] ^ (crc >> 8U);

  return crc ^ 0xFFFFFFFFU;

}

void AppendChunk(QByteArray &png, const QByteArray &type, const QByteArray &data) {

  AppendUInt32(png, static_cast<quint32>(data.size()));
  const qsizetype pos = png.size();
  png.append(type);
  png.append(data);
  AppendUInt32(png, Crc32(png.constData() + pos, png.size() - pos));

}

}  // namespace

struct ApngImageHandler::ReadState {
  QByteArray data;
  QByteArray image_header;
  // The chunks for the colors, like the palette and the transparency, are the same for all frames.
  QByteArray color_chunks;
  QList<Frame> frames;
  quint32 num_plays = 0;
  QImage canvas;
  bool failed = false;
  int next_index = 0;
  int next_delay = 0;

  bool Parse();
  QImage DecodeFrame(const Frame &frame) const;
};

bool ApngImageHandler::ReadState::Parse() {

  bool animated = false;
  bool image_data_seen = false;

  qsizetype pos = kPngSignatureSize;
  while (data.size() - pos >= kChunkOverhead) {
    const quint32 chunk_size = ReadUInt32(data, pos);
    if (static_cast<qint64>(chunk_size) > data.size() - pos - kChunkOverhead) return false;
    const qsizetype size = static_cast<qsizetype>(chunk_size);
    const QByteArray type = data.mid(pos + 4, 4);
    const QByteArray chunk = data.mid(pos + kChunkHeaderSize, size);

    if (type == "IHDR") {
      if (size != kImageHeaderSize || !image_header.isEmpty()) return false;
      image_header = chunk;
      if (!ImageLimits::SizeAllowed(ReadUInt32(chunk, 0), ReadUInt32(chunk, 4))) return false;
    }
    else if (image_header.isEmpty()) {
      return false;
    }
    else if (type == "acTL") {
      if (size < 8) return false;
      num_plays = ReadUInt32(chunk, 4);
      animated = true;
    }
    else if (type == "fcTL") {
      if (size != kFrameControlSize) return false;
      const quint64 width = ReadUInt32(chunk, 4);
      const quint64 height = ReadUInt32(chunk, 8);
      const quint64 x = ReadUInt32(chunk, 12);
      const quint64 y = ReadUInt32(chunk, 16);
      if (width == 0 || height == 0 || x + width > ReadUInt32(image_header, 0) || y + height > ReadUInt32(image_header, 4)) return false;
      Frame frame;
      frame.rect = QRect(static_cast<int>(x), static_cast<int>(y), static_cast<int>(width), static_cast<int>(height));
      // A denominator of 0 means hundredths of a second.
      const int denominator = ReadUInt16(chunk, 22) == 0 ? 100 : ReadUInt16(chunk, 22);
      frame.delay = qBound(kMinFrameDelayMs, ReadUInt16(chunk, 20) * 1000 / denominator, 60000);
      const quint8 dispose_op = static_cast<quint8>(chunk[24]);
      if (dispose_op > static_cast<quint8>(DisposeOp::Previous)) return false;
      frame.dispose_op = static_cast<DisposeOp>(dispose_op);
      frame.blend_over = chunk[25] == 1;
      frames << frame;
    }
    else if (type == "IDAT") {
      image_data_seen = true;
      // Without a frame before it, the image is only for programs that can't show the animation.
      if (!frames.isEmpty()) frames.last().data.append(chunk);
    }
    else if (type == "fdAT") {
      // The data starts with a sequence number.
      if (size < 4 || frames.isEmpty()) return false;
      frames.last().data.append(chunk.constData() + 4, size - 4);
    }
    else if (type == "IEND") {
      break;
    }
    else if (!image_data_seen && (type == "PLTE" || type == "tRNS" || type == "gAMA" || type == "cHRM" || type == "sRGB" || type == "iCCP" || type == "sBIT")) {
      AppendChunk(color_chunks, type, chunk);
    }

    pos += size + kChunkOverhead;
  }

  if (!animated || frames.isEmpty()) return false;
  for (const Frame &frame : std::as_const(frames)) {
    if (frame.data.isEmpty()) return false;
  }

  return true;

}

QImage ApngImageHandler::ReadState::DecodeFrame(const Frame &frame) const {

  // Each frame is compressed like a still image, so it is read as a PNG image with the size of the frame.
  QByteArray header;
  AppendUInt32(header, static_cast<quint32>(frame.rect.width()));
  AppendUInt32(header, static_cast<quint32>(frame.rect.height()));
  header.append(image_header.mid(8));

  QByteArray png(kPngSignature, kPngSignatureSize);
  AppendChunk(png, "IHDR", header);
  png.append(color_chunks);
  AppendChunk(png, "IDAT", frame.data);
  AppendChunk(png, "IEND", QByteArray());

  QImage image;
  if (!image.loadFromData(png, "png") || image.size() != frame.rect.size()) return QImage();

  return image;

}

ApngImageHandler::ApngImageHandler() = default;

ApngImageHandler::~ApngImageHandler() = default;

bool ApngImageHandler::CanRead(QIODevice *device) {

  if (!device) return false;

  for (qint64 peek_size = kFirstPeekSize; peek_size <= kMaxPeekSize; peek_size *= 4) {
    const QByteArray data = device->peek(peek_size);
    if (!data.startsWith(QByteArray::fromRawData(kPngSignature, kPngSignatureSize))) return false;
    qint64 pos = kPngSignatureSize;
    while (pos + kChunkHeaderSize <= data.size()) {
      const QByteArray type = data.mid(pos + 4, 4);
      if (type == "acTL") return true;
      if (type == "IDAT" || type == "IEND") return false;
      pos += static_cast<qint64>(ReadUInt32(data, pos)) + kChunkOverhead;
    }
    if (data.size() < peek_size) return false;
  }

  return false;

}

bool ApngImageHandler::canRead() const {

  // While reading the animation the data is already read from the device, it can be read as long as frames are left.
  if (read_state_) return !read_state_->failed && read_state_->next_index < imageCount();

  if (CanRead(device())) {
    setFormat("apng");
    return true;
  }

  return false;

}

bool ApngImageHandler::StartReading() const {

  if (read_state_) return !read_state_->failed;

  if (!device()) return false;

  read_state_ = std::make_unique<ReadState>();
  read_state_->data = device()->readAll();
  if (!read_state_->Parse()) {
    // The still image can be valid even when the animation is not.
    qLog(Error) << "Could not read the animation of the PNG image, using the still image";
    read_state_->frames.clear();
  }

  return true;

}

bool ApngImageHandler::read(QImage *image) {

  if (!image || !StartReading()) return false;

  ReadState &state = *read_state_;
  if (state.next_index >= imageCount()) return false;

  if (state.frames.isEmpty()) {
    ++state.next_index;
    state.failed = !image->loadFromData(state.data, "png");
    return !state.failed;
  }

  if (state.next_index == 0) {
    state.canvas = QImage(static_cast<int>(ReadUInt32(state.image_header, 0)), static_cast<int>(ReadUInt32(state.image_header, 4)), QImage::Format_ARGB32_Premultiplied);
    if (state.canvas.isNull()) {
      state.failed = true;
      return false;
    }
    state.canvas.fill(Qt::transparent);
  }

  const Frame &frame = state.frames.at(state.next_index);
  const QImage frame_image = state.DecodeFrame(frame);
  if (frame_image.isNull()) {
    qLog(Error) << "Could not decode frame" << state.next_index << "of the animated PNG image";
    state.failed = true;
    return false;
  }

  const QImage previous_canvas = frame.dispose_op == DisposeOp::Previous ? state.canvas : QImage();
  {
    QPainter p(&state.canvas);
    p.setCompositionMode(frame.blend_over ? QPainter::CompositionMode_SourceOver : QPainter::CompositionMode_Source);
    p.drawImage(frame.rect, frame_image);
  }
  *image = state.canvas;

  // Prepare the canvas for the next frame.
  if (frame.dispose_op == DisposeOp::Background || (frame.dispose_op == DisposeOp::Previous && state.next_index == 0)) {
    QPainter p(&state.canvas);
    p.setCompositionMode(QPainter::CompositionMode_Clear);
    p.fillRect(frame.rect, Qt::transparent);
  }
  else if (frame.dispose_op == DisposeOp::Previous) {
    state.canvas = previous_canvas;
  }

  state.next_delay = frame.delay;
  ++state.next_index;

  return true;

}

bool ApngImageHandler::supportsOption(const ImageOption option) const {
  return option == Animation;
}

QVariant ApngImageHandler::option(const ImageOption option) const {

  if (option == Animation) return imageCount() > 1;

  return QVariant();

}

int ApngImageHandler::imageCount() const {

  if (!StartReading()) return 0;

  return static_cast<int>(qMax(static_cast<qsizetype>(1), read_state_->frames.count()));

}

int ApngImageHandler::loopCount() const {

  if (imageCount() <= 1) return 0;

  // PNG counts how often the animation is played, Qt how often it is repeated, 0 plays it forever.
  if (read_state_->num_plays == 0) return -1;

  return static_cast<int>(qMin(read_state_->num_plays - 1, 0x7FFFFFFFU));

}

int ApngImageHandler::nextImageDelay() const {
  return read_state_ ? read_state_->next_delay : 0;
}

int ApngImageHandler::currentImageNumber() const {
  return read_state_ ? read_state_->next_index - 1 : -1;
}

bool ApngImageHandler::jumpToImage(const int image_number) {

  if (!StartReading()) return false;

  // The frames are drawn on each other, so only the start and the next frame can be read.
  if (image_number == 0) {
    read_state_->next_index = 0;
    return true;
  }

  return image_number == read_state_->next_index && image_number < imageCount();

}
