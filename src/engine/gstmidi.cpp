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

#include "gstmidi.h"

#include <glib.h>
#include <gst/gst.h>

#include <QtGlobal>
#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QString>

#include "core/logging.h"
#include "core/signalchecker.h"
#include "tagger/taggermidi.h"

namespace {

constexpr char kParser[] = "midiparse";
constexpr char kSynthesizer[] = "fluiddec";

QMutex mutex_sound_font_;
QString sound_font_;

// The data of the file, until all of it is there.
struct ParserInput {
  explicit ParserInput(const qint64 _max_length_sec) : max_length_sec(_max_length_sec) {}
  const qint64 max_length_sec;
  QByteArray data;
  bool finished = false;
};

// Collects the file before it gets to the parser, and gives the parser the normalized one instead.
GstPadProbeReturn ParserProbeCallback(GstPad *pad, GstPadProbeInfo *info, gpointer data) {

  ParserInput *input = static_cast<ParserInput*>(data);

  if ((GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_QUERY_UPSTREAM) != 0) {
    // Without an answer to this query the parser gets the data pushed, instead of reading it on its own.
    return GST_QUERY_TYPE(GST_PAD_PROBE_INFO_QUERY(info)) == GST_QUERY_SCHEDULING ? GST_PAD_PROBE_DROP : GST_PAD_PROBE_OK;
  }

  if (input->finished) return GST_PAD_PROBE_OK;

  if ((GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_BUFFER) != 0) {
    GstMapInfo map;
    GstBuffer *buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    // A file which is too large is refused when it's normalized.
    if (input->data.size() <= MIDI::kMaxFileSize && gst_buffer_map(buffer, &map, GST_MAP_READ)) {
      input->data.append(reinterpret_cast<const char*>(map.data), static_cast<qsizetype>(map.size));
      gst_buffer_unmap(buffer, &map);
    }
    return GST_PAD_PROBE_DROP;
  }

  if ((GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM) != 0 && GST_EVENT_TYPE(GST_PAD_PROBE_INFO_EVENT(info)) == GST_EVENT_EOS) {
    input->finished = true;
    const QByteArray normalized = MIDI::Normalize(input->data, input->max_length_sec);
    input->data.clear();
    if (normalized.isEmpty()) {
      // The parser reports an error when it has no data.
      qLog(Error) << "The MIDI file is damaged, too long or has no music";
    }
    else {
      GstBuffer *buffer = gst_buffer_new_allocate(nullptr, static_cast<gsize>(normalized.size()), nullptr);
      gst_buffer_fill(buffer, 0, normalized.constData(), static_cast<gsize>(normalized.size()));
      gst_pad_chain(pad, buffer);
    }
  }

  return GST_PAD_PROBE_OK;

}

void SetupParser(GstElement *element, const qint64 max_length_sec) {

  GstPad *pad = gst_element_get_static_pad(element, "sink");
  if (!pad) return;
  gst_pad_add_probe(pad, static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM | GST_PAD_PROBE_TYPE_QUERY_UPSTREAM), &ParserProbeCallback, new ParserInput(max_length_sec), [](gpointer data) { delete static_cast<ParserInput*>(data); });
  gst_object_unref(pad);

}

// The synthesizer also sets a decoding time, which "scaletempo" doesn't convert when the speed is changed, and the sink prefers it.
GstPadProbeReturn SynthesizerProbeCallback(GstPad *pad, GstPadProbeInfo *info, gpointer data) {

  Q_UNUSED(pad)
  Q_UNUSED(data)

  GstBuffer *buffer = gst_buffer_make_writable(GST_PAD_PROBE_INFO_BUFFER(info));
  GST_BUFFER_DTS(buffer) = GST_CLOCK_TIME_NONE;
  GST_PAD_PROBE_INFO_DATA(info) = buffer;

  return GST_PAD_PROBE_OK;

}

void SetupSynthesizer(GstElement *element) {

  GstPad *pad = gst_element_get_static_pad(element, "src");
  if (pad) {
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, &SynthesizerProbeCallback, nullptr, nullptr);
    gst_object_unref(pad);
  }

  const QString sound_font = GstMidi::SoundFont();
  if (sound_font.isEmpty()) return;
  if (!QFileInfo(sound_font).isFile()) {
    qLog(Warning) << "Sound font" << sound_font << "does not exist, using the one of the system";
    return;
  }

  g_object_set(G_OBJECT(element), "soundfont", QFile::encodeName(sound_font).constData(), nullptr);

}

// Runs in a streaming thread, before the element is started.
void ElementAddedCallback(GstBin *bin, GstBin *sub_bin, GstElement *element, gpointer data) {

  Q_UNUSED(bin)
  Q_UNUSED(sub_bin)

  GstElementFactory *factory = gst_element_get_factory(element);
  if (!factory) return;

  const gchar *name = gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(factory));
  if (g_strcmp0(name, kParser) == 0) {
    SetupParser(element, static_cast<qint64>(GPOINTER_TO_INT(data)));
  }
  else if (g_strcmp0(name, kSynthesizer) == 0) {
    SetupSynthesizer(element);
  }

}

}  // namespace

void GstMidi::SetSoundFont(const QString &filename) {

  QMutexLocker l(&mutex_sound_font_);
  sound_font_ = filename;

}

QString GstMidi::SoundFont() {

  QMutexLocker l(&mutex_sound_font_);
  return sound_font_;

}

void GstMidi::Connect(GstElement *pipeline, const qint64 max_length_sec) {

  CHECKED_GCONNECT(G_OBJECT(pipeline), "deep-element-added", &ElementAddedCallback, GINT_TO_POINTER(static_cast<gint>(max_length_sec)));

}

bool GstMidi::IsMissingPluginMessage(GstMessage *message) {

  const GstStructure *structure = gst_message_get_structure(message);
  if (!structure || !gst_structure_has_name(structure, "missing-plugin")) return false;

  const GValue *detail = gst_structure_get_value(structure, "detail");
  if (!detail || !GST_VALUE_HOLDS_CAPS(detail)) return false;

  const GstCaps *caps = gst_value_get_caps(detail);
  if (!caps || gst_caps_get_size(caps) == 0) return false;

  const gchar *name = gst_structure_get_name(gst_caps_get_structure(caps, 0));
  return g_strcmp0(name, "audio/midi") == 0 || g_strcmp0(name, "audio/x-midi-event") == 0;

}

QString GstMidi::MissingPluginText() {

  for (const char *name : { kParser, kSynthesizer }) {
    GstElementFactory *factory = gst_element_factory_find(name);
    if (!factory) {
      return QCoreApplication::translate("GstMidi", "MIDI files can't be played, because the GStreamer plugins for MIDI and FluidSynth are not installed. They are part of the \"bad\" plugins of GStreamer.");
    }
    gst_object_unref(factory);
  }

  return QCoreApplication::translate("GstMidi", "MIDI files can't be played without a sound font, which has the sounds of the instruments. Install a sound font, or select an SF2 or SF3 file in the settings under \"Backend\".");

}
