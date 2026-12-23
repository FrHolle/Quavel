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

#include "tempoestimator.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>
#include <numeric>
#include <optional>

#include <QtGlobal>
#include <QList>

namespace {

constexpr int kFramesPerSecond = 100;
constexpr double kMinFrameSeconds = 0.02;
constexpr int kMinSampleRate = 4000;
constexpr int kMaxSampleRate = 768000;
constexpr double kMinSeconds = 10.0;
// The onsets are compared with the average around them, so loud parts don't count more than quiet ones.
constexpr double kAverageSeconds = 0.4;
constexpr double kBpmStep = 0.1;
// Multiples of the beat at which the onsets have to repeat too. Three is there for triple meters, the larger ones make the tempo exact.
constexpr int kBeatMultiples[] = { 1, 2, 3, 4, 8 };
// When half and double the tempo fit as well, the one closer to this is used.
constexpr double kPreferredBpm = 120.0;
constexpr double kPreferredOctaves = 0.9;

// The exponent for the smallest transform which is long enough for a frame.
uint FrameSizeExponent(const int sample_rate) {

  uint exponent = 4;
  while ((1 << exponent) < sample_rate * kMinFrameSeconds) ++exponent;

  return exponent;

}

}  // namespace

TempoEstimator::TempoEstimator(const int sample_rate)
    : hop_size_(std::clamp(sample_rate, kMinSampleRate, kMaxSampleRate) / kFramesPerSecond),
      frames_per_second_(static_cast<double>(std::clamp(sample_rate, kMinSampleRate, kMaxSampleRate)) / hop_size_),
      fht_(FrameSizeExponent(std::clamp(sample_rate, kMinSampleRate, kMaxSampleRate))) {

  // Hann window
  window_.reserve(fht_.size());
  for (int i = 0; i < fht_.size(); ++i) {
    window_ << static_cast<float>(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / fht_.size()));
  }
  frame_.resize(fht_.size());

}

void TempoEstimator::AddSamples(const float *samples, const qsizetype count) {

  for (qsizetype pos = 0; pos < count;) {
    const qsizetype size = std::min(count - pos, fht_.size() - samples_.size());
    std::transform(samples + pos, samples + pos + size, std::back_inserter(samples_), [](const float sample) { return std::isfinite(sample) ? std::clamp(sample, -1.0F, 1.0F) : 0.0F; });
    pos += size;
    if (samples_.size() == fht_.size()) {
      AddFrame();
      samples_.remove(0, hop_size_);
    }
  }

}

void TempoEstimator::AddFrame() {

  std::transform(samples_.cbegin(), samples_.cend(), window_.cbegin(), frame_.begin(), [](const float sample, const float window) { return sample * window; });
  fht_.power2(frame_.data());

  // Only rising levels are onsets. The logarithm makes quiet instruments count too.
  QList<float> spectrum(fht_.size() / 2);
  std::transform(frame_.cbegin(), frame_.cbegin() + spectrum.size(), spectrum.begin(), [](const float power) { return std::log1p(100.0F * std::sqrt(power / 2.0F)); });

  if (!previous_spectrum_.isEmpty()) {
    float onset = 0.0F;
    for (qsizetype i = 0; i < spectrum.size(); ++i) {
      onset += std::max(0.0F, spectrum.at(i) - previous_spectrum_.at(i));
    }
    onsets_ << onset;
  }
  previous_spectrum_ = spectrum;

}

QList<float> TempoEstimator::NormalizedOnsets() const {

  const qsizetype count = onsets_.size();
  const qsizetype radius = std::max(1, static_cast<int>(frames_per_second_ * kAverageSeconds / 2.0));

  QList<double> sums;
  sums.reserve(count + 1);
  sums << 0.0;
  for (const float onset : onsets_) sums << sums.constLast() + onset;

  QList<float> onsets;
  onsets.reserve(count);
  for (qsizetype i = 0; i < count; ++i) {
    const qsizetype begin = std::max<qsizetype>(0, i - radius);
    const qsizetype end = std::min(count, i + radius + 1);
    const double average = (sums.at(end) - sums.at(begin)) / static_cast<double>(end - begin);
    onsets << static_cast<float>(std::max(0.0, onsets_.at(i) - average));
  }

  const float mean = static_cast<float>(std::accumulate(onsets.cbegin(), onsets.cend(), 0.0) / static_cast<double>(count));
  for (float &onset : onsets) onset -= mean;

  return onsets;

}

std::optional<TempoEstimate> TempoEstimator::Estimate() const {

  if (static_cast<double>(onsets_.size()) < frames_per_second_ * kMinSeconds) return std::nullopt;

  const QList<float> onsets = NormalizedOnsets();
  const double energy = std::inner_product(onsets.cbegin(), onsets.cend(), onsets.cbegin(), 0.0);
  if (energy < 1e-6) return std::nullopt;

  // How much the onsets are like themselves some frames later, 1 is the same.
  const double max_lag = *std::max_element(std::cbegin(kBeatMultiples), std::cend(kBeatMultiples)) * 60.0 * frames_per_second_ / kMinBpm;
  const qsizetype lags = std::min(onsets.size(), static_cast<qsizetype>(max_lag) + 2);
  QList<double> correlation;
  correlation.reserve(lags);
  for (qsizetype lag = 0; lag < lags; ++lag) {
    const double sum = std::inner_product(onsets.cbegin() + lag, onsets.cend(), onsets.cbegin(), 0.0);
    // Fewer frames overlap with longer lags.
    correlation << sum / energy * static_cast<double>(onsets.size()) / static_cast<double>(onsets.size() - lag);
  }

  TempoEstimate best;
  double best_score = 0.0;
  const int steps = static_cast<int>(std::lround((kMaxBpm - kMinBpm) / kBpmStep));
  for (int step = 0; step <= steps; ++step) {
    const double bpm = kMinBpm + step * kBpmStep;
    double sum = 0.0;
    int count = 0;
    for (const int multiple : kBeatMultiples) {
      const double lag = multiple * 60.0 * frames_per_second_ / bpm;
      const qsizetype index = static_cast<qsizetype>(lag);
      if (index + 1 >= correlation.size()) continue;
      const double fraction = lag - static_cast<double>(index);
      sum += correlation.at(index) * (1.0 - fraction) + correlation.at(index + 1) * fraction;
      ++count;
    }
    if (count == 0) continue;
    const double confidence = sum / count;
    const double octaves = std::log2(bpm / kPreferredBpm) / kPreferredOctaves;
    const double score = confidence * std::exp(-0.5 * octaves * octaves);
    if (score > best_score) {
      best_score = score;
      best.bpm = bpm;
      best.confidence = std::clamp(confidence, 0.0, 1.0);
    }
  }

  if (best_score <= 0.0) return std::nullopt;

  return best;

}
