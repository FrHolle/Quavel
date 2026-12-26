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

#include "config.h"

#include "gtest_include.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QColor>

#include "analyzer/sonogramanalyzer.h"

namespace {

constexpr int kBands = 256;

class TestSonogramAnalyzer : public SonogramAnalyzer {
 public:
  TestSonogramAnalyzer() : SonogramAnalyzer(nullptr) {}

  // Returns the spectrum of a pure tone, the frequency is in bands.
  std::vector<float> ToneSpectrum(const double band, const double decibels) {

    std::vector<float> scope(static_cast<size_t>(kBands) * 2);
    const double amplitude = std::pow(10.0, decibels / 20.0);
    for (size_t i = 0; i < scope.size(); ++i) {
      scope[i] = static_cast<float>(amplitude * std::sin(2.0 * M_PI * band * static_cast<double>(i) / static_cast<double>(scope.size()) + 0.3));
    }
    transform(scope);

    return scope;

  }
};

double Luminance(const QColor &color) {

  const auto linear = [](const double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
  return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());

}

}  // namespace

TEST(SonogramAnalyzerTest, ScaleGoesFromLowestToHighestBand) {

  EXPECT_DOUBLE_EQ(0.0, SonogramAnalyzer::BandAtPosition(0.0, kBands));
  EXPECT_DOUBLE_EQ(kBands - 1, SonogramAnalyzer::BandAtPosition(1.0, kBands));

  double previous = 0.0;
  for (int i = 1; i <= 100; ++i) {
    const double band = SonogramAnalyzer::BandAtPosition(i / 100.0, kBands);
    EXPECT_GT(band, previous);
    previous = band;
  }

}

// Every tone is visible in every height with its full level, before, the high tones were missing when the analyzer was low.
TEST(SonogramAnalyzerTest, EveryBandIsShownInEveryHeight) {

  for (const int rows : { 1, 20, 36, 100, 257, 600 }) {
    for (int band = 0; band < kBands; ++band) {
      std::vector<float> spectrum(kBands, 0.0F);
      spectrum[static_cast<size_t>(band)] = 1.0F;
      float strongest = 0.0F;
      for (int row = 0; row < rows; ++row) {
        strongest = std::max(strongest, SonogramAnalyzer::RowValue(spectrum, row, rows));
      }
      EXPECT_GT(strongest, 0.9F) << "Band " << band << " with " << rows << " rows";
    }
  }

}

TEST(SonogramAnalyzerTest, RowValueWithoutSpectrumIsZero) {

  EXPECT_EQ(0.0F, SonogramAnalyzer::RowValue(std::vector<float>(), 0, 10));
  EXPECT_EQ(0.0F, SonogramAnalyzer::RowValue(std::vector<float>(kBands, 1.0F), 0, 0));

}

TEST(SonogramAnalyzerTest, LevelIsLinearInDecibels) {

  TestSonogramAnalyzer analyzer;
  for (const double decibels : { -60.0, -40.0, -20.0 }) {
    const std::vector<float> spectrum = analyzer.ToneSpectrum(20.0, decibels);
    ASSERT_EQ(static_cast<size_t>(kBands), spectrum.size());
    EXPECT_NEAR((decibels + 70.0) / 60.0, SonogramAnalyzer::Level(spectrum[20]), 0.01);
  }

  EXPECT_EQ(0.0, SonogramAnalyzer::Level(0.0F));
  EXPECT_EQ(1.0, SonogramAnalyzer::Level(1000.0F));

}

// A loud tone between two bands spread over the whole spectrum without the window function.
TEST(SonogramAnalyzerTest, ToneStaysInItsBands) {

  TestSonogramAnalyzer analyzer;
  const std::vector<float> spectrum = analyzer.ToneSpectrum(60.5, -10.0);
  int visible_bands = 0;
  for (const float value : spectrum) {
    if (SonogramAnalyzer::Level(value) > 0.0) ++visible_bands;
  }
  EXPECT_GT(visible_bands, 0);
  EXPECT_LE(visible_bands, 16);

}

// Louder is always brighter on dark and always darker on light backgrounds, without a jump.
TEST(SonogramAnalyzerTest, ColorsChangeSteadilyWithLevel) {

  for (const QColor &window_color : { QColor(0, 0, 0), QColor(0x31, 0x36, 0x3b), QColor(0x50, 0x50, 0x50), QColor(0xef, 0xf0, 0xf1), QColor(255, 255, 255) }) {
    EXPECT_EQ(window_color.rgb(), SonogramAnalyzer::LevelColor(0.0, window_color).rgb());
    const bool dark = window_color.lightness() < 128;
    QColor previous = window_color;
    for (int i = 1; i <= 200; ++i) {
      const QColor color = SonogramAnalyzer::LevelColor(i / 200.0, window_color);
      const double difference = Luminance(color) - Luminance(previous);
      EXPECT_GE(dark ? difference : -difference, -0.002) << window_color.name().toStdString() << " level " << i;
      EXPECT_LT(std::abs(difference), 0.05) << window_color.name().toStdString() << " level " << i;
      previous = color;
    }
  }

}

// A see-through background fades in.
TEST(SonogramAnalyzerTest, ColorsFadeFromTransparentBackground) {

  const QColor window_color(0, 0, 0, 0);
  EXPECT_EQ(0, SonogramAnalyzer::LevelColor(0.0, window_color).alpha());
  EXPECT_GT(SonogramAnalyzer::LevelColor(0.1, window_color).alpha(), 0);
  EXPECT_EQ(255, SonogramAnalyzer::LevelColor(0.25, window_color).alpha());

}
