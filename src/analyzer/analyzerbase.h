/*
   Strawberry Music Player
   This file was part of Amarok.
   Copyright 2003-2004, Max Howell <max.howell@methylblue.com>
   Copyright 2009-2012, David Sansome <me@davidsansome.com>
   Copyright 2010, 2012, 2014, John Maguire <john.maguire@gmail.com>
   Copyright 2017, Santiago Gil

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

#ifndef ANALYZERBASE_H
#define ANALYZERBASE_H

#include "config.h"

#ifdef __FreeBSD__
#  include <sys/types.h>
#endif

#include <vector>

#include <QWidget>
#include <QList>
#include <QColor>
#include <QPixmap>
#include <QBasicTimer>
#include <QString>
#include <QPainter>
#include <QColor>
#include <QPixmap>
#include <QRectF>
#include <QSize>

#include "includes/shared_ptr.h"
#include "analyzer/fht.h"
#include "engine/enginebase.h"

class QHideEvent;
class QShowEvent;
class QPaintEvent;
class QTimerEvent;
class QEvent;

class AnalyzerBase : public QWidget {
  Q_OBJECT

 public:
  ~AnalyzerBase() override;

  int timeout() const { return timeout_; }

  void set_engine(SharedPtr<EngineBase> engine) { engine_ = engine; }

  void ChangeTimeout(const int timeout);

  // Colors of the current song's moodbar, one per time slice.
  // When enabled and not empty, analyzers that support it take their color from the moodbar at the playback position.
  void SetMoodColors(const QList<QColor> &colors, const bool enabled);

  virtual void framerateChanged() {}
  virtual void paletteChange() {}

 protected:
  using Scope = std::vector<float>;
  explicit AnalyzerBase(QWidget *parent, const uint scope_size = 7);

  void hideEvent(QHideEvent *e) override;
  void showEvent(QShowEvent *e) override;
  void paintEvent(QPaintEvent *e) override;
  void timerEvent(QTimerEvent *e) override;
  void changeEvent(QEvent *e) override;

  virtual void transform(Scope &scope) = 0;
  virtual void analyze(QPainter &p, const Scope &s, const bool new_frame) = 0;
  virtual void demo(QPainter &p);

  bool MoodColorsActive() const { return mood_enabled_ && !mood_colors_.isEmpty(); }
  // The moodbar color at the current playback position, smoothed over time so the color fades instead of jumping.
  QColor CurrentMoodColor();
  // Follows the moodbar color into built, which is invalid while the classic colors are used.
  // Returns true when built changed noticeably, so the analyzer rebuilds what depends on the color.
  bool FollowMoodColor(QColor &built);
  // Draws a layer of bars on a transparent background with a soft glow around them.
  static void DrawLayerWithBloom(QPainter &p, const QPixmap &layer);
  // Returns a pixmap with the size in device independent pixels and the device pixel ratio of the widget, so what's drawn on it is sharp on high DPI screens.
  QPixmap CreatePixmap(const QSize &size);
  QPixmap CreatePixmap(const int pixmap_width, const int pixmap_height) { return CreatePixmap(QSize(pixmap_width, pixmap_height)); }

  // The source rectangle of QPainter::drawPixmap() is in the pixels of the pixmap, not in device independent pixels, so it's scaled with the device pixel ratio of the pixmap.
  // A width or height of 0 or below means the rest of the pixmap, like for QPainter::drawPixmap(), and is kept.
  static QRectF PixmapRect(const QPixmap &pixmap, const qreal source_x, const qreal source_y, const qreal source_width, const qreal source_height);

  // Draw the outline of a rectangle and a horizontal line with the same pixels as QPainter::drawRect() and QPainter::drawLine() with a pen of width 1 without scaling, from x to x + outline_width and from y to y + outline_height.
  // A pen is centered on the edges of the pixels on high DPI screens, so it covers half of two pixels, the rectangles which are filled cover the pixels exactly.
  static void DrawPixelOutline(QPainter &p, const int x, const int y, const int outline_width, const int outline_height, const QColor &color);
  static void DrawPixelLine(QPainter &p, const int x1, const int x2, const int y, const QColor &color);

  void interpolate(const Scope &in_scope, Scope &out_scope);

 protected:
  QBasicTimer timer_;
  FHT *fht_;
  SharedPtr<EngineBase> engine_;
  Scope lastscope_;
  Scope paused_scope_;

  QList<QColor> mood_colors_;
  bool mood_enabled_;
  QColor mood_color_;

  bool new_frame_;
  bool is_playing_;
  int timeout_;

 private:
  // The device pixel ratio of the pixmaps, they're made again when the widget gets another one, like when the window is moved to a screen with another scale factor.
  qreal pixmap_device_pixel_ratio_;
};

#endif  // ANALYZERBASE_H
