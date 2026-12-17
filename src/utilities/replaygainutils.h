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

#ifndef REPLAYGAINUTILS_H
#define REPLAYGAINUTILS_H

#include <algorithm>
#include <cmath>
#include <optional>

#include <QString>

namespace Utilities {

// ReplayGain 2.0 normalizes to -18 LUFS, which is the same loudness as the 89 dB SPL of ReplayGain 1.0, the R128 gain of Opus (RFC 7845) normalizes to -23 LUFS.
constexpr double kReplayGainReferenceLUFS = -18.0;
constexpr double kR128ReferenceLUFS = -23.0;
constexpr double kReplayGainReferenceDB = 89.0;

// Parses a ReplayGain value like "-7.03 dB", "+1.2 dB" or "-18.00 LUFS", the unit is optional.
inline std::optional<double> ParseReplayGainValue(const QString &text) {

  QString number = text.trimmed();
  for (const QLatin1String unit : { QLatin1String("dB"), QLatin1String("LUFS"), QLatin1String("LU") }) {
    if (number.endsWith(unit, Qt::CaseInsensitive)) {
      number.chop(unit.size());
      break;
    }
  }
  bool ok = false;
  const double value = number.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
  if (!ok || !std::isfinite(value)) return std::nullopt;

  return value;

}

// Converts a ReplayGain value to R128_TRACK_GAIN or R128_ALBUM_GAIN of Opus, a Q7.8 fixed-point number in dB relative to -23 LUFS.
// The reference is the value of REPLAYGAIN_REFERENCE_LOUDNESS, "89.0 dB" or "-18.00 LUFS" when it's missing or not valid.
inline std::optional<int> ReplayGainToR128Gain(const QString &gain, const QString &reference = QString()) {

  const std::optional<double> gain_db = ParseReplayGainValue(gain);
  if (!gain_db) return std::nullopt;

  double reference_lufs = kReplayGainReferenceLUFS;
  if (const std::optional<double> reference_value = ParseReplayGainValue(reference)) {
    // The reference is either in LUFS, which is negative, or in dB SPL.
    if (*reference_value < 0.0) reference_lufs = *reference_value;
    else if (*reference_value > 0.0) reference_lufs = kReplayGainReferenceLUFS + *reference_value - kReplayGainReferenceDB;
  }

  const double r128_gain = std::round((*gain_db + kR128ReferenceLUFS - reference_lufs) * 256.0);

  return static_cast<int>(std::clamp(r128_gain, -32768.0, 32767.0));

}

// Returns the value of R128_TRACK_GAIN or R128_ALBUM_GAIN, or std::nullopt when it's not valid, RFC 7845 only allows integers from -32768 to 32767.
inline std::optional<int> ParseR128Gain(const QString &text) {

  bool ok = false;
  const int value = text.trimmed().toInt(&ok);
  if (!ok || value < -32768 || value > 32767) return std::nullopt;

  return value;

}

// Converts R128_TRACK_GAIN or R128_ALBUM_GAIN to ReplayGain in dB.
constexpr double R128GainToReplayGain(const int r128_gain) {
  return static_cast<double>(r128_gain) / 256.0 + kReplayGainReferenceLUFS - kR128ReferenceLUFS;
}

}  // namespace Utilities

#endif  // REPLAYGAINUTILS_H
