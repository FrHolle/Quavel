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

#ifndef SYNCFOLDER_H
#define SYNCFOLDER_H

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include "resume/resumerecord.h"

// The sync folder, docs/sync-format-v1.md: a folder that a sync program or a NAS share keeps
// the same on all devices. Every device writes only its own file, so the folder never has conflicting changes:
//
//   <folder>/Strawberrytag-Sync/manifest.json                     format version, encryption, public key
//   <folder>/Strawberrytag-Sync/keys/group.key.age                the key of the folder, encrypted with the passphrase (only when encrypted)
//   <folder>/Strawberrytag-Sync/devices/<device id>/resume.json   the resume positions this device changed last (resume.json.age when encrypted)
//   <folder>/Strawberrytag-Sync/devices/<device id>/<name>.json   other contents of this device, see SyncDocument
//
// Not thread affine: the sync runs it in a worker thread, one call at a time.
class SyncFolder {
 public:
  explicit SyncFolder(const QString &folder);

  static constexpr char kRootName[] = "Strawberrytag-Sync";
  static constexpr int kFormatVersion = 1;
  // Device files larger than this are refused.
  static constexpr qint64 kMaxFileSize = 8LL * 1024 * 1024;

  enum class Encryption {
    None,
    Age
  };

  struct DeviceRecords {
    QString device_id;
    QList<ResumeRecord> records;
    QString error;  // Set when the file of the device couldn't be read.
  };

  QString root() const { return root_; }

  // Whether the folder is set up, i.e. has a manifest.
  bool Exists() const;
  // Reads the manifest. Fails when it's missing, damaged or from a newer, incompatible version.
  bool Open(QString *error);
  Encryption encryption() const { return encryption_; }
  QByteArray recipient() const { return recipient_; }

  // Sets up a new sync folder. With a passphrase it's encrypted: a new key is made, identity returns it.
  bool Create(const QString &passphrase, QByteArray *identity, QString *error);
  // Decrypts the key of an encrypted folder with the passphrase.
  bool Unlock(const QString &passphrase, QByteArray *identity, QString *error) const;
  // Whether identity is the key of the folder.
  bool IsKeyOfFolder(const QByteArray &identity) const;

  // The resume positions of the other devices, identity is needed for an encrypted folder.
  QList<DeviceRecords> ReadOtherDevices(const QString &own_device_id, const QByteArray &identity) const;
  // Writes the own file, unless it already has these records. records are the records whose clock is from this device.
  // changed is set to whether the file was written.
  bool WriteOwnDevice(const QString &own_device_id, const QList<ResumeRecord> &records, const QByteArray &identity, const QString &app, bool *changed, QString *error) const;
  // Reads the resume positions of one device, for tests and for comparing.
  bool ReadDevice(const QString &device_id, const QByteArray &identity, QList<ResumeRecord> *records, QString *error) const;

  // Files of any content, name is without ".json" and ".age", for example "playlists". They are decrypted and encrypted here.
  static bool IsValidFileName(const QString &name);
  QString DeviceFile(const QString &device_id, const QString &name) const;
  bool HasDeviceFile(const QString &device_id, const QString &name) const;
  // The ids of all devices with a folder, without the own one.
  QStringList OtherDevices(const QString &own_device_id) const;
  bool ReadDeviceFile(const QString &device_id, const QString &name, const QByteArray &identity, QByteArray *data, QString *error) const;
  bool WriteOwnDeviceFile(const QString &own_device_id, const QString &name, const QByteArray &data, const QByteArray &identity, QString *error) const;

  static QByteArray EncodeRecords(const QString &device_id, const QList<ResumeRecord> &records, const QString &app);
  // Only valid records whose clock is from device_id are returned, the others are left out.
  static bool DecodeRecords(const QByteArray &data, const QString &device_id, QList<ResumeRecord> *records, QString *error);

 private:
  QString ManifestFile() const;
  QString KeyFile() const;
  static bool WriteFile(const QString &filename, const QByteArray &data, QString *error);
  static bool ReadFile(const QString &filename, QByteArray *data, QString *error);

 private:
  QString root_;
  Encryption encryption_;
  QByteArray recipient_;
};

#endif  // SYNCFOLDER_H
