/*
 * Strawberry Music Player
 * Copyright 2018-2026, Jonas Kvinge <jonas@jkvinge.net>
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

#include <cstdint>

#include <taglib/fileref.h>
#include <taglib/tbytevector.h>
#include <taglib/tfilestream.h>
#include <taglib/tiostream.h>

#include <QtGlobal>
#include <QString>
#include <QFile>

#include "taggerfilestream.h"
#include "taglibfilereffactory.h"

namespace {

// TagLib reads the objects and descriptors of an ASF header by the numbers in the file, not by the sizes of the objects.
// With wrong numbers it goes on through the whole file, which takes long and needs a lot of memory.
// This follows the header the same way, without storing anything, and stops at limits which files with real tags are far below.
class ASFHeaderCheck {
 public:
  explicit ASFHeaderCheck(TagLib::IOStream *stream) : stream_(stream), length_(static_cast<int64_t>(stream->length())), position_(0), objects_(0), descriptors_(0) {}

  static bool IsASF(TagLib::IOStream *stream) {
    stream->seek(0);
    return stream->readBlock(16) == TagLib::ByteVector("\x30\x26\xB2\x75\x8E\x66\xCF\x11\xA6\xD9\x00\xAA\x00\x62\xCE\x6C", 16);
  }

  bool WithinLimits() {

    Skip(16 + 8);
    const uint64_t count = Read(4);
    Skip(2);
    for (uint64_t i = 0; i < count && !AtEnd(); ++i) {
      if (++objects_ > kMaxObjects) return false;
      const TagLib::ByteVector guid = ReadGuid();
      const uint64_t size = Read(8);
      if (AtEnd()) break;
      if (guid == TagLib::ByteVector("\x33\x26\xB2\x75\x8E\x66\xCF\x11\xA6\xD9\x00\xAA\x00\x62\xCE\x6C", 16)) {  // Content description
        uint64_t text_size = 0;
        for (int j = 0; j < 5; ++j) text_size += Read(2);
        Skip(text_size);
      }
      else if (guid == TagLib::ByteVector("\x40\xA4\xD0\xD2\x07\xE3\xD2\x11\x97\xF0\x00\xA0\xC9\x5E\xA8\x50", 16)) {  // Extended content description
        if (!Descriptors(false)) return false;
      }
      else if (guid == TagLib::ByteVector("\xB5\x03\xBF\x5F\x2E\xA9\xCF\x11\x8E\xE3\x00\xC0\x0C\x20\x53\x65", 16)) {  // Header extension
        if (!HeaderExtension()) return false;
      }
      else {
        SkipObject(size);
      }
      if (position_ > kMaxHeaderSize) return false;
    }
    return true;

  }

 private:
  static constexpr int kMaxObjects = 10000;
  static constexpr int kMaxDescriptors = 50000;
  static constexpr int64_t kMaxHeaderSize = 256LL * 1024 * 1024;

  bool AtEnd() const { return position_ >= length_; }

  void Skip(const uint64_t size) {
    position_ = size > static_cast<uint64_t>(length_ - position_) ? length_ : position_ + static_cast<int64_t>(size);
  }

  TagLib::ByteVector ReadBytes(const unsigned int size) {
    stream_->seek(static_cast<decltype(stream_->tell())>(position_));
    const TagLib::ByteVector data = stream_->readBlock(size);
    Skip(size);
    return data;
  }

  TagLib::ByteVector ReadGuid() { return ReadBytes(16); }

  // Little endian, 0 at the end of the file like in TagLib.
  uint64_t Read(const unsigned int size) {
    const TagLib::ByteVector data = ReadBytes(size);
    if (data.size() != size) return 0;
    uint64_t value = 0;
    for (unsigned int i = 0; i < size; ++i) value |= static_cast<uint64_t>(static_cast<unsigned char>(data[i])) << (8 * i);
    return value;
  }

  // TagLib uses the lower 32 bits of the size, and doesn't read the object when it's larger than the file.
  void SkipObject(const uint64_t object_size) {
    const uint64_t size = object_size & 0xffffffffU;
    if (size > 24 && size <= static_cast<uint64_t>(length_)) Skip(size - 24);
  }

  bool HeaderExtension() {

    Skip(18);
    const uint64_t data_size = Read(4);
    uint64_t data_position = 0;
    while (data_position < data_size && !AtEnd()) {
      if (++objects_ > kMaxObjects) return false;
      const TagLib::ByteVector guid = ReadGuid();
      const uint64_t size = Read(8);
      if (size > data_size - data_position) break;
      if (guid == TagLib::ByteVector("\xEA\xCB\xF8\xC5\xAF\x5B\x77\x48\x84\x67\xAA\x8C\x44\xFA\x4C\xCA", 16) ||  // Metadata
          guid == TagLib::ByteVector("\x94\x1C\x23\x44\x98\x94\xD1\x49\xA1\x41\x1D\x13\x4E\x45\x70\x54", 16)) {  // Metadata library
        if (!Descriptors(true)) return false;
      }
      else {
        SkipObject(size);
      }
      if (position_ > kMaxHeaderSize) return false;
      data_position += size;
    }
    return true;

  }

  bool Descriptors(const bool metadata) {

    const uint64_t count = Read(2);
    // TagLib also goes through the ones which are missing at the end of the file.
    descriptors_ += static_cast<int>(count);
    if (descriptors_ > kMaxDescriptors) return false;
    for (uint64_t i = 0; i < count && !AtEnd(); ++i) {
      uint64_t type = 0;
      uint64_t size = 0;
      if (metadata) {
        Skip(4);  // Language and stream
        const uint64_t name_size = Read(2);
        type = Read(2);
        size = Read(4);
        Skip(name_size);
      }
      else {
        Skip(Read(2));
        type = Read(2);
        size = Read(2);
      }
      switch (type) {
        case 0:  // Text
        case 1:  // Bytes
        case 6:  // GUID
          Skip(size);
          break;
        case 2:  // Bool
          Skip(metadata ? 2 : 4);
          break;
        case 3:  // 32 bit
          Skip(4);
          break;
        case 4:  // 64 bit
          Skip(8);
          break;
        case 5:  // 16 bit
          Skip(2);
          break;
        default:
          break;
      }
    }
    return true;

  }

  TagLib::IOStream *stream_;
  const int64_t length_;
  int64_t position_;
  int objects_;
  int descriptors_;
};

}  // namespace

TagLib::IOStream *TagLibFileRefFactory::GetReadOnlyStream(const QString &filename) {

#ifdef Q_OS_WIN32
  return new TagLib::FileStream(filename.toStdWString().c_str(), true);
#else
  return new TagLib::FileStream(QFile::encodeName(filename).constData(), true);
#endif

}

// The stream for saving records when writing the file failed, which TagLib doesn't report.
TagLib::IOStream *TagLibFileRefFactory::GetReadWriteStream(const QString &filename) {

  return new TaggerFileStream(filename, false);

}

TagLib::FileRef *TagLibFileRefFactory::GetFileRef(TagLib::IOStream *iostream) {

  // TagLib doesn't support MIDI, but can take the events for the frames of another format, so these files are never read or written with it.
  if (iostream && iostream->isOpen()) {
    iostream->seek(0);
    const bool is_midi = iostream->readBlock(4) == TagLib::ByteVector("MThd", 4);
    iostream->seek(0);
    if (is_midi) return new TagLib::FileRef();
    const bool is_damaged_asf = ASFHeaderCheck::IsASF(iostream) && !ASFHeaderCheck(iostream).WithinLimits();
    iostream->seek(0);
    if (is_damaged_asf) return new TagLib::FileRef();
  }

  return new TagLib::FileRef(iostream);

}
