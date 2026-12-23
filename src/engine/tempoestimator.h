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

#ifndef TEMPOESTIMATOR_H
#define TEMPOESTIMATOR_H

#include <optional>

#include <QtGlobal>
#include <QList>

#include "analyzer/fht.h"

struct TempoEstimate {
  // Beats per minute. Half or double the tempo can't be told apart reliably, so this is only a suggestion.
  double bpm = 0.0;
  // From 0 to 1, how regular the beats are.
  double confidence = 0.0;
};

// Estimates the tempo of a song from its decoded audio.
// Note onsets are found by comparing the spectrum every 10 ms with the one before, the tempo is the distance at which the onsets repeat.
class TempoEstimator {
 public:
  explicit TempoEstimator(const int sample_rate);

  static constexpr double kMinBpm = 50.0;
  static constexpr double kMaxBpm = 210.0;
  // Estimates below this are often wrong.
  static constexpr double kReliableConfidence = 0.2;

  // Adds mono samples from -1 to 1, the audio can be added in parts of any size.
  void AddSamples(const float *samples, const qsizetype count);

  // Returns std::nullopt when the audio is too short or has no onsets, like silence.
  std::optional<TempoEstimate> Estimate() const;

 private:
  void AddFrame();
  QList<float> NormalizedOnsets() const;

  const int hop_size_;
  const double frames_per_second_;
  FHT fht_;
  QList<float> window_;
  QList<float> samples_;
  QList<float> frame_;
  QList<float> previous_spectrum_;
  QList<float> onsets_;
};

#endif  // TEMPOESTIMATOR_H
