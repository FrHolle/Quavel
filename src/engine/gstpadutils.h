/*
 * Strawberry Music Player
 * Copyright 2026, Jonas Kvinge <jonas@jkvinge.net>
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

#ifndef GSTPADUTILS_H
#define GSTPADUTILS_H

#include <cstring>
#include <optional>

#include <glib.h>
#include <gst/gst.h>

#include <QString>

#include "utilities/replaygainutils.h"

// Returns true when the pad has audio caps.
// Decodebin and uridecodebin can add pads for video, for example cover art, and subtitles, which should not be linked to the audio converter.
inline bool GstPadIsAudio(GstPad *pad) {

  GstCaps *caps = gst_pad_get_current_caps(pad);
  if (!caps) {
    caps = gst_pad_query_caps(pad, nullptr);
  }
  if (!caps) return false;

  bool is_audio = false;
  if (gst_caps_get_size(caps) > 0) {
    const GstStructure *structure = gst_caps_get_structure(caps, 0);
    const gchar *name = structure ? gst_structure_get_name(structure) : nullptr;
    is_audio = name && g_str_has_prefix(name, "audio/");
  }
  gst_caps_unref(caps);

  return is_audio;

}

// Unlinks the sink pad from the source pad it is linked to.
// gst_pad_unlink() takes the source pad first, and it takes a reference to the peer, since another thread can unlink it at the same time.
inline bool GstUnlinkSinkPad(GstPad *sinkpad) {

  GstPad *srcpad = gst_pad_get_peer(sinkpad);
  if (!srcpad) return false;

  const bool success = gst_pad_unlink(srcpad, sinkpad);
  gst_object_unref(srcpad);

  return success;

}

// Returns the value of R128_TRACK_GAIN or R128_ALBUM_GAIN in the tags as ReplayGain in dB.
inline std::optional<double> GstR128GainFromTags(const GstTagList *tags, const gchar *key) {

  const guint count = gst_tag_list_get_tag_size(tags, GST_TAG_EXTENDED_COMMENT);
  for (guint i = 0; i < count; ++i) {
    const gchar *comment = nullptr;
    if (!gst_tag_list_peek_string_index(tags, GST_TAG_EXTENDED_COMMENT, i, &comment) || !comment) continue;
    const gchar *separator = strchr(comment, '=');
    if (!separator) continue;
    const gsize length = static_cast<gsize>(separator - comment);
    if (length != strlen(key) || g_ascii_strncasecmp(comment, key, length) != 0) continue;
    const std::optional<int> gain = Utilities::ParseR128Gain(QString::fromUtf8(separator + 1));
    if (gain) return Utilities::R128GainToReplayGain(*gain);
  }

  return std::nullopt;

}

inline GstPadProbeReturn GstR128GainProbeCallback(GstPad *pad, GstPadProbeInfo *info, gpointer data) {

  (void)pad;
  (void)data;

  GstEvent *event = GST_PAD_PROBE_INFO_EVENT(info);
  if (!event || GST_EVENT_TYPE(event) != GST_EVENT_TAG) return GST_PAD_PROBE_OK;

  GstTagList *tags = nullptr;
  gst_event_parse_tag(event, &tags);
  if (!tags) return GST_PAD_PROBE_OK;

  const std::optional<double> track_gain = GstR128GainFromTags(tags, "R128_TRACK_GAIN");
  const std::optional<double> album_gain = GstR128GainFromTags(tags, "R128_ALBUM_GAIN");
  if (!track_gain && !album_gain) return GST_PAD_PROBE_OK;

  GstTagList *new_tags = gst_tag_list_copy(tags);
  if (track_gain) gst_tag_list_add(new_tags, GST_TAG_MERGE_REPLACE, GST_TAG_TRACK_GAIN, *track_gain, nullptr);
  if (album_gain) gst_tag_list_add(new_tags, GST_TAG_MERGE_REPLACE, GST_TAG_ALBUM_GAIN, *album_gain, nullptr);
  // The gains are relative to the default reference level.
  gst_tag_list_remove_tag(new_tags, GST_TAG_REFERENCE_LEVEL);

  GstEvent *new_event = gst_event_new_tag(new_tags);
  gst_event_set_seqnum(new_event, gst_event_get_seqnum(event));
  GST_PAD_PROBE_INFO_DATA(info) = new_event;
  gst_event_unref(event);

  return GST_PAD_PROBE_OK;

}

// Adds the R128 gain tags of Opus files as ReplayGain tags to the tag events of the pad, since rgvolume only reads those before GStreamer 1.28.
inline gulong GstAddR128GainProbe(GstPad *pad) {
  return gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, GstR128GainProbeCallback, nullptr, nullptr);
}

#endif  // GSTPADUTILS_H
