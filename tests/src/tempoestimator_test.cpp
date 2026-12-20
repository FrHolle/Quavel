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


#include "config.h"

#include "gtest_include.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <random>

#include <QList>

#include "engine/tempoestimator.h"

namespace {

// A bass drum and a snare drum in turn, with a quiet hi-hat between the beats.
QList<float> Drums(const double bpm, const int sample_rate, const int seconds) {

  QList<float> samples(static_cast<qsizetype>(sample_rate) * seconds, 0.0F);
  std::mt19937 generator(1);
  const auto noise = [&generator]() { return static_cast<double>(generator()) / static_cast<double>(std::mt19937::max()) * 2.0 - 1.0; };
  const double half_beat = 60.0 / bpm / 2.0 * sample_rate;
  const int length = sample_rate / 5;

  for (int hit = 0; static_cast<qsizetype>(hit * half_beat) < samples.size(); ++hit) {
    const qsizetype begin = static_cast<qsizetype>(hit * half_beat);
    for (int i = 0; i < length && begin + i < samples.size(); ++i) {
      const double time = static_cast<double>(i) / sample_rate;
      double value = noise() * std::exp(-time * 90.0) * 0.1;
      if (hit % 4 == 0) value += std::sin(2.0 * std::numbers::pi * 55.0 * time) * std::exp(-time * 20.0) * 0.6;
      if (hit % 4 == 2) value += noise() * std::exp(-time * 25.0) * 0.3;
      samples[begin + i] += static_cast<float>(value);
    }
  }

  return samples;

}

std::optional<TempoEstimate> Estimate(const QList<float> &samples, const int sample_rate) {

  TempoEstimator estimator(sample_rate);
  estimator.AddSamples(samples.constData(), samples.size());
  return estimator.Estimate();

}

// Half and double the tempo are right too, they can't be told apart.
void ExpectTempo(const std::optional<TempoEstimate> &estimate, const double bpm) {

  ASSERT_TRUE(estimate.has_value());
  const double difference = std::min({ std::abs(estimate->bpm - bpm), std::abs(estimate->bpm * 2.0 - bpm), std::abs(estimate->bpm / 2.0 - bpm) });
  EXPECT_LT(difference, 0.5) << "estimated " << estimate->bpm << " instead of " << bpm;
  EXPECT_GE(estimate->confidence, TempoEstimator::kReliableConfidence);
  EXPECT_LE(estimate->confidence, 1.0);

}

class TempoEstimatorDrumsTest : public ::testing::TestWithParam<double> {};

TEST_P(TempoEstimatorDrumsTest, FindsTempo) {

  ExpectTempo(Estimate(Drums(GetParam(), 44100, 30), 44100), GetParam());

}

INSTANTIATE_TEST_SUITE_P(Tempos, TempoEstimatorDrumsTest, ::testing::Values(65.0, 87.5, 100.0, 120.0, 128.0, 140.0, 174.0, 200.0));

class TempoEstimatorSampleRateTest : public ::testing::TestWithParam<int> {};

TEST_P(TempoEstimatorSampleRateTest, FindsTempo) {

  ExpectTempo(Estimate(Drums(128.0, GetParam(), 20), GetParam()), 128.0);

}

INSTANTIATE_TEST_SUITE_P(SampleRates, TempoEstimatorSampleRateTest, ::testing::Values(8000, 11025, 22050, 48000, 96000));

TEST(TempoEstimatorTest, PartSizeDoesNotMatter) {

  const QList<float> samples = Drums(110.0, 22050, 20);
  const std::optional<TempoEstimate> whole = Estimate(samples, 22050);

  TempoEstimator estimator(22050);
  for (qsizetype pos = 0; pos < samples.size(); pos += 777) {
    estimator.AddSamples(samples.constData() + pos, std::min<qsizetype>(777, samples.size() - pos));
  }
  const std::optional<TempoEstimate> parts = estimator.Estimate();

  ASSERT_TRUE(whole.has_value());
  ASSERT_TRUE(parts.has_value());
  EXPECT_DOUBLE_EQ(whole->bpm, parts->bpm);
  EXPECT_DOUBLE_EQ(whole->confidence, parts->confidence);

}

TEST(TempoEstimatorTest, NoTempoWithoutAudio) {

  EXPECT_FALSE(TempoEstimator(44100).Estimate().has_value());

}

TEST(TempoEstimatorTest, NoTempoForSilence) {

  EXPECT_FALSE(Estimate(QList<float>(44100 * 20, 0.0F), 44100).has_value());

}

TEST(TempoEstimatorTest, NoTempoForShortAudio) {

  EXPECT_FALSE(Estimate(Drums(120.0, 44100, 5), 44100).has_value());

}

TEST(TempoEstimatorTest, NoiseIsNotReliable) {

  std::mt19937 generator(1);
  QList<float> samples(44100 * 30);
  for (float &sample : samples) sample = static_cast<float>(static_cast<double>(generator()) / static_cast<double>(std::mt19937::max()) - 0.5);

  const std::optional<TempoEstimate> estimate = Estimate(samples, 44100);
  if (estimate) {
    EXPECT_LT(estimate->confidence, TempoEstimator::kReliableConfidence);
  }

}

// Broken files can decode to samples which are not numbers, one of them must not spoil the whole song.
TEST(TempoEstimatorTest, InvalidSamplesAreIgnored) {

  QList<float> samples = Drums(120.0, 44100, 20);
  samples[1000] = std::numeric_limits<float>::quiet_NaN();
  samples[50000] = std::numeric_limits<float>::infinity();
  samples[90000] = std::numeric_limits<float>::max();
  ExpectTempo(Estimate(samples, 44100), 120.0);

}

TEST(TempoEstimatorTest, InvalidSampleRateDoesNotCrash) {

  const QList<float> samples = Drums(120.0, 8000, 20);
  Estimate(samples, 0);
  Estimate(samples, -1);
  Estimate(samples, std::numeric_limits<int>::max());

}

}  // namespace
