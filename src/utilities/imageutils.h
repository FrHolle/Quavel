/*
 * Strawberry Music Player
 * Copyright 2019-2026, Jonas Kvinge <jonas@jkvinge.net>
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

#ifndef IMAGEUTILS_H
#define IMAGEUTILS_H

#include <QByteArray>
#include <QByteArrayList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QImage>
#include <QPixmap>

class ImageUtils {

 public:
  // Whether a scaled image which isn't square is padded with transparency to the square size.
  enum class Padding {
    None,
    Pad,
  };

  static const QStringList &SupportedImageFormats();
  // Returns true when the image reader supports the MIME type, or the format name, like "jpeg", the case doesn't matter.
  static bool IsSupportedImageType(const QString &type);
  static QByteArray SaveImageToJpegData(const QImage &image);
  static QByteArray FileToJpegData(const QString &filename);

  // Cover image formats, by file extension: jpg, png, webp, avif and jxl.
  static QStringList CoverImageFormats();
  static bool CoverImageFormatSupported(const QString &extension);
  static QString CoverImageFormatName(const QString &extension);
  static QString CoverImageFormatMimeType(const QString &extension);
  static QString CoverImageFormatFromMimeType(const QString &mimetype);
  static QByteArray SaveImageToData(const QImage &image, const QString &extension, const int quality = -1);
  // Whether the data is an image with more than one frame, like an animated GIF, PNG, WebP, AVIF or JPEG XL.
  static bool IsAnimatedImage(const QByteArray &data);
  // The cover image format of animated data, empty for a still image.
  // Animated covers are kept in their format, converting them would keep only the first frame.
  static QString AnimatedCoverImageFormat(const QByteArray &data);
  // Saves a downloaded cover, data is the downloaded data image was loaded from.
  // Animated covers are written unchanged, also when the filename has the extension of another format, covers are loaded by their contents.
  // Still images are saved in the format, without a format it's chosen by the file extension.
  // An existing file is only replaced when the cover was written.
  static bool SaveDownloadedCover(const QByteArray &data, const QImage &image, const QString &filename, const char *format);
  // Whether the data is animated in a format MP4 files have no type for, these covers are converted to a still JPEG image there.
  static bool AnimationLostInMP4(const QByteArray &data);
  static QImage ScaleImage(const QImage &image, const QSize desired_size, const qreal device_pixel_ratio, const Padding padding);
  static QImage GenerateNoCoverImage(const QSize size, const qreal device_pixel_ratio);

 private:
  static const QStringList &SupportedImageMimeTypes();
};

#endif  // IMAGEUTILS_H
