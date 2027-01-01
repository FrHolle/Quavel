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

#ifndef SYNCDOCUMENT_H
#define SYNCDOCUMENT_H

#include <QtGlobal>
#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include "syncfolder.h"

// The device files of all contents except the resume positions have the same head (docs/sync-format-v1.md, "Further device files"):
// format, version, min_reader_version, device, app and seq. What else is in the object belongs to the content.
class SyncDocument {
 public:
  SyncDocument() : version(1), min_reader_version(1), seq(0) {}

  QString name;    // File name without ".json", for example "titles-0".
  QString format;  // For example "strawberrytag-sync-titles".
  int version;
  int min_reader_version;
  qint64 seq;           // Made by SyncState::ReserveSeq(), goes up with every change.
  QJsonObject content;  // Without the head.

  QByteArray Encode(const QString &device_id, const QString &app) const;

  enum class DecodeResult {
    Success,
    Damaged,
    OtherDevice,
    TooNew,  // Needs a newer version, only this file is left out.
  };
  // format and reader_version are what this version can read. name isn't set.
  static DecodeResult Decode(const QByteArray &data, const QString &device_id, const QString &format, const int reader_version, SyncDocument *document);
  static QString DecodeResultText(const DecodeResult result);

  // The same for the same content, whatever seq and app are.
  static QByteArray ContentHash(const QJsonObject &content);

  enum class WriteResult {
    Unchanged,
    Written,
    // The folder has a newer file of this device than this device made: the profile was copied to another computer, or restored from a backup.
    // Nothing was written, the device needs a new device id.
    Copied,
    Error,
  };
  // Writes the file of the own device, unless it already has this content.
  WriteResult WriteOwn(const SyncFolder &folder, const QString &own_device_id, const QByteArray &identity, const QString &app, QString *error) const;

  // What a file looked like when it was read last.
  struct FileStamp {
    FileStamp() : size(-1) {}
    qint64 size;
    QDateTime modified;
    bool operator==(const FileStamp &other) const { return size == other.size && modified == other.modified; }
  };
  using FileStamps = QHash<QString, FileStamp>;  // By "<device id>/<name>".

  struct RemoteFile;
  // Reads the files with these names of all other devices. Files with the same stamp as before are left out, stamps is updated for the files
  // that could be read. A missing file is not reported: missing never means deleted.
  static QList<RemoteFile> ReadOthers(const SyncFolder &folder, const QString &own_device_id, const QByteArray &identity, const QStringList &names, const QString &format, const int reader_version, FileStamps *stamps);
};

struct SyncDocument::RemoteFile {
  RemoteFile() : result(DecodeResult::Success) {}
  QString device_id;
  DecodeResult result;
  SyncDocument document;  // Only for Success.
  QString error;          // For everything else.
};

#endif  // SYNCDOCUMENT_H
