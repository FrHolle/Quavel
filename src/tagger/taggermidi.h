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

#ifndef TAGGERMIDI_H
#define TAGGERMIDI_H

#include <optional>

#include <QtGlobal>
#include <QByteArray>
#include <QString>

#include "taggerresult.h"

class Song;

// Reads the title and the length of standard MIDI files, which TagLib does not support. They have no tags to write.
namespace MIDI {

// Larger files are not read, usual MIDI files have less than one MiB.
constexpr qint64 kMaxFileSize = 8LL * 1024LL * 1024LL;

// A longer length comes from a damaged file, so it is not used.
constexpr qint64 kMaxLengthSec = 24LL * 60LL * 60LL;

constexpr int kMaxTextLength = 255;

struct Info {
  QString title;
  QString artist;
  qint64 length_nanosec = 0;
};

// Whether the data starts like a standard MIDI file.
bool HasMidiHeader(const QByteArray &data);

// Whether the file has an extension for MIDI, and starts like a standard MIDI file.
bool IsSupportedFile(const QString &filename);

// Returns no value when the data is not a MIDI file or has no track. The tracks of damaged files are read up to the damage.
std::optional<Info> Parse(const QByteArray &data);

// Returns a MIDI file with the same music, one track and one tempo, or an empty array when the data can't be played, or is longer than the maximum length.
// The MIDI parser of GStreamer before 1.26 applies the last tempo to the whole file, and doesn't play files which are truncated or have the time in frames.
// It only gets valid events this way.
QByteArray Normalize(const QByteArray &data, const qint64 max_length_sec = kMaxLengthSec);

// The song has the values for the file already, only the ones from the content are set.
TaggerResult ReadFile(const QString &filename, Song &song);

}  // namespace MIDI

#endif  // TAGGERMIDI_H
