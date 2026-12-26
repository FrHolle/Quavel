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

#include <QBuffer>
#include <QByteArray>
#include <QImage>
#include <QImageReader>
#include <QMovie>
#include <QSize>

#include "utilities/imageutils.h"
#include "animatedcover.h"

AnimatedCover::AnimatedCover(QObject *parent)
    : QObject(parent),
      buffer_(nullptr),
      movie_(nullptr),
      paused_(false) {}

AnimatedCover::~AnimatedCover() {

  // The movie reads from the buffer, so it is deleted first.
  delete movie_;
  delete buffer_;

}

bool AnimatedCover::IsAnimated(const QByteArray &image_data) {
  return ImageUtils::IsAnimatedImage(image_data);
}

bool AnimatedCover::IsTooLarge(const QSize size) {
  return static_cast<qint64>(size.width()) * static_cast<qint64>(size.height()) > kMaxPixels;
}

bool AnimatedCover::SetImageData(const QByteArray &image_data) {

  Clear();

  if (!IsAnimated(image_data)) return false;

  buffer_ = new QBuffer(this);
  buffer_->setData(image_data);
  if (!buffer_->open(QIODevice::ReadOnly)) {
    Clear();
    return false;
  }

  // The size is read from the header, so a large animation is not decoded at all. Some formats only know it after decoding, see MovieFrameChanged().
  const QSize size = QImageReader(buffer_).size();
  if ((size.isValid() && IsTooLarge(size)) || !buffer_->seek(0)) {
    Clear();
    return false;
  }

  movie_ = new QMovie(buffer_, QByteArray(), this);
  if (!movie_->isValid()) {
    Clear();
    return false;
  }
  QObject::connect(movie_, &QMovie::frameChanged, this, &AnimatedCover::MovieFrameChanged);
  movie_->start();
  if (paused_) movie_->setPaused(true);

  return true;

}

void AnimatedCover::Clear() {

  // Clear can be called while the movie sends a frame, so the movie and its buffer are deleted later, in this order.
  if (movie_) {
    QObject::disconnect(movie_, nullptr, this, nullptr);
    movie_->stop();
    movie_->deleteLater();
    movie_ = nullptr;
  }
  if (buffer_) {
    buffer_->deleteLater();
    buffer_ = nullptr;
  }

}

void AnimatedCover::SetPaused(const bool paused) {

  paused_ = paused;
  if (movie_ && movie_->state() != QMovie::NotRunning) movie_->setPaused(paused);

}

void AnimatedCover::MovieFrameChanged() {

  if (!movie_) return;

  const QImage image = movie_->currentImage();
  if (image.isNull()) return;

  if (IsTooLarge(image.size())) {
    // The still cover that is already shown stays.
    Clear();
    return;
  }

  Q_EMIT FrameChanged(image);

}
