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

#ifndef AVIFIMAGEHANDLER_H
#define AVIFIMAGEHANDLER_H

#include <memory>

#include <QByteArray>
#include <QVariant>
#include <QImageIOHandler>

class QIODevice;
class QImage;

// Reads AVIF images and image sequences and writes still AVIF images with libavif.
class AvifImageHandler : public QImageIOHandler {
 public:
  explicit AvifImageHandler();
  ~AvifImageHandler() override;

  bool canRead() const override;
  bool read(QImage *image) override;
  bool write(const QImage &image) override;

  bool supportsOption(const ImageOption option) const override;
  QVariant option(const ImageOption option) const override;
  void setOption(const ImageOption option, const QVariant &value) override;

  int imageCount() const override;
  int loopCount() const override;
  int nextImageDelay() const override;
  int currentImageNumber() const override;
  bool jumpToImage(const int image_number) override;

  static bool CanRead(QIODevice *device);

 private:
  struct ReadState;
  bool StartReading() const;

  int quality_;
  // The decoder is kept between the images of a sequence, each read returns the next image.
  mutable std::unique_ptr<ReadState> read_state_;
};

#endif  // AVIFIMAGEHANDLER_H
