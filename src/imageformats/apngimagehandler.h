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

#ifndef APNGIMAGEHANDLER_H
#define APNGIMAGEHANDLER_H

#include <memory>

#include <QVariant>
#include <QImageIOHandler>

class QIODevice;
class QImage;

// Reads animated PNG images, the frames are decoded with the PNG reader of Qt, which only reads the still image of the file itself.
class ApngImageHandler : public QImageIOHandler {
 public:
  explicit ApngImageHandler();
  ~ApngImageHandler() override;

  bool canRead() const override;
  bool read(QImage *image) override;

  bool supportsOption(const ImageOption option) const override;
  QVariant option(const ImageOption option) const override;

  int imageCount() const override;
  int loopCount() const override;
  int nextImageDelay() const override;
  int currentImageNumber() const override;
  bool jumpToImage(const int image_number) override;

  // Whether the data is a PNG image with an animation.
  static bool CanRead(QIODevice *device);

 private:
  struct ReadState;
  bool StartReading() const;

  mutable std::unique_ptr<ReadState> read_state_;
};

#endif  // APNGIMAGEHANDLER_H
