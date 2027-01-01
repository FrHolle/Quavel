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

#include <utility>

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QSaveFile>
#include <QSize>

#include "imageutils.h"
#include "fileutils.h"
#include "mimeutils.h"
#include "urlpolicy.h"
#include "core/logging.h"

using namespace Qt::Literals::StringLiterals;

namespace {

// The no cover image is drawn partly transparent.
constexpr qreal kNoCoverOpacity = 0.4;

}  // namespace

const QStringList &ImageUtils::SupportedImageMimeTypes() {

  static const QStringList supported_image_mimetypes = []() {
    const QList<QByteArray> imagereader_supported_mime_types = QImageReader::supportedMimeTypes();
    QStringList result;
    result.reserve(imagereader_supported_mime_types.count());
    for (const QByteArray &i : imagereader_supported_mime_types) {
      result << QString::fromUtf8(i);
    }
    return result;
  }();

  return supported_image_mimetypes;

}

const QStringList &ImageUtils::SupportedImageFormats() {

  static const QStringList supported_image_formats = []() {
    const QList<QByteArray> imagereader_supported_image_formats = QImageReader::supportedImageFormats();
    QStringList result;
    result.reserve(imagereader_supported_image_formats.count());
    for (const QByteArray &i : imagereader_supported_image_formats) {
      result << QString::fromUtf8(i);
    }
    return result;
  }();

  return supported_image_formats;

}

bool ImageUtils::IsSupportedImageType(const QString &type) {

  return SupportedImageMimeTypes().contains(type, Qt::CaseInsensitive) || SupportedImageFormats().contains(type, Qt::CaseInsensitive);

}

QByteArray ImageUtils::SaveImageToJpegData(const QImage &image) {

  if (image.isNull()) return QByteArray();

  QByteArray image_data;
  QBuffer buffer(&image_data);
  if (!buffer.open(QIODevice::WriteOnly)) return QByteArray();

  // The JPEG writer writes the data while encoding, so the start of the image can be written before it fails.
  const bool success = image.save(&buffer, "JPEG");
  buffer.close();
  if (!success) {
    qLog(Error) << "Could not save image as JPEG";
    return QByteArray();
  }

  return image_data;

}

QByteArray ImageUtils::FileToJpegData(const QString &filename) {

  if (filename.isEmpty()) return QByteArray();

  QByteArray image_data = Utilities::ReadDataFromFile(filename);
  if (Utilities::MimeTypeFromData(image_data) == u"image/jpeg"_s) {
    return image_data;
  }

  QImage image;
  if (image.loadFromData(image_data)) {
    if (!image.isNull()) {
      image_data = SaveImageToJpegData(image);
    }
  }

  return image_data;

}

namespace {

struct CoverImageFormat {
  const char *extension;
  const char *name;
  const char *mimetype;
  const char *qt_format;
};

constexpr CoverImageFormat kCoverImageFormats[] = {
  { "jpg", "JPEG", "image/jpeg", "jpeg" },
  { "png", "PNG", "image/png", "png" },
  { "webp", "WebP", "image/webp", "webp" },
  { "avif", "AVIF", "image/avif", "avif" },
  { "jxl", "JPEG XL", "image/jxl", "jxl" },
};

const CoverImageFormat *FindCoverImageFormat(const QString &extension) {

  const QString lower_extension = extension.toLower();
  if (lower_extension == "jpeg"_L1) return &kCoverImageFormats[0];
  for (const CoverImageFormat &format : kCoverImageFormats) {
    if (lower_extension == QLatin1String(format.extension)) return &format;
  }

  return nullptr;

}

}  // namespace

QStringList ImageUtils::CoverImageFormats() {

  QStringList formats;
  for (const CoverImageFormat &format : kCoverImageFormats) {
    if (CoverImageFormatSupported(QLatin1String(format.extension))) {
      formats << QLatin1String(format.extension);
    }
  }

  return formats;

}

bool ImageUtils::CoverImageFormatSupported(const QString &extension) {

  const CoverImageFormat *format = FindCoverImageFormat(extension);
  if (!format) return false;

  // Covers are both read and written, a format is only offered when Qt can do both.
  static const QList<QByteArray> writer_formats = QImageWriter::supportedImageFormats();
  static const QList<QByteArray> reader_formats = QImageReader::supportedImageFormats();

  return writer_formats.contains(format->qt_format) && reader_formats.contains(format->qt_format);

}

QString ImageUtils::CoverImageFormatName(const QString &extension) {

  const CoverImageFormat *format = FindCoverImageFormat(extension);
  return format ? QLatin1String(format->name) : extension.toUpper();

}

QString ImageUtils::CoverImageFormatMimeType(const QString &extension) {

  // GIF is not offered for saving covers, Qt can't write it, but animated GIF covers are kept.
  if (extension.compare("gif"_L1, Qt::CaseInsensitive) == 0) return u"image/gif"_s;

  const CoverImageFormat *format = FindCoverImageFormat(extension);
  return format ? QLatin1String(format->mimetype) : QString();

}

QString ImageUtils::CoverImageFormatFromMimeType(const QString &mimetype) {

  for (const CoverImageFormat &format : kCoverImageFormats) {
    if (mimetype.compare(QLatin1String(format.mimetype), Qt::CaseInsensitive) == 0) {
      return QLatin1String(format.extension);
    }
  }

  return QString();

}

QByteArray ImageUtils::SaveImageToData(const QImage &image, const QString &extension, const int quality) {

  if (image.isNull()) return QByteArray();

  const CoverImageFormat *format = FindCoverImageFormat(extension);
  if (!format || !CoverImageFormatSupported(extension)) return QByteArray();

  QByteArray image_data;
  QBuffer buffer(&image_data);
  if (!buffer.open(QIODevice::WriteOnly)) return QByteArray();
  // Formats without transparency would get a black background.
  const QImage save_image = (qstrcmp(format->qt_format, "jpeg") == 0 && image.hasAlphaChannel()) ? image.convertToFormat(QImage::Format_RGB32) : image;
  if (!save_image.save(&buffer, format->qt_format, quality)) return QByteArray();
  buffer.close();

  return image_data;

}

bool ImageUtils::IsAnimatedImage(const QByteArray &data) {

  if (data.isEmpty()) return false;

  QByteArray image_data(data);
  QBuffer buffer(&image_data);
  if (!buffer.open(QIODevice::ReadOnly)) return false;

  QImageReader reader(&buffer);
  if (!reader.canRead() || !reader.supportsAnimation()) return false;

  // Formats that support animations also report this for still images, a still image has one frame, 0 means unknown.
  return reader.imageCount() != 1;

}

QString ImageUtils::AnimatedCoverImageFormat(const QByteArray &data) {

  if (data.isEmpty()) return QString();

  QByteArray image_data(data);
  QBuffer buffer(&image_data);
  if (!buffer.open(QIODevice::ReadOnly)) return QString();

  QImageReader reader(&buffer);
  if (!reader.canRead() || !reader.supportsAnimation() || reader.imageCount() == 1) return QString();

  if (reader.format() == "gif") return u"gif"_s;
  // An animated PNG is a PNG file, programs without support for the animation show the still image.
  if (reader.format() == "apng") return u"png"_s;

  const CoverImageFormat *format = FindCoverImageFormat(QString::fromLatin1(reader.format()));
  if (!format || !CoverImageFormatSupported(QLatin1String(format->extension))) return QString();

  return QLatin1String(format->extension);

}

bool ImageUtils::SaveDownloadedCover(const QByteArray &data, const QImage &image, const QString &filename, const char *format) {

  // An animated cover which is too large to be loaded from the file is saved as a still image.
  const bool animated = data.size() <= UrlPolicy::kMaxCoverFileSize && !AnimatedCoverImageFormat(data).isEmpty();

  // QImage can only guess the format from the filename when it opens the file itself.
  if (!animated && !format) return image.save(filename);

  QSaveFile file(filename);
  if (!file.open(QIODevice::WriteOnly)) {
    qLog(Error) << "Failed to open cover file" << filename << "for writing:" << file.errorString();
    return false;
  }

  if (animated ? file.write(data) != data.size() : !image.save(&file, format)) {
    qLog(Error) << "Failed writing cover to file" << filename << file.errorString();
    return false;
  }

  if (!file.commit()) {
    qLog(Error) << "Failed writing cover to file" << filename << file.errorString();
    return false;
  }

  return true;

}

bool ImageUtils::AnimationLostInMP4(const QByteArray &data) {

  const QString animated_format = AnimatedCoverImageFormat(data);

  return !animated_format.isEmpty() && animated_format != "gif"_L1 && animated_format != "png"_L1;

}

QImage ImageUtils::ScaleImage(const QImage &image, const QSize desired_size, const qreal device_pixel_ratio, const Padding padding) {

  if (image.isNull()) return image;

  QSize scale_size(static_cast<int>(desired_size.width() * device_pixel_ratio), static_cast<int>(desired_size.height() * device_pixel_ratio));

  // Scale the image
  QImage image_scaled = image.scaled(scale_size, Qt::KeepAspectRatio, Qt::SmoothTransformation);

  // Pad the image
  if (padding == Padding::Pad && image_scaled.width() != image_scaled.height()) {
    QImage image_padded(scale_size, QImage::Format_ARGB32);
    image_padded.fill(Qt::transparent);

    QPainter p(&image_padded);
    p.drawImage((image_padded.width() - image_scaled.width()) / 2, (image_padded.height() - image_scaled.height()) / 2, image_scaled);
    p.end();

    image_scaled = image_padded;
  }

  image_scaled.setDevicePixelRatio(device_pixel_ratio);

  return image_scaled;

}

QImage ImageUtils::GenerateNoCoverImage(const QSize size, const qreal device_pixel_ratio) {

  QImage image(u":/pictures/cdcase.png"_s);
  QSize scale_size(static_cast<int>(size.width() * device_pixel_ratio), static_cast<int>(size.height() * device_pixel_ratio));

  // Get a square version of the nocover image with some transparency:
  QImage image_scaled = image.scaled(scale_size, Qt::KeepAspectRatio, Qt::SmoothTransformation);

  QImage image_square(scale_size, QImage::Format_ARGB32);
  image_square.fill(0);
  QPainter p(&image_square);
  p.setOpacity(kNoCoverOpacity);
  p.drawImage((image_square.width() - image_scaled.width()) / 2, (image_square.height() - image_scaled.height()) / 2, image_scaled);
  p.end();

  image_square.setDevicePixelRatio(device_pixel_ratio);

  return image_square;

}
