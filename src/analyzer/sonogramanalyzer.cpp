/*
   Strawberry Music Player
   This file was part of Clementine.
   Copyright 2004, Melchior FRANZ <mfranz@kde.org>
   Copyright 2009-2010, David Sansome <davidsansome@gmail.com>
   Copyright 2010, 2014, John Maguire <john.maguire@gmail.com>
   Copyright 2014-2015, Mark Furneaux <mark@furneaux.ca>
   Copyright 2014, Krzysztof Sobiecki <sobkas@gmail.com>

   Strawberry is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   Strawberry is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with Strawberry.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include <QtGlobal>
#include <QPainter>
#include <QColor>
#include <QImage>
#include <QPixmap>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QResizeEvent>

#include "engine/enginebase.h"

#include "sonogramanalyzer.h"

namespace {

// A pure tone at full scale has this value in its band.
constexpr double kFullScale = 512.0;

// The levels shown, in decibels relative to a pure tone at full scale.
constexpr double kMinDecibels = -70.0;
constexpr double kMaxDecibels = -10.0;

// Without new samples for longer than this the sonogram stops, buffers which are only a bit late don't stop it.
constexpr int kMaxStaleMsec = 200;

// The highest frequency divided by the frequency where the scale changes from linear to logarithmic, which is 700 Hz with 44.1 kHz.
constexpr double kScaleRatio = 22050.0 / 700.0;

// The colors after the window color, ordered by their brightness, so louder is always brighter on dark and always darker on light backgrounds.
constexpr std::array<QRgb, 4> kColorsOnDark = { 0xff8b2c95, 0xffdd4a3f, 0xfffca50a, 0xfffcffa4 };
constexpr std::array<QRgb, 4> kColorsOnLight = { 0xfffcd34d, 0xfff07c1e, 0xffc02f5b, 0xff3b0f5e };

bool IsDark(const QColor &color) {
  return qGray(color.rgb()) < 128;
}

QColor BlendColors(const QColor &from, const QColor &to, const double f) {

  const auto blend = [f](const int a, const int b) { return a + static_cast<int>(std::lround((b - a) * f)); };
  return QColor(blend(from.red(), to.red()), blend(from.green(), to.green()), blend(from.blue(), to.blue()), blend(from.alpha(), to.alpha()));

}

}  // namespace

const char *SonogramAnalyzer::kName = QT_TRANSLATE_NOOP("AnalyzerContainer", "Sonogram");

SonogramAnalyzer::SonogramAnalyzer(QWidget *parent)
    : AnalyzerBase(parent, 9),
      window_(static_cast<size_t>(fht_->size())) {

  // A Hann window, without it a loud tone spreads over many bands.
  for (size_t i = 0; i < window_.size(); ++i) {
    window_[i] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i) / static_cast<double>(window_.size())));
  }

}

double SonogramAnalyzer::BandAtPosition(const double position, const int bands) {

  return static_cast<double>(bands - 1) * (std::pow(1.0 + kScaleRatio, std::clamp(position, 0.0, 1.0)) - 1.0) / kScaleRatio;

}

SonogramAnalyzer::RowBands SonogramAnalyzer::BandsOfRow(const int row, const int rows, const int bands) {

  const double center = BandAtPosition((row + 0.5) / rows, bands);
  RowBands row_bands;
  row_bands.left = std::clamp(static_cast<int>(center), 0, bands - 1);
  row_bands.right = std::min(row_bands.left + 1, bands - 1);
  row_bands.fraction = static_cast<float>(center - row_bands.left);
  row_bands.first = std::max(0, static_cast<int>(std::ceil(BandAtPosition(static_cast<double>(row) / rows, bands))));
  row_bands.last = std::min(static_cast<int>(std::floor(BandAtPosition(static_cast<double>(row + 1) / rows, bands))), bands - 1);

  return row_bands;

}

float SonogramAnalyzer::RowValue(const std::vector<float> &spectrum, const RowBands &row_bands) {

  float value = spectrum[static_cast<size_t>(row_bands.left)] * (1.0F - row_bands.fraction) + spectrum[static_cast<size_t>(row_bands.right)] * row_bands.fraction;

  // The strongest band is used instead of the average, so a single tone is as strong in a row with many bands as in a row with one.
  for (int band = row_bands.first; band <= row_bands.last; ++band) {
    value = std::max(value, spectrum[static_cast<size_t>(band)]);
  }

  return value;

}

float SonogramAnalyzer::RowValue(const std::vector<float> &spectrum, const int row, const int rows) {

  if (spectrum.empty() || rows <= 0) return 0.0F;

  return RowValue(spectrum, BandsOfRow(row, rows, static_cast<int>(spectrum.size())));

}

double SonogramAnalyzer::Level(const float value) {

  if (!(value > 0.0F)) return 0.0;

  const double decibels = 10.0 * std::log10(static_cast<double>(value) / kFullScale);
  return std::clamp((decibels - kMinDecibels) / (kMaxDecibels - kMinDecibels), 0.0, 1.0);

}

QColor SonogramAnalyzer::LevelColor(const double level, const QColor &window_color) {

  const std::array<QRgb, 4> &colors = IsDark(window_color) ? kColorsOnDark : kColorsOnLight;

  const double position = std::clamp(level, 0.0, 1.0) * static_cast<double>(colors.size());
  const size_t index = std::min(static_cast<size_t>(position), colors.size() - 1);
  const QColor from = index == 0 ? window_color : QColor::fromRgb(colors[index - 1]);

  return BlendColors(from, QColor::fromRgb(colors[index]), position - static_cast<double>(index));

}

void SonogramAnalyzer::resizeEvent(QResizeEvent *e) {

  // The canvas is fitted when it's drawn, so sizes which are only used while the layout changes don't touch it.
  QWidget::resizeEvent(e);

}

void SonogramAnalyzer::FitCanvas() {

  const qreal device_pixel_ratio = devicePixelRatioF();
  const QSize device_size = size() * device_pixel_ratio;
  const bool same_scale = canvas_.devicePixelRatio() == device_pixel_ratio;
  const bool same_height = same_scale && canvas_.height() == device_size.height();
  if (!canvas_.isNull() && same_height && canvas_.width() >= device_size.width()) return;

  // The canvas never gets narrower, so the columns come back when the analyzer is made wider again.
  const int old_width = same_scale ? canvas_.width() : qRound(canvas_.width() * device_pixel_ratio / canvas_.devicePixelRatio());
  QPixmap canvas(std::max(device_size.width(), old_width), device_size.height());
  if (canvas.isNull()) return;
  canvas.fill(palette().color(QPalette::Window));

  if (same_height && !canvas_.isNull()) {
    QPainter p(&canvas);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    // The new canvas has no device pixel ratio yet, so this copies the device pixels.
    p.drawPixmap(canvas_.rect().translated(canvas.width() - canvas_.width(), 0), canvas_, canvas_.rect());
    p.end();
    canvas.setDevicePixelRatio(device_pixel_ratio);
    canvas_ = canvas;
    return;
  }

  // The columns are drawn again from their spectrum, scaling the old picture would make them more blurred with every change of the height.
  canvas.setDevicePixelRatio(device_pixel_ratio);
  canvas_ = canvas;
  DrawColumns(columns_.size());

}

void SonogramAnalyzer::DrawColumns(const size_t count) {

  const int rows = height();
  const int column_device_width = std::max(1, qRound(canvas_.devicePixelRatio()));
  const size_t visible = std::min({ count, columns_.size(), static_cast<size_t>((canvas_.width() + column_device_width - 1) / column_device_width) });
  if (visible == 0 || rows <= 0) return;

  // The columns are drawn in an image with a pixel for each row and column, which is scaled to the device pixels when it's drawn on the canvas.
  // The image has an alpha channel, so a see-through background color stays see-through.
  const QColor window_color = palette().color(QPalette::Window);
  const bool dark = IsDark(window_color);
  QImage image(static_cast<int>(visible), rows, QImage::Format_ARGB32);
  if (image.isNull()) return;

  std::vector<RowBands> row_bands;
  size_t bands = 0;
  const size_t first_column = columns_.size() - visible;
  for (size_t i = 0; i < visible; ++i) {
    const Column &column = columns_[first_column + i];
    if (column.spectrum.size() != bands) {
      bands = column.spectrum.size();
      row_bands.clear();
      for (int row = 0; row < rows && bands > 0; ++row) {
        row_bands.push_back(BandsOfRow(row, rows, static_cast<int>(bands)));
      }
    }
    const QColor loud_mood = dark ? column.mood.lighter(170) : column.mood.darker(170);
    for (int row = 0; row < rows; ++row) {
      const double level = bands > 0 ? Level(RowValue(column.spectrum, row_bands[static_cast<size_t>(row)])) : 0.0;
      QColor c;
      if (level <= 0.0) {
        c = window_color;
      }
      else if (column.mood.isValid()) {
        // Quiet parts fade from the background into the mood color, loud parts get brighter on dark and darker on light backgrounds.
        c = level < 0.5 ? BlendColors(window_color, column.mood, level * 2.0) : BlendColors(column.mood, loud_mood, (level - 0.5) * 2.0);
      }
      else {
        c = LevelColor(level, window_color);
      }
      reinterpret_cast<QRgb*>(image.scanLine(rows - 1 - row))[i] = c.rgba();
    }
  }

  const qreal device_pixel_ratio = canvas_.devicePixelRatio();
  const qreal image_width = static_cast<qreal>(visible) * column_device_width / device_pixel_ratio;
  QPainter p(&canvas_);
  p.setCompositionMode(QPainter::CompositionMode_Source);
  p.drawImage(QRectF(static_cast<qreal>(canvas_.width()) / device_pixel_ratio - image_width, 0, image_width, rows), image);

}

void SonogramAnalyzer::DrawCanvas(QPainter &p) {

  // The newest columns are at the right edge, older ones outside of the analyzer are not shown.
  const int device_width = (size() * canvas_.devicePixelRatio()).width();
  p.drawPixmap(QPointF(0, 0), canvas_, QRectF(canvas_.width() - device_width, 0, device_width, canvas_.height()));

}

void SonogramAnalyzer::paletteChange() {
  columns_.clear();
  canvas_.fill(palette().color(QPalette::Window));
}

void SonogramAnalyzer::analyze(QPainter &p, const Scope &s, const bool new_frame) {

  FitCanvas();
  if (canvas_.isNull()) return;

  if (!new_frame || engine_->state() == EngineBase::State::Paused) {
    DrawCanvas(p);
    return;
  }

  // Without new samples the same column would be repeated and look like a smooth area.
  if (engine_->state() == EngineBase::State::Playing && !engine_->scope_updated()) {
    if (stale_frames_ * timeout() >= kMaxStaleMsec) {
      DrawCanvas(p);
      return;
    }
    ++stale_frames_;
  }
  else {
    stale_frames_ = 0;
  }

  FollowMoodColor(built_mood_);

  // The canvas is moved one pixel to the left, the pixmap has device pixels, so one pixel is the device pixel ratio.
  // Scrolling replaces the pixels instead of blending them, so a see-through background color doesn't leave the old ones behind.
  const qreal device_pixel_ratio = canvas_.devicePixelRatio();
  const int column_device_width = std::max(1, qRound(device_pixel_ratio));
  canvas_.scroll(-column_device_width, 0, canvas_.rect());

  // As many columns are kept as fit on the canvas.
  columns_.push_back({ s, built_mood_ });
  while (columns_.size() > static_cast<size_t>((canvas_.width() + column_device_width - 1) / column_device_width)) columns_.pop_front();
  DrawColumns(1);

  DrawCanvas(p);

}

void SonogramAnalyzer::transform(Scope &scope) {

  for (size_t i = 0; i < window_.size() && i < scope.size(); ++i) {
    scope[i] *= window_[i];
  }

  // The window halves the amplitude of a tone, so its power is multiplied by 4.
  fht_->power2(scope.data());
  fht_->scale(scope.data(), 4.0F / 256.0F);
  scope.resize(static_cast<size_t>(fht_->size() / 2));

}

void SonogramAnalyzer::demo(QPainter &p) {
  analyze(p, Scope(static_cast<size_t>(fht_->size()), 0), new_frame_);
}
