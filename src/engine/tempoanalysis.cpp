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

#include "tempoanalysis.h"

#include <algorithm>
#include <atomic>
#include <optional>

#include <glib.h>
#include <glib-object.h>
#include <gst/gst.h>
#include <gst/app/gstappsink.h>

#include <QByteArray>
#include <QString>

#include "core/logging.h"
#include "core/signalchecker.h"
#include "gstpadutils.h"
#include "gstmidi.h"
#include "gstthreadtaskpool.h"

namespace {

constexpr int kSampleRate = 44100;
constexpr qint64 kMaxSamples = 10LL * 60 * kSampleRate;
constexpr gint64 kTimeoutUsec = 60 * G_USEC_PER_SEC;
constexpr GstClockTime kPollTime = 100 * GST_MSECOND;

void NewPadCallback(GstElement *element, GstPad *pad, gpointer data) {

  Q_UNUSED(element)

  // Only link the audio, not pads for video or subtitles.
  if (!GstPadIsAudio(pad)) return;

  GstPad *const audiopad = gst_element_get_static_pad(GST_ELEMENT(data), "sink");
  if (!audiopad) return;
  // Only the first audio stream is used.
  if (!GST_PAD_IS_LINKED(audiopad)) {
    gst_pad_link(pad, audiopad);
  }
  gst_object_unref(audiopad);

}

GstElement *CreateElement(const char *factory_name, GstElement *bin) {

  GstElement *element = gst_element_factory_make(factory_name, nullptr);
  if (element) {
    gst_bin_add(GST_BIN(bin), element);
  }
  else {
    qLog(Warning) << "Unable to create gstreamer element" << factory_name;
  }
  return element;

}

// Returns true when there was an error, like for a file which is not audio.
bool HasError(GstBus *bus, const QString &filename) {

  GstMessage *message = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR);
  if (!message) return false;

  GError *error = nullptr;
  gst_message_parse_error(message, &error, nullptr);
  if (error) {
    qLog(Debug) << "Error processing" << filename << ":" << QString::fromUtf8(error->message);
    g_error_free(error);
  }
  gst_message_unref(message);
  return true;

}

}  // namespace

TempoAnalysis::Result TempoAnalysis::Compute(const QString &filename, const std::atomic<bool> &cancelled) {

  Result result;
  if (cancelled) {
    result.status = Status::Cancelled;
    return result;
  }

  GstElement *pipeline = gst_pipeline_new("tempo-pipeline");
  if (!pipeline) return result;
  GstMidi::Connect(pipeline);

  GstElement *src = CreateElement("filesrc", pipeline);
  GstElement *decode = CreateElement("decodebin", pipeline);
  GstElement *convert = CreateElement("audioconvert", pipeline);
  GstElement *resample = CreateElement("audioresample", pipeline);
  GstElement *sink = CreateElement("appsink", pipeline);
  if (!src || !decode || !convert || !resample || !sink) {
    gst_object_unref(pipeline);
    return result;
  }

  GstCaps *caps = gst_caps_new_simple("audio/x-raw", "format", G_TYPE_STRING, G_BYTE_ORDER == G_LITTLE_ENDIAN ? "F32LE" : "F32BE", "layout", G_TYPE_STRING, "interleaved", "channels", G_TYPE_INT, 1, "rate", G_TYPE_INT, kSampleRate, nullptr);
  // The buffers are limited, so decoding waits for the estimation.
  g_object_set(G_OBJECT(sink), "caps", caps, "sync", FALSE, "max-buffers", 16, nullptr);
  gst_caps_unref(caps);
  g_object_set(G_OBJECT(src), "location", filename.toUtf8().constData(), nullptr);

  if (!gst_element_link(src, decode) || !gst_element_link_many(convert, resample, sink, nullptr)) {
    qLog(Error) << "Failed to link the elements to estimate the tempo";
    gst_object_unref(pipeline);
    return result;
  }
  CHECKED_GCONNECT(decode, "pad-added", &NewPadCallback, convert);

  GstBus *bus = gst_pipeline_get_bus(GST_PIPELINE(pipeline));
  gst_bus_set_sync_handler(bus, GstBackgroundTaskPoolBusSyncHandler, nullptr, nullptr);

  gst_element_set_state(pipeline, GST_STATE_PLAYING);

  TempoEstimator estimator(kSampleRate);
  qint64 samples = 0;
  bool finished = false;
  gint64 last_progress = g_get_monotonic_time();
  while (!finished) {
    if (cancelled) {
      result.status = Status::Cancelled;
      break;
    }
    GstSample *sample = gst_app_sink_try_pull_sample(GST_APP_SINK(sink), kPollTime);
    if (!sample) {
      if (HasError(bus, filename)) break;
      if (gst_app_sink_is_eos(GST_APP_SINK(sink))) {
        finished = true;
      }
      else if (g_get_monotonic_time() - last_progress > kTimeoutUsec) {
        qLog(Error) << "Timed out estimating the tempo of" << filename;
        break;
      }
      continue;
    }
    last_progress = g_get_monotonic_time();
    GstBuffer *buffer = gst_sample_get_buffer(sample);
    GstMapInfo map;
    if (buffer && gst_buffer_map(buffer, &map, GST_MAP_READ)) {
      const qint64 count = std::min(static_cast<qint64>(map.size / sizeof(float)), kMaxSamples - samples);
      estimator.AddSamples(reinterpret_cast<const float*>(map.data), static_cast<qsizetype>(count));
      samples += count;
      gst_buffer_unmap(buffer, &map);
    }
    gst_sample_unref(sample);
    if (samples >= kMaxSamples) finished = true;
  }

  // Waits for the streaming threads.
  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_object_unref(bus);
  gst_object_unref(pipeline);

  if (finished && samples > 0) {
    const std::optional<TempoEstimate> estimate = estimator.Estimate();
    result.status = estimate ? Status::Success : Status::NoTempo;
    if (estimate) result.estimate = *estimate;
  }

  return result;

}
