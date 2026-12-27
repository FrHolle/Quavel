/*
   Strawberry Music Player
   This file was part of Clementine.
   Copyright 2004, Melchior FRANZ <mfranz@kde.org>
   Copyright 2009-2010, David Sansome <davidsansome@gmail.com>
   Copyright 2014, Krzysztof Sobiecki <sobkas@gmail.com>
   Copyright 2014, John Maguire <john.maguire@gmail.com>
   Copyright 2015, Mark Furneaux <mark@furneaux.ca>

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

#ifndef SONOGRAMANALYZER_H
#define SONOGRAMANALYZER_H

#include <cstddef>
#include <deque>
#include <vector>

#include <QPixmap>
#include <QColor>
#include <QPainter>

#include "analyzerbase.h"

class SonogramAnalyzer : public AnalyzerBase {
  Q_OBJECT

 public:
  Q_INVOKABLE explicit SonogramAnalyzer(QWidget *parent);

  static const char *kName;

  // The band of the spectrum at a position from 0.0 at the bottom to 1.0 at the top.
  // The scale is close to linear for low tones and logarithmic above, so the whole spectrum fits in every height and the bass keeps enough room.
  static double BandAtPosition(const double position, const int bands);
  // The strongest value of the bands shown in a row, counted from the bottom. Between two bands the value is interpolated.
  static float RowValue(const std::vector<float> &spectrum, const int row, const int rows);
  // The level from 0.0, which isn't visible, to 1.0 for a value of the spectrum, linear in decibels.
  static double Level(const float value);
  // The color of a level, it starts with the window color and its contrast to it only gets stronger.
  static QColor LevelColor(const double level, const QColor &window_color);

 protected:
  void resizeEvent(QResizeEvent *e) override;
  void paletteChange() override;
  void analyze(QPainter &p, const Scope &s, const bool new_frame) override;
  void transform(Scope &scope) override;
  void demo(QPainter &p) override;

 private:
  // The bands shown in a row, the value is interpolated between left and right.
  struct RowBands {
    int left = 0;
    int right = 0;
    float fraction = 0.0F;
    int first = 0;
    int last = 0;
  };
  struct Column {
    std::vector<float> spectrum;
    QColor mood;  // Invalid while the classic colors are used.
  };

  static RowBands BandsOfRow(const int row, const int rows, const int bands);
  static float RowValue(const std::vector<float> &spectrum, const RowBands &row_bands);

  // Adapts the canvas to the size of the analyzer and keeps the columns.
  void FitCanvas();
  // Draws the newest columns at the right edge of the canvas.
  void DrawColumns(const size_t count);
  void DrawCanvas(QPainter &p);

 private:
  QPixmap canvas_;  // Can be wider than the analyzer, the newest column is at the right.
  std::deque<Column> columns_;  // The columns on the canvas, to draw them again in another height.
  std::vector<float> window_;  // The window function the samples are multiplied with.
  int stale_frames_ = 0;  // Frames in a row without new samples.
  QColor built_mood_;  // Invalid while the classic colors are used.
};

#endif  // SONOGRAMANALYZER_H
