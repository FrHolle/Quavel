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

#include <algorithm>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include "syncfolder.h"
#include "syncage.h"
#include "synchlc.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr char kManifestFormat[] = "strawberrytag-sync";
constexpr char kResumeFormat[] = "strawberrytag-sync-resume";
constexpr char kEncryptionNone[] = "none";
constexpr char kEncryptionAge[] = "age";
constexpr int kMaxWorkLength = 4096;

const QString kResumeName = u"resume"_s;

QString Tr(const char *text) {
  return QCoreApplication::translate("SyncFolder", text);
}

bool ByWork(const ResumeRecord &a, const ResumeRecord &b) {
  return a.work < b.work;
}

}  // namespace

SyncFolder::SyncFolder(const QString &folder)
    : root_(QDir(folder).filePath(QLatin1String(kRootName))),
      encryption_(Encryption::None) {}

QString SyncFolder::ManifestFile() const {
  return root_ + u"/manifest.json"_s;
}

QString SyncFolder::KeyFile() const {
  return root_ + u"/keys/group.key.age"_s;
}

bool SyncFolder::IsValidFileName(const QString &name) {
  static const QRegularExpression valid_name(QRegularExpression::anchoredPattern(u"[a-z0-9]+(-[a-z0-9]+)*"_s));
  return name.length() <= 64 && valid_name.match(name).hasMatch();
}

QString SyncFolder::DeviceFile(const QString &device_id, const QString &name) const {
  return root_ + u"/devices/"_s + device_id + u'/' + name + (encryption_ == Encryption::Age ? u".json.age"_s : u".json"_s);
}

bool SyncFolder::HasDeviceFile(const QString &device_id, const QString &name) const {
  return QFileInfo::exists(DeviceFile(device_id, name));
}

bool SyncFolder::Exists() const {
  return QFileInfo::exists(ManifestFile());
}

bool SyncFolder::WriteFile(const QString &filename, const QByteArray &data, QString *error) {

  if (!QDir().mkpath(QFileInfo(filename).absolutePath())) {
    if (error) *error = Tr("Could not create the folder %1.").arg(QFileInfo(filename).absolutePath());
    return false;
  }
  // QSaveFile follows links. One that came with the sync would replace a file outside of the folder.
  if (QFileInfo(filename).isSymLink() && !QFile::remove(filename)) {
    if (error) *error = Tr("Could not write %1: %2").arg(filename, u"link"_s);
    return false;
  }
  QSaveFile file(filename);
  if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
    if (error) *error = Tr("Could not write %1: %2").arg(filename, file.errorString());
    return false;
  }
  return true;

}

bool SyncFolder::ReadFile(const QString &filename, QByteArray *data, QString *error) {

  QFile file(filename);
  // Opening a pipe would wait forever.
  const QFileInfo info(filename);
  if (info.exists() && !info.isFile()) {
    if (error) *error = Tr("The file of the device is damaged.");
    return false;
  }
  if (!file.open(QIODevice::ReadOnly)) {
    if (error) *error = Tr("Could not read %1: %2").arg(filename, file.errorString());
    return false;
  }
  if (file.size() > kMaxFileSize) {
    if (error) *error = Tr("%1 is too large.").arg(filename);
    return false;
  }
  *data = file.read(kMaxFileSize + 1);
  if (data->size() > kMaxFileSize) {
    if (error) *error = Tr("%1 is too large.").arg(filename);
    return false;
  }
  return true;

}

bool SyncFolder::Open(QString *error) {

  QByteArray data;
  if (!ReadFile(ManifestFile(), &data, error)) return false;
  QJsonParseError parse_error;
  const QJsonDocument document = QJsonDocument::fromJson(data, &parse_error);
  const QJsonObject manifest = document.object();
  if (parse_error.error != QJsonParseError::NoError || !document.isObject() || manifest["format"_L1].toString() != QLatin1String(kManifestFormat)) {
    if (error) *error = Tr("The sync folder is damaged: %1 is not a Quavel sync manifest.").arg(ManifestFile());
    return false;
  }
  if (manifest["min_reader_version"_L1].toInt(1) > kFormatVersion) {
    if (error) *error = Tr("The sync folder was set up by a newer version of Quavel. Update Quavel to sync with it.");
    return false;
  }

  const QString encryption = manifest["encryption"_L1].toString();
  if (encryption == QLatin1String(kEncryptionNone)) {
    encryption_ = Encryption::None;
    recipient_.clear();
  }
  else if (encryption == QLatin1String(kEncryptionAge)) {
    encryption_ = Encryption::Age;
    recipient_ = SyncAge::DecodeRecipient(manifest["recipient"_L1].toString());
    if (recipient_.isEmpty()) {
      if (error) *error = Tr("The sync folder is damaged: the public key in %1 is invalid.").arg(ManifestFile());
      return false;
    }
  }
  else {
    if (error) *error = Tr("The sync folder uses an unknown encryption.");
    return false;
  }
  return true;

}

bool SyncFolder::Create(const QString &passphrase, QByteArray *identity, QString *error) {

  if (Exists()) {
    if (error) *error = Tr("The folder is already set up for syncing.");
    return false;
  }

  QJsonObject manifest;
  manifest["format"_L1] = QLatin1String(kManifestFormat);
  manifest["version"_L1] = kFormatVersion;
  manifest["min_reader_version"_L1] = kFormatVersion;
  manifest["created"_L1] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);

  if (passphrase.isEmpty()) {
    manifest["encryption"_L1] = QLatin1String(kEncryptionNone);
    encryption_ = Encryption::None;
    recipient_.clear();
    if (identity) identity->clear();
  }
  else {
    const QByteArray new_identity = SyncAge::NewIdentity();
    const QByteArray new_recipient = SyncAge::RecipientOf(new_identity);
    // The key file is an age identity file, so the age tool can decrypt the device files with it.
    const QByteArray key_text = "# Strawberrytag sync key\n" + SyncAge::EncodeIdentity(new_identity).toLatin1() + '\n';
    const QByteArray key_file = SyncAge::EncryptWithPassphrase(key_text, passphrase);
    if (new_identity.isEmpty() || new_recipient.isEmpty() || key_file.isEmpty()) {
      if (error) *error = Tr("Could not create the key.");
      return false;
    }
    if (!WriteFile(KeyFile(), key_file, error)) return false;
    manifest["encryption"_L1] = QLatin1String(kEncryptionAge);
    manifest["recipient"_L1] = SyncAge::EncodeRecipient(new_recipient);
    encryption_ = Encryption::Age;
    recipient_ = new_recipient;
    if (identity) *identity = new_identity;
  }

  return WriteFile(ManifestFile(), QJsonDocument(manifest).toJson(QJsonDocument::Indented), error);

}

bool SyncFolder::Unlock(const QString &passphrase, QByteArray *identity, QString *error) const {

  QByteArray key_file;
  if (!ReadFile(KeyFile(), &key_file, error)) return false;
  QByteArray key_text;
  if (!SyncAge::DecryptWithPassphrase(key_file, passphrase, &key_text, error)) return false;

  for (const QByteArray &line : key_text.split('\n')) {
    if (line.startsWith("AGE-SECRET-KEY-1")) {
      const QByteArray decoded = SyncAge::DecodeIdentity(QString::fromLatin1(line));
      if (IsKeyOfFolder(decoded)) {
        *identity = decoded;
        return true;
      }
    }
  }
  if (error) *error = Tr("The key of the sync folder doesn't match its public key.");
  return false;

}

bool SyncFolder::IsKeyOfFolder(const QByteArray &identity) const {
  return encryption_ == Encryption::Age && !identity.isEmpty() && SyncAge::RecipientOf(identity) == recipient_;
}

QByteArray SyncFolder::EncodeRecords(const QString &device_id, const QList<ResumeRecord> &records, const QString &app) {

  QList<ResumeRecord> sorted = records;
  std::sort(sorted.begin(), sorted.end(), ByWork);
  QJsonArray array;
  for (const ResumeRecord &record : std::as_const(sorted)) array.append(record.ToJson());

  QJsonObject object;
  object["format"_L1] = QLatin1String(kResumeFormat);
  object["version"_L1] = kFormatVersion;
  object["device"_L1] = device_id;
  object["app"_L1] = app;
  object["records"_L1] = array;
  return QJsonDocument(object).toJson(QJsonDocument::Compact);

}

bool SyncFolder::DecodeRecords(const QByteArray &data, const QString &device_id, QList<ResumeRecord> *records, QString *error) {

  QJsonParseError parse_error;
  const QJsonDocument document = QJsonDocument::fromJson(data, &parse_error);
  const QJsonObject object = document.object();
  if (parse_error.error != QJsonParseError::NoError || !document.isObject() || object["format"_L1].toString() != QLatin1String(kResumeFormat)) {
    if (error) *error = Tr("The file of the device is damaged.");
    return false;
  }
  if (object["device"_L1].toString() != device_id) {
    if (error) *error = Tr("The file of the device belongs to another device.");
    return false;
  }

  records->clear();
  const QJsonArray array = object["records"_L1].toArray();
  for (const QJsonValue &value : array) {
    const ResumeRecord record = ResumeRecord::FromJson(value.toObject());
    if (!record.is_valid() || record.work.length() > kMaxWorkLength || record.track.length() > kMaxWorkLength || record.work_alt.length() > kMaxWorkLength || record.track_alt.length() > kMaxWorkLength) continue;
    const SyncTimestamp t = SyncTimestamp::FromString(record.t);
    // A device writes only the records it changed itself.
    if (!t.is_valid() || t.device() != device_id) continue;
    *records << record;
  }
  return true;

}

QStringList SyncFolder::OtherDevices(const QString &own_device_id) const {

  QStringList device_ids;
  const QStringList names = QDir(root_ + u"/devices"_s).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
  for (const QString &name : names) {
    // Only folders named like a device id, not the copies a sync client makes of a conflict.
    if (name != own_device_id && SyncClock::IsValidDeviceId(name)) device_ids << name;
  }
  return device_ids;

}

bool SyncFolder::ReadDeviceFile(const QString &device_id, const QString &name, const QByteArray &identity, QByteArray *data, QString *error) const {

  if (!ReadFile(DeviceFile(device_id, name), data, error)) return false;
  if (encryption_ == Encryption::Age) {
    QByteArray plaintext;
    if (!SyncAge::DecryptWithProof(*data, identity, &plaintext, error)) return false;
    *data = plaintext;
  }
  return true;

}

bool SyncFolder::WriteOwnDeviceFile(const QString &own_device_id, const QString &name, const QByteArray &data, const QByteArray &identity, QString *error) const {

  if (!SyncClock::IsValidDeviceId(own_device_id) || !IsValidFileName(name)) {
    if (error) *error = Tr("The device id is invalid.");
    return false;
  }
  // Only encrypt to the public key of the own key, also when the manifest has another one.
  if (encryption_ == Encryption::Age && !IsKeyOfFolder(identity)) {
    if (error) *error = Tr("The key of this device doesn't belong to the sync folder. Enter the passphrase again.");
    return false;
  }

  QByteArray file_data = data;
  if (encryption_ == Encryption::Age) {
    // IsKeyOfFolder was checked above, so this is the public key of the folder.
    file_data = SyncAge::EncryptWithProof(data, identity);
    if (file_data.isEmpty()) {
      if (error) *error = Tr("Could not encrypt the resume positions.");
      return false;
    }
  }
  // The other devices would refuse it.
  if (file_data.size() > kMaxFileSize) {
    if (error) *error = Tr("%1 is too large.").arg(DeviceFile(own_device_id, name));
    return false;
  }
  return WriteFile(DeviceFile(own_device_id, name), file_data, error);

}

bool SyncFolder::ReadDevice(const QString &device_id, const QByteArray &identity, QList<ResumeRecord> *records, QString *error) const {

  QByteArray data;
  return ReadDeviceFile(device_id, kResumeName, identity, &data, error) && DecodeRecords(data, device_id, records, error);

}

QList<SyncFolder::DeviceRecords> SyncFolder::ReadOtherDevices(const QString &own_device_id, const QByteArray &identity) const {

  QList<DeviceRecords> result;
  const QStringList device_ids = OtherDevices(own_device_id);
  for (const QString &device_id : device_ids) {
    if (!HasDeviceFile(device_id, kResumeName)) continue;
    DeviceRecords device;
    device.device_id = device_id;
    ReadDevice(device_id, identity, &device.records, &device.error);
    result << device;
  }
  return result;

}

bool SyncFolder::WriteOwnDevice(const QString &own_device_id, const QList<ResumeRecord> &records, const QByteArray &identity, const QString &app, bool *changed, QString *error) const {

  if (changed) *changed = false;

  QList<ResumeRecord> own;
  for (const ResumeRecord &record : records) {
    if (SyncTimestamp::FromString(record.t).device() == own_device_id) own << record;
  }
  std::sort(own.begin(), own.end(), ByWork);

  // Unchanged: don't write, so the sync clients don't upload the file again. With the wrong key, writing below fails with the reason.
  if (SyncClock::IsValidDeviceId(own_device_id) && (encryption_ != Encryption::Age || IsKeyOfFolder(identity)) && HasDeviceFile(own_device_id, kResumeName)) {
    QList<ResumeRecord> existing;
    if (ReadDevice(own_device_id, identity, &existing, nullptr)) {
      std::sort(existing.begin(), existing.end(), ByWork);
      if (existing == own) return true;
    }
  }

  if (!WriteOwnDeviceFile(own_device_id, kResumeName, EncodeRecords(own_device_id, own, app), identity, error)) return false;
  if (changed) *changed = true;
  return true;

}
