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

#ifndef ANIMATEDCOVER_H
#define ANIMATEDCOVER_H

#include <QObject>
#include <QByteArray>
#include <QImage>
#include <QSize>

class QBuffer;
class QMovie;

// Plays an animated cover (GIF, PNG, WebP, AVIF or JPEG XL) and sends each frame, a still cover is ignored.
class AnimatedCover : public QObject {
  Q_OBJECT

 public:
  explicit AnimatedCover(QObject *parent = nullptr);
  ~AnimatedCover() override;

  // Larger animations are not played, each frame is decoded and scaled while the player runs.
  static constexpr qint64 kMaxPixels = 2048LL * 2048LL;

  static bool IsAnimated(const QByteArray &image_data);

  // Starts playing the image data if it is animated, returns whether it plays.
  bool SetImageData(const QByteArray &image_data);
  void Clear();
  void SetPaused(const bool paused);

  bool is_playing() const { return movie_ != nullptr; }

 Q_SIGNALS:
  void FrameChanged(const QImage &image);

 private Q_SLOTS:
  void MovieFrameChanged();

 private:
  static bool IsTooLarge(const QSize size);

 private:
  QBuffer *buffer_;
  QMovie *movie_;
  bool paused_;
};

#endif  // ANIMATEDCOVER_H
