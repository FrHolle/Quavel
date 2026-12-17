/*
 * Strawberry Music Player
 * Copyright 2024-2026, Jonas Kvinge <jonas@jkvinge.net>
 *
 * Strawberry is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Strawberry is distributed in the hope that it wiLL be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Strawberry.  If not, see <http://www.gnu.org/licenses/>.
 *
 */


#ifndef TRANSCODERSETTINGS_H
#define TRANSCODERSETTINGS_H

namespace TranscoderSettings {

constexpr char kSettingsGroup[] = "Transcoder";
constexpr char kDefaultLastOutputFormat[] = "audio/x-vorbis";

namespace LameMP3Settings {
constexpr char kTarget[] = "target";
constexpr char kQuality[] = "quality";
constexpr char kBitrate[] = "bitrate";
constexpr char kCbr[] = "cbr";
constexpr char kEncodingEngineQuality[] = "encoding-engine-quality";
constexpr char kMono[] = "mono";
// The values of the lamemp3enc target property.
constexpr int kTargetQuality = 0;
constexpr int kTargetBitrate = 1;
// VBR with quality 2 (LAME -V2, about 190 kbps) is the default for new settings, settings saved before keep their target.
constexpr float kDefaultQuality = 2.0F;
constexpr int kDefaultBitrate = 320;
// The value of the lamemp3enc encoding-engine-quality property for high.
constexpr int kDefaultEncodingEngineQuality = 2;
}  // namespace LameMP3Settings

namespace FaacSettings {
constexpr char kRateControl[] = "rate-control";
constexpr char kBitrate[] = "bitrate";
// The values of the faac rate-control property, the bitrate is only used with ABR, and the quality only with VBR.
constexpr int kRateControlVBR = 1;
constexpr int kRateControlABR = 2;
constexpr int kDefaultBitrate = 320000;
}  // namespace FaacSettings

namespace OpusSettings {
constexpr char kBitrate[] = "bitrate";
constexpr char kBitrateType[] = "bitrate-type";
// The values of the opusenc bitrate-type property.
constexpr int kBitrateTypeCBR = 0;
constexpr int kBitrateTypeVBR = 1;
constexpr int kBitrateTypeConstrainedVBR = 2;
// Opus is made for VBR, at 128 kbps stereo music is transparent for nearly all listeners.
constexpr int kDefaultBitrate = 128000;
constexpr int kDefaultBitrateType = kBitrateTypeVBR;
}  // namespace OpusSettings

namespace VorbisSettings {
constexpr char kQuality[] = "quality";
// Quality 6 is about 192 kbps.
constexpr double kDefaultQuality = 0.6;
}  // namespace VorbisSettings

}  // namespace TranscoderSettings

#endif  // TRANSCODERSETTINGS_H
