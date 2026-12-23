/*
 * Strawberry Music Player
 * Copyright 2018-2026, Jonas Kvinge <jonas@jkvinge.net>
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

#include "config.h"

#include <cmath>

#include <QObject>
#include <QByteArray>
#include <QString>
#include <QIODevice>
#include <QFile>
#include <QBuffer>
#include <QImage>
#include <QMimeDatabase>

#include "core/logging.h"
#include "utilities/imageutils.h"
#include "taggerbase.h"

using namespace Qt::Literals::StringLiterals;

TaggerBase::TaggerBase() = default;
TaggerBase::~TaggerBase() = default;

float TaggerBase::ConvertPOPMRating(const int POPM_rating) {

  if (POPM_rating < 0x01) return 0.0F;
  if (POPM_rating < 0x40) return 0.20F;
  if (POPM_rating < 0x80) return 0.40F;
  if (POPM_rating < 0xC0) return 0.60F;
  if (POPM_rating < 0xFC) return 0.80F;

  return 1.0F;

}

int TaggerBase::ConvertToPOPMRating(const float rating) {

  // Convert to whole stars, half stars are rounded down.
  // A small tolerance is added before rounding down, since ratings computed with floats can be slightly lower, like 0.59999996 for 3 stars, which would otherwise be one star less.
  const int stars = static_cast<int>(std::floor((rating * 5.0F) + 0.01F));

  if (stars <= 0) return 0x00;
  if (stars == 1) return 0x01;
  if (stars == 2) return 0x40;
  if (stars == 3) return 0x80;
  if (stars == 4) return 0xC0;

  return 0xFF;

}

TaggerResult TaggerBase::LoadAlbumCoverTagData(const QString &song_filename, const SaveTagCoverData &save_tag_cover_data, AlbumCoverTagData &cover) {

  // Empty cover data means the embedded cover is removed, so a cover that can't be loaded is an error, not empty data, otherwise the existing embedded cover is removed.
  cover = AlbumCoverTagData();

  const QString &cover_filename = save_tag_cover_data.cover_filename;
  QByteArray cover_data = save_tag_cover_data.cover_data;
  QString cover_mimetype = save_tag_cover_data.cover_mimetype;

  if (cover_data.isEmpty() && !cover_filename.isEmpty()) {
    qLog(Debug) << "Loading cover from" << cover_filename << "for" << song_filename;
    QFile file(cover_filename);
    if (!file.open(QIODevice::ReadOnly)) {
      qLog(Error) << "Failed to open file" << cover_filename << "for reading:" << file.errorString();
      return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Could not open cover %1: %2").arg(cover_filename, file.errorString()));
    }
    cover_data = file.readAll();
    file.close();
    if (cover_data.isEmpty()) {
      qLog(Error) << "Cover" << cover_filename << "is empty";
      return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Cover %1 is empty").arg(cover_filename));
    }
  }

  if (!cover_data.isEmpty()) {
    if (cover_mimetype.isEmpty()) {
      cover_mimetype = QMimeDatabase().mimeTypeForData(cover_data).name();
    }
    QString target_format = save_tag_cover_data.cover_format.toLower();
    if (target_format == "jpeg"_L1) target_format = u"jpg"_s;
    if (!target_format.isEmpty() && !ImageUtils::CoverImageFormatSupported(target_format)) {
      qLog(Warning) << "Cover image format" << target_format << "is not supported, using JPEG";
      target_format.clear();
    }
    // An animated cover is kept in its format, converting it would keep only the first frame, the same as a file set as cover is shown unchanged.
    const QString animated_format = ImageUtils::AnimatedCoverImageFormat(cover_data);
    if (!animated_format.isEmpty()) {
      qLog(Debug) << "Using animated cover from" << animated_format << "data for" << song_filename;
      cover = AlbumCoverTagData(cover_data, ImageUtils::CoverImageFormatMimeType(animated_format));
      return TaggerResult::ErrorCode::Success;
    }
    // Data in the target format is used as it is, without a target format JPEG and PNG data is, but only when it can be decoded as that format, since the mimetype can be wrong and the data can be corrupt.
    const QString data_format = ImageUtils::CoverImageFormatFromMimeType(cover_mimetype);
    const bool keep_data = !data_format.isEmpty() && ((target_format.isEmpty() || target_format == "jpg"_L1) ? (data_format == "jpg"_L1 || data_format == "png"_L1) : data_format == target_format);
    QImage cover_image;
    if (keep_data) {
      if (cover_image.loadFromData(cover_data, data_format.toLatin1().constData())) {
        qLog(Debug) << "Using cover from" << data_format << "data for" << song_filename;
        cover = AlbumCoverTagData(cover_data, ImageUtils::CoverImageFormatMimeType(data_format));
        return TaggerResult::ErrorCode::Success;
      }
      qLog(Warning) << "Cover data for" << song_filename << "is not valid" << data_format << "data";
    }
    // Convert the image to the target format.
    if (target_format.isEmpty()) target_format = u"jpg"_s;
    const QString target_name = ImageUtils::CoverImageFormatName(target_format);
    qLog(Debug) << "Converting cover to" << target_name << "data for" << song_filename;
    if (!cover_image.loadFromData(cover_data)) {
      qLog(Error) << "Failed to load image from cover data for" << song_filename;
      return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Could not load cover image"));
    }
    const QByteArray converted_data = ImageUtils::SaveImageToData(cover_image, target_format, save_tag_cover_data.cover_quality);
    if (converted_data.isEmpty()) {
      qLog(Error) << "Failed to convert cover to" << target_name << "for" << song_filename;
      return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Could not convert cover image to %1").arg(target_name));
    }
    cover = AlbumCoverTagData(converted_data, ImageUtils::CoverImageFormatMimeType(target_format));
  }

  return TaggerResult::ErrorCode::Success;

}
