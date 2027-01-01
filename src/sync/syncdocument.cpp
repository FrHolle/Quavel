/*
 * Strawberry Music Player
 * Copyright 2027, Strawberrytag contributors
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

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>

#include "syncdocument.h"

using namespace Qt::Literals::StringLiterals;

namespace {

const QStringList &HeadFields() {
  static const QStringList fields = QStringList() << u"format"_s << u"version"_s << u"min_reader_version"_s << u"device"_s << u"app"_s << u"seq"_s;
  return fields;
}

}  // namespace

QByteArray SyncDocument::Encode(const QString &device_id, const QString &app) const {

  QJsonObject object = content;
  object["format"_L1] = format;
  object["version"_L1] = version;
  object["min_reader_version"_L1] = min_reader_version;
  object["device"_L1] = device_id;
  object["app"_L1] = app;
  object["seq"_L1] = seq;
  return QJsonDocument(object).toJson(QJsonDocument::Compact);

}

SyncDocument::DecodeResult SyncDocument::Decode(const QByteArray &data, const QString &device_id, const QString &format, const int reader_version, SyncDocument *document) {

  QJsonParseError parse_error;
  const QJsonDocument json = QJsonDocument::fromJson(data, &parse_error);
  QJsonObject object = json.object();
  if (parse_error.error != QJsonParseError::NoError || !json.isObject() || object["format"_L1].toString() != format) return DecodeResult::Damaged;
  if (object["device"_L1].toString() != device_id) return DecodeResult::OtherDevice;
  if (object["min_reader_version"_L1].toInt(1) > reader_version) return DecodeResult::TooNew;
  const qint64 seq = object["seq"_L1].toInteger(-1);
  if (seq < 0) return DecodeResult::Damaged;

  document->format = format;
  document->version = object["version"_L1].toInt(1);
  document->min_reader_version = object["min_reader_version"_L1].toInt(1);
  document->seq = seq;
  for (const QString &field : HeadFields()) object.remove(field);
  document->content = object;
  return DecodeResult::Success;

}

QString SyncDocument::DecodeResultText(const DecodeResult result) {

  switch (result) {
    case DecodeResult::Success:
      return QString();
    case DecodeResult::Damaged:
      return QCoreApplication::translate("SyncFolder", "The file of the device is damaged.");
    case DecodeResult::OtherDevice:
      return QCoreApplication::translate("SyncFolder", "The file of the device belongs to another device.");
    case DecodeResult::TooNew:
      return QCoreApplication::translate("SyncFolder", "The file of the device was written by a newer version of Quavel. Update Quavel to sync with it.");
  }
  return QString();

}

QByteArray SyncDocument::ContentHash(const QJsonObject &content) {
  // QJsonObject keeps its keys sorted, so the same content is always the same text.
  return QCryptographicHash::hash(QJsonDocument(content).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256);
}

SyncDocument::WriteResult SyncDocument::WriteOwn(const SyncFolder &folder, const QString &own_device_id, const QByteArray &identity, const QString &app, QString *error) const {

  if (folder.HasDeviceFile(own_device_id, name)) {
    QByteArray data;
    SyncDocument existing;
    // A file that can't be read is written again.
    if (folder.ReadDeviceFile(own_device_id, name, identity, &data, nullptr)) {
      const DecodeResult result = Decode(data, own_device_id, format, version, &existing);
      // Written before going back to an older version: it's kept, not replaced by less.
      if (result == DecodeResult::TooNew) {
        if (error) *error = DecodeResultText(result);
        return WriteResult::Error;
      }
      if (result == DecodeResult::Success) {
        if (existing.content == content) return WriteResult::Unchanged;
        if (existing.seq >= seq) return WriteResult::Copied;
      }
    }
  }
  return folder.WriteOwnDeviceFile(own_device_id, name, Encode(own_device_id, app), identity, error) ? WriteResult::Written : WriteResult::Error;

}

QList<SyncDocument::RemoteFile> SyncDocument::ReadOthers(const SyncFolder &folder, const QString &own_device_id, const QByteArray &identity, const QStringList &names, const QString &format, const int reader_version, FileStamps *stamps) {

  QList<RemoteFile> files;
  const QStringList device_ids = folder.OtherDevices(own_device_id);
  for (const QString &device_id : device_ids) {
    for (const QString &name : names) {
      if (!folder.HasDeviceFile(device_id, name)) continue;
      const QFileInfo info(folder.DeviceFile(device_id, name));
      FileStamp stamp;
      stamp.size = info.size();
      stamp.modified = info.lastModified();
      const QString stamp_key = device_id + u'/' + name;
      if (stamps && stamps->contains(stamp_key) && stamps->value(stamp_key) == stamp) continue;

      RemoteFile file;
      file.device_id = device_id;
      QByteArray data;
      if (folder.ReadDeviceFile(device_id, name, identity, &data, &file.error)) {
        file.result = Decode(data, device_id, format, reader_version, &file.document);
        file.error = DecodeResultText(file.result);
      }
      else {
        file.result = DecodeResult::Damaged;
      }
      file.document.name = name;
      // A file with an error is read again each time, so the error stays visible.
      if (stamps && file.result == DecodeResult::Success) stamps->insert(stamp_key, stamp);
      files << file;
    }
  }
  return files;

}
