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

#ifndef GSTMIDI_H
#define GSTMIDI_H

#include <gst/gst.h>

#include <QtGlobal>
#include <QString>

#include "tagger/taggermidi.h"

// MIDI files only have the notes, GStreamer plays them with FluidSynth, which needs a sound font for the instruments.
namespace GstMidi {

// The synthesizer is slow, with 64 voices it's only about 8 times as fast as the playback, and a small file can have hours of audio.
// So longer files are not analyzed in the background.
constexpr qint64 kMaxAnalysisLengthSec = 30LL * 60LL;

// Sets the sound font for all pipelines which are created afterwards. FluidSynth looks for one of the system when it's empty or doesn't exist.
// Can be called from any thread.
void SetSoundFont(const QString &filename);
QString SoundFont();

// Has to be called before the pipeline is started, so MIDI files are played with the right tempo and the sound font.
// Files which are longer than the maximum length are refused.
void Connect(GstElement *pipeline, const qint64 max_length_sec = MIDI::kMaxLengthSec);

// Whether the message about a missing plugin is about MIDI, which is also sent when there is no sound font.
bool IsMissingPluginMessage(GstMessage *message);

// Explains to the user what is needed to play MIDI files.
QString MissingPluginText();

}  // namespace GstMidi

#endif  // GSTMIDI_H
