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

#ifndef TRANSCRIPTUTILS_H
#define TRANSCRIPTUTILS_H

#include <QtGlobal>
#include <QString>

// Converts transcripts with times, SRT and WebVTT, to synchronized lyrics (LRC) and back.
// The Android app does the same, both are tested with tests/data/transcripts.json.
namespace Utilities {

// Transcripts are larger than LRC files, since each line has a start and an end.
constexpr qint64 kMaxTranscriptFileSize = 4 * 1024 * 1024;

// Returns LRC for the transcript, or an empty string if it's not SRT or WebVTT, or has no text.
QString TranscriptToLRC(const QString &transcript);

// Returns an empty string if the lyrics are not valid LRC with text. The length is 0 if it's not known.
QString LRCToSRT(const QString &lrc, const qint64 length_ms);
QString LRCToVTT(const QString &lrc, const qint64 length_ms);
// The lines without their times, lyrics which are not LRC are only returned with normal line breaks.
QString LRCToText(const QString &lrc);

// Whether the filename has the extension of a transcript which can be converted to LRC.
bool IsTranscriptFilename(const QString &filename);

}  // namespace Utilities

#endif  // TRANSCRIPTUTILS_H
