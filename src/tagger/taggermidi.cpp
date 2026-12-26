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

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include <QtGlobal>
#include <QByteArray>
#include <QList>
#include <QChar>
#include <QString>
#include <QStringList>
#include <QStringDecoder>
#include <QFile>
#include <QFileInfo>

#include "constants/timeconstants.h"
#include "core/logging.h"
#include "core/song.h"

#include "taggermidi.h"
#include "taggerresult.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr qsizetype kChunkHeaderSize = 8;
constexpr qsizetype kHeaderDataSize = 6;
constexpr quint32 kDefaultTempo = 500000;  // Microseconds per quarter note, 120 BPM.

constexpr quint32 kMaxSystemExclusiveSize = 127;

constexpr quint8 kMetaText = 0x01;
constexpr quint8 kMetaTrackName = 0x03;
constexpr quint8 kMetaEndOfTrack = 0x2F;
constexpr quint8 kMetaTempo = 0x51;

// Normalized files have 50 microseconds for each tick, and 7 bits in each of the 4 bytes of a delta time.
constexpr quint16 kNormalizedDivision = 10000;
constexpr double kNormalizedMicrosecondsPerTick = 50.0;
constexpr quint64 kMaxDelta = 0x0FFFFFFF;

struct TempoChange {
  quint64 tick;
  quint32 tempo;
};

// An event for the synthesizer. A file can have millions of them, so they have no allocated data.
struct Event {
  quint64 tick;
  // Index in the list of the system exclusive messages, only for the status 0xF0.
  quint32 message;
  quint8 status;
  std::array<quint8, 2> values;
};

struct Events {
  QList<Event> events;
  QList<QByteArray> messages;
};

// Program changes and channel pressure have one value, the other events two.
constexpr int ValueCount(const quint8 status) { return (status & 0xF0) == 0xC0 || (status & 0xF0) == 0xD0 ? 1 : 2; }

struct Track {
  QString name;
  quint64 ticks = 0;
};

// Reads from a range of the data, and never past its end.
class Reader {
 public:
  Reader(const QByteArray &data, const qsizetype pos, const qsizetype end) : data_(data), pos_(pos), end_(end) {}

  bool AtEnd() const { return pos_ >= end_; }

  bool Peek(quint8 &value) const {
    if (AtEnd()) return false;
    value = static_cast<quint8>(data_.at(pos_));
    return true;
  }

  bool ReadByte(quint8 &value) {
    if (!Peek(value)) return false;
    ++pos_;
    return true;
  }

  // A variable length number has at most 4 bytes with 7 bits each.
  bool ReadNumber(quint32 &value) {
    value = 0;
    for (int i = 0; i < 4; ++i) {
      quint8 byte = 0;
      if (!ReadByte(byte)) return false;
      value = (value << 7) | (byte & 0x7F);
      if ((byte & 0x80) == 0) return true;
    }
    return false;
  }

  bool Skip(const quint32 size) {
    if (static_cast<qsizetype>(size) > end_ - pos_) return false;
    pos_ += static_cast<qsizetype>(size);
    return true;
  }

  bool ReadData(const quint32 size, QByteArray &value) {
    const qsizetype start = pos_;
    if (!Skip(size)) return false;
    value = data_.mid(start, static_cast<qsizetype>(size));
    return true;
  }

 private:
  const QByteArray &data_;
  qsizetype pos_;
  const qsizetype end_;
};

quint32 ReadBigEndian(const QByteArray &data, const qsizetype pos, const int size) {

  quint32 value = 0;
  for (int i = 0; i < size; ++i) {
    value = (value << 8) | static_cast<quint8>(data.at(pos + i));
  }
  return value;

}

// The encoding is not specified, most files are ASCII or Latin-1, newer ones can be UTF-8.
QString DecodeText(const QByteArray &data) {

  // Each character has at most 4 bytes, so more is never needed.
  const QByteArray text_data = data.left(MIDI::kMaxTextLength * 4);

  QStringDecoder decoder(QStringDecoder::Utf8);
  QString text = decoder(text_data);
  if (decoder.hasError()) text = QString::fromLatin1(text_data);

  text.removeIf([](const QChar c) { return c.category() == QChar::Other_Control && !c.isSpace(); });
  return text.simplified().left(MIDI::kMaxTextLength);

}

// Reads the events up to the end of the track, or up to the first invalid event.
// The events for the synthesizer are only added when there is a list for them.
Track ReadTrack(Reader reader, QList<TempoChange> &tempo_changes, QStringList &karaoke_titles, Events *events) {

  Track track;
  quint64 tick = 0;
  quint8 running_status = 0;

  while (!reader.AtEnd()) {
    quint32 delta = 0;
    if (!reader.ReadNumber(delta)) break;

    quint8 status = 0;
    if (!reader.Peek(status)) break;
    if (status >= 0x80) {
      reader.Skip(1);
    }
    else {
      if (running_status == 0) break;
      status = running_status;
    }

    if (status == 0xFF) {
      running_status = 0;
      quint8 type = 0;
      quint32 size = 0;
      if (!reader.ReadByte(type) || !reader.ReadNumber(size)) break;
      if (type == kMetaTempo || type == kMetaTrackName || type == kMetaText) {
        QByteArray value;
        if (!reader.ReadData(size, value)) break;
        if (type == kMetaTempo && value.size() == 3) {
          const quint32 tempo = ReadBigEndian(value, 0, 3);
          if (tempo > 0) tempo_changes << TempoChange{tick + delta, tempo};
        }
        else if (type == kMetaTrackName && track.name.isEmpty()) {
          track.name = DecodeText(value);
        }
        // Karaoke files have the title, and often the artist after it, in texts starting with "@T".
        else if (type == kMetaText && value.startsWith("@T") && karaoke_titles.count() < 2) {
          const QString text = DecodeText(value.mid(2));
          if (!text.isEmpty()) karaoke_titles << text;
        }
      }
      else if (!reader.Skip(size)) {
        break;
      }
      tick += delta;
      if (type == kMetaEndOfTrack) break;
    }
    else if (status == 0xF0 || status == 0xF7) {
      running_status = 0;
      quint32 size = 0;
      QByteArray value;
      if (!reader.ReadNumber(size) || !reader.ReadData(size, value)) break;
      tick += delta;
      // Only complete messages, like the ones to reset the synthesizer, not the parts of longer ones.
      if (events && status == 0xF0 && size > 1 && size <= kMaxSystemExclusiveSize && value.endsWith('\xF7') && std::all_of(value.cbegin(), value.cend() - 1, [](const char c) { return static_cast<quint8>(c) < 0x80; })) {
        events->events << Event{tick, static_cast<quint32>(events->messages.count()), status, {}};
        events->messages << value;
      }
    }
    else if (status < 0xF0) {
      running_status = status;
      std::array<quint8, 2> values{};
      if (!reader.ReadByte(values[0]) || (ValueCount(status) == 2 && !reader.ReadByte(values[1]))) break;
      tick += delta;
      if (events) {
        events->events << Event{tick, 0, status, {static_cast<quint8>(values[0] & 0x7F), static_cast<quint8>(values[1] & 0x7F)}};
      }
    }
    else {
      // The other system messages are not allowed in files.
      break;
    }
  }

  track.ticks = tick;

  return track;

}

// Converts ticks to the time, for ascending ticks.
// The time is calculated as floating point, the ticks of a damaged file multiplied by the tempo don't fit into 64 bits.
class Clock {
 public:
  Clock(const quint16 division, const QList<TempoChange> &tempo_changes) : tempo_changes_(tempo_changes) {

    if ((division & 0x8000) != 0) {
      // The ticks are parts of a frame, the tempo is not used.
      tempo_changes_.clear();
      const int frames_per_second = -static_cast<int>(static_cast<qint8>(division >> 8));
      const int ticks_per_frame = division & 0xFF;
      if (frames_per_second <= 0 || ticks_per_frame <= 0) return;
      // 29 stands for 29.97 frames per second.
      const double rate = frames_per_second == 29 ? 30000.0 / 1001.0 : static_cast<double>(frames_per_second);
      microseconds_per_tick_ = 1000000.0 / (rate * ticks_per_frame);
      return;
    }

    division_ = division;
    if (division_ > 0) microseconds_per_tick_ = static_cast<double>(kDefaultTempo) / division_;
    // The tempo changes can be in any track, and apply to all of them.
    std::stable_sort(tempo_changes_.begin(), tempo_changes_.end(), [](const TempoChange &a, const TempoChange &b) { return a.tick < b.tick; });

  }

  // The time is not known without a valid division.
  bool IsValid() const { return microseconds_per_tick_ > 0.0; }

  double Microseconds(const quint64 tick) {

    while (IsValid() && next_ < tempo_changes_.count() && tempo_changes_.at(next_).tick < tick) {
      const TempoChange &tempo_change = tempo_changes_.at(next_);
      Advance(tempo_change.tick);
      microseconds_per_tick_ = static_cast<double>(tempo_change.tempo) / division_;
      ++next_;
    }
    Advance(tick);

    return microseconds_;

  }

 private:
  void Advance(const quint64 tick) {
    microseconds_ += static_cast<double>(tick - tick_) * microseconds_per_tick_;
    tick_ = tick;
  }

  QList<TempoChange> tempo_changes_;
  quint16 division_ = 0;
  double microseconds_per_tick_ = 0.0;
  double microseconds_ = 0.0;
  quint64 tick_ = 0;
  qsizetype next_ = 0;
};

struct Content {
  MIDI::Info info;
  quint16 division = 0;
  QList<TempoChange> tempo_changes;
  quint64 ticks = 0;
};

std::optional<Content> ReadContent(const QByteArray &data, Events *events) {

  if (!MIDI::HasMidiHeader(data) || data.size() < kChunkHeaderSize + kHeaderDataSize) return std::nullopt;

  const qsizetype header_size = static_cast<qsizetype>(ReadBigEndian(data, 4, 4));
  if (header_size < kHeaderDataSize || header_size > data.size() - kChunkHeaderSize) return std::nullopt;

  Content content;
  content.division = static_cast<quint16>(ReadBigEndian(data, 12, 2));

  QStringList karaoke_titles;
  QString name;
  bool has_track = false;

  // The number of tracks in the header can be wrong, so all chunks are read.
  qsizetype pos = kChunkHeaderSize + header_size;
  while (data.size() - pos >= kChunkHeaderSize) {
    const bool is_track = data.mid(pos, 4) == "MTrk";
    const qsizetype size = static_cast<qsizetype>(ReadBigEndian(data, pos + 4, 4));
    pos += kChunkHeaderSize;
    // The size can be larger than the rest of a truncated file.
    const qsizetype end = pos + std::min(size, data.size() - pos);
    if (is_track) {
      const Track track = ReadTrack(Reader(data, pos, end), content.tempo_changes, karaoke_titles, events);
      // Only the name of the first track is the name of the music, the others are usually the instruments.
      if (!has_track) name = track.name;
      has_track = true;
      content.ticks = std::max(content.ticks, track.ticks);
    }
    pos = end;
  }

  if (!has_track) return std::nullopt;

  content.info.title = karaoke_titles.isEmpty() ? name : karaoke_titles.first();
  if (karaoke_titles.count() > 1) content.info.artist = karaoke_titles.at(1);

  Clock clock(content.division, content.tempo_changes);
  const double microseconds = clock.IsValid() ? clock.Microseconds(content.ticks) : 0.0;
  if (microseconds <= static_cast<double>(MIDI::kMaxLengthSec) * 1000000.0) {
    content.info.length_nanosec = static_cast<qint64>(microseconds * 1000.0);
  }

  return content;

}

QByteArray BigEndian(const quint32 value, const int size) {

  QByteArray data;
  for (int i = size - 1; i >= 0; --i) {
    data.append(static_cast<char>((value >> (8 * i)) & 0xFF));
  }
  return data;

}

void AppendNumber(QByteArray &data, const quint32 value) {

  for (int shift = 21; shift > 0; shift -= 7) {
    if ((value >> shift) != 0) data.append(static_cast<char>(((value >> shift) & 0x7F) | 0x80));
  }
  data.append(static_cast<char>(value & 0x7F));

}

}  // namespace

bool MIDI::HasMidiHeader(const QByteArray &data) {
  return data.startsWith("MThd");
}

bool MIDI::IsSupportedFile(const QString &filename) {

  if (Song::FiletypeByExtension(QFileInfo(filename).suffix()) != Song::FileType::MIDI) return false;

  QFile file(filename);
  return file.open(QIODevice::ReadOnly) && HasMidiHeader(file.read(4));

}

std::optional<MIDI::Info> MIDI::Parse(const QByteArray &data) {

  const std::optional<Content> content = ReadContent(data, nullptr);
  if (!content.has_value()) return std::nullopt;

  return content->info;

}

QByteArray MIDI::Normalize(const QByteArray &data, const qint64 max_length_sec) {

  if (data.size() > kMaxFileSize) return QByteArray();

  Events events;
  const std::optional<Content> content = ReadContent(data, &events);
  if (!content.has_value() || content->info.length_nanosec <= 0 || content->info.length_nanosec > max_length_sec * kNsecPerSec) return QByteArray();

  // The events at the same time stay in the order of the tracks.
  std::stable_sort(events.events.begin(), events.events.end(), [](const Event &a, const Event &b) { return a.tick < b.tick; });

  QByteArray track("\x00\xFF\x51\x03", 4);
  track.append(BigEndian(kDefaultTempo, 3));

  Clock clock(content->division, content->tempo_changes);
  quint64 last_tick = 0;
  const auto append_delta = [&track, &clock, &last_tick](const quint64 event_tick) {
    const quint64 tick = static_cast<quint64>(clock.Microseconds(event_tick) / kNormalizedMicrosecondsPerTick + 0.5);
    quint64 delta = tick - last_tick;
    last_tick = tick;
    // A longer pause is divided by empty texts.
    while (delta > kMaxDelta) {
      AppendNumber(track, static_cast<quint32>(kMaxDelta));
      track.append("\xFF\x01\x00", 3);
      delta -= kMaxDelta;
    }
    AppendNumber(track, static_cast<quint32>(delta));
  };
  for (const Event &event : std::as_const(events.events)) {
    append_delta(event.tick);
    track.append(static_cast<char>(event.status));
    if (event.status == 0xF0) {
      const QByteArray &message = events.messages.at(event.message);
      track.append(static_cast<char>(message.size()));
      track.append(message);
    }
    else {
      for (int i = 0; i < ValueCount(event.status); ++i) track.append(static_cast<char>(event.values.at(static_cast<size_t>(i))));
    }
  }
  append_delta(content->ticks);
  track.append("\xFF\x2F\x00", 3);

  return "MThd" + BigEndian(kHeaderDataSize, 4) + BigEndian(0, 2) + BigEndian(1, 2) + BigEndian(kNormalizedDivision, 2) + "MTrk" + BigEndian(static_cast<quint32>(track.size()), 4) + track;

}

TaggerResult MIDI::ReadFile(const QString &filename, Song &song) {

  QFile file(filename);
  if (!file.open(QIODevice::ReadOnly)) {
    return TaggerResult(TaggerResult::ErrorCode::FileOpenError, file.errorString());
  }

  qLog(Debug) << "Reading MIDI file" << filename;

  if (file.size() > kMaxFileSize) {
    qLog(Error) << "MIDI file" << filename << "is too large";
    return TaggerResult::ErrorCode::FileParseError;
  }

  // The size is limited here too, the file can grow, or be a device without a size.
  const std::optional<Info> info = Parse(file.read(kMaxFileSize));
  if (!info.has_value()) {
    qLog(Error) << "MIDI file" << filename << "is damaged";
    return TaggerResult::ErrorCode::FileParseError;
  }

  song.set_title(info->title);
  song.set_artist(info->artist);
  if (info->length_nanosec > 0) song.set_length_nanosec(info->length_nanosec);
  song.set_filetype(Song::FileType::MIDI);
  song.set_valid(true);

  return TaggerResult::ErrorCode::Success;

}
