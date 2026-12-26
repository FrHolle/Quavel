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

#include <QString>

// MIDI files only have the notes, GStreamer plays them with FluidSynth, which needs a sound font for the instruments.
namespace GstMidi {

// Sets the sound font for all pipelines which are created afterwards. FluidSynth looks for one of the system when it's empty or doesn't exist.
// Can be called from any thread.
void SetSoundFont(const QString &filename);
QString SoundFont();

// Has to be called before the pipeline is started, so MIDI files are played with the right tempo and the sound font.
void Connect(GstElement *pipeline);

// Whether the message about a missing plugin is about MIDI, which is also sent when there is no sound font.
bool IsMissingPluginMessage(GstMessage *message);

// Explains to the user what is needed to play MIDI files.
QString MissingPluginText();

}  // namespace GstMidi

#endif  // GSTMIDI_H
