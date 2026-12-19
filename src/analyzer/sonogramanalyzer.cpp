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

#include <QtGlobal>
#include <QPainter>
#include <QColor>
#include <QImage>
#include <QRectF>
#include <QResizeEvent>

#include "engine/enginebase.h"

#include "sonogramanalyzer.h"

const char *SonogramAnalyzer::kName = QT_TRANSLATE_NOOP("AnalyzerContainer", "Sonogram");

SonogramAnalyzer::SonogramAnalyzer(QWidget *parent)
    : AnalyzerBase(parent, 9) {}

void SonogramAnalyzer::resizeEvent(QResizeEvent *e) {

  Q_UNUSED(e)

  canvas_ = CreatePixmap(size());
  canvas_.fill(palette().color(QPalette::Window));

}

void SonogramAnalyzer::paletteChange() {
  canvas_.fill(palette().color(QPalette::Window));
}

void SonogramAnalyzer::analyze(QPainter &p, const Scope &s, const bool new_frame) {

  if (!new_frame || engine_->state() == EngineBase::State::Paused) {
    p.drawPixmap(0, 0, canvas_);
    return;
  }

  FollowMoodColor(built_mood_);

  // The canvas is moved one pixel to the left, the pixmap has device pixels, so one pixel is the device pixel ratio.
  // Scrolling replaces the pixels instead of blending them, so a see-through background color doesn't leave the old ones behind.
  const qreal device_pixel_ratio = canvas_.devicePixelRatio();
  const int column_device_width = std::max(1, qRound(device_pixel_ratio));
  canvas_.scroll(-column_device_width, 0, canvas_.rect());

  // The new column is drawn in an image with a pixel for each row, which is scaled to the device pixels when it's drawn on the canvas.
  // The image has an alpha channel, so a see-through background color stays see-through.
  const QColor window_color = palette().color(QPalette::Window);
  QImage column(1, height(), QImage::Format_ARGB32);
  column.fill(window_color);

  Scope::const_iterator it = s.begin(), end = s.end();

  for (int y = height() - 1; y > 0; --y) {
    QColor c;
    if (built_mood_.isValid()) {
      // Quiet parts fade from the background into the mood color, loud parts glow from it towards white.
      if (it >= end || *it < .005) {
        c = window_color;
      }
      else {
        const double level = *it < .05 ? static_cast<double>(*it) / .05 * 0.5 : 0.5 + 0.5 * qMin(1.0, static_cast<double>(*it));
        const QColor from = level < 0.5 ? window_color : built_mood_;
        const QColor to = level < 0.5 ? built_mood_ : built_mood_.lighter(170);
        const double f = level < 0.5 ? level * 2.0 : (level - 0.5) * 2.0;
        c = QColor(from.red() + static_cast<int>((to.red() - from.red()) * f), from.green() + static_cast<int>((to.green() - from.green()) * f), from.blue() + static_cast<int>((to.blue() - from.blue()) * f), from.alpha() + static_cast<int>((to.alpha() - from.alpha()) * f));
      }
    }
    else if (it >= end || *it < .005) {
      c = window_color;
    }
    else if (*it < .05) {
      c.setHsv(95, 255, 255 - static_cast<int>(*it * 4000.0));
    }
    else if (*it < 1.0) {
      c.setHsv(95 - static_cast<int>(*it * 90.0), 255, 255);
    }
    else {
      c = Qt::red;
    }

    reinterpret_cast<QRgb*>(column.scanLine(y))[0] = c.rgba();

    if (it < end) ++it;
  }

  QPainter canvas_painter(&canvas_);
  canvas_painter.setCompositionMode(QPainter::CompositionMode_Source);
  const qreal column_width = static_cast<qreal>(column_device_width) / device_pixel_ratio;
  canvas_painter.drawImage(QRectF(width() - column_width, 0, column_width, height()), column);
  canvas_painter.end();

  p.drawPixmap(0, 0, canvas_);

}

void SonogramAnalyzer::transform(Scope &scope) {

  fht_->power2(scope.data());
  fht_->scale(scope.data(), 1.0 / 256);
  scope.resize(static_cast<size_t>(fht_->size() / 2));

}

void SonogramAnalyzer::demo(QPainter &p) {
  analyze(p, Scope(static_cast<size_t>(fht_->size()), 0), new_frame_);
}
