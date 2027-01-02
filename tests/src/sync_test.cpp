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

#include "gtest_include.h"

#include <algorithm>

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QMap>
#include <QString>
#include <QTemporaryDir>

#ifdef Q_OS_UNIX
#  include <sys/stat.h>
#endif

#include "resume/resumerecord.h"
#include "resume/resumestore.h"
#include "sync/synchlc.h"
#include "sync/syncage.h"
#include "sync/syncfolder.h"
#include "sync/resumesync.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=returning-void-expression

namespace {

const QString kDeviceA = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
const QString kDeviceB = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;

QByteArray Pattern(const int size) {
  QByteArray data(size, '\0');
  for (int i = 0; i < size; ++i) data[i] = static_cast<char>((i * 7) & 0xff);
  return data;
}

ResumeRecord Record(const QString &work, const qint64 pos_ms, const SyncTimestamp &t) {
  ResumeRecord record;
  record.work = work;
  record.kind = QLatin1String(ResumeRecord::kKindAudiobook);
  record.track = u"meta:a|b|1|1|c|100"_s;
  record.pos_ms = pos_ms;
  record.track_dur_ms = 600000;
  record.state = QLatin1String(ResumeRecord::kStateInProgress);
  record.t = t.ToString();
  return record;
}

// Vectors made by an independent implementation (Python, cryptography package): tests/data/sync/age-vectors.txt.
QMap<QString, QStringList> ReadVectors() {
  QMap<QString, QStringList> vectors;
  QFile file(u":/sync/age-vectors.txt"_s);
  if (!file.open(QIODevice::ReadOnly)) return vectors;
  const QList<QByteArray> lines = file.readAll().split('\n');
  for (const QByteArray &line : lines) {
    const QStringList parts = QString::fromLatin1(line).split(u' ');
    if (parts.size() >= 2) vectors.insert(parts.first() + (parts.size() == 3 ? u' ' + parts[1] : QString()), parts.mid(1));
  }
  return vectors;
}

}  // namespace

TEST(SyncTimestampTest, ParsesAndFormats) {

  const SyncTimestamp t = SyncTimestamp::FromString(u"1765530843123-0003-"_s + kDeviceA);
  ASSERT_TRUE(t.is_valid());
  EXPECT_EQ(1765530843123, t.ms());
  EXPECT_EQ(3, t.counter());
  EXPECT_EQ(kDeviceA, t.device());
  EXPECT_EQ(u"1765530843123-0003-"_s + kDeviceA, t.ToString());

  // The local clock of ResumeStore writes the same format, also with more than 4 counter digits.
  EXPECT_TRUE(SyncTimestamp::FromString(u"0000000000001-12345-"_s + kDeviceA).is_valid());

  EXPECT_FALSE(SyncTimestamp::FromString(u"1765530843123-0003-local"_s).is_valid());
  EXPECT_FALSE(SyncTimestamp::FromString(u"1765530843123-03-"_s + kDeviceA).is_valid());
  EXPECT_FALSE(SyncTimestamp::FromString(u"abc-0003-"_s + kDeviceA).is_valid());
  EXPECT_FALSE(SyncTimestamp::FromString(QString()).is_valid());

}

TEST(SyncTimestampTest, ComparesFieldByField) {

  // Numerically, not as text: 999 < 1000.
  EXPECT_LT(SyncTimestamp(999, 0, kDeviceB), SyncTimestamp(1000, 0, kDeviceA));
  EXPECT_LT(SyncTimestamp(1000, 9, kDeviceB), SyncTimestamp(1000, 10, kDeviceA));
  EXPECT_LT(SyncTimestamp(1000, 1, kDeviceA), SyncTimestamp(1000, 1, kDeviceB));
  EXPECT_EQ(SyncTimestamp(1000, 1, kDeviceA), SyncTimestamp(1000, 1, kDeviceA));
  EXPECT_LT(SyncTimestamp(), SyncTimestamp(1, 0, kDeviceA));

  // The same order as ResumeRecord::CompareClock(), which ResumeStore uses for last writer wins.
  const QString a = SyncTimestamp(999, 5, kDeviceB).ToString();
  const QString b = SyncTimestamp(1000, 0, kDeviceA).ToString();
  EXPECT_LT(ResumeRecord::CompareClock(a, b), 0);
  EXPECT_GT(ResumeRecord::CompareClock(SyncTimestamp(1000, 1, kDeviceB).ToString(), SyncTimestamp(1000, 1, kDeviceA).ToString()), 0);

}

TEST(SyncClockTest, IsMonotonicAndObserves) {

  qint64 wall = 1000000;
  SyncClock clock(kDeviceA, [&wall]() { return wall; });

  const SyncTimestamp t1 = clock.Now();
  const SyncTimestamp t2 = clock.Now();
  EXPECT_LT(t1, t2);
  EXPECT_EQ(t1.ms(), t2.ms());
  EXPECT_EQ(1, t2.counter());

  // The wall clock goes back: the clock doesn't.
  wall = 500000;
  EXPECT_LT(t2, clock.Now());

  // A timestamp of another device a bit ahead moves the clock past it.
  const SyncTimestamp remote(wall + 60000, 7, kDeviceB);
  EXPECT_TRUE(clock.Observe(remote));
  const SyncTimestamp t3 = clock.Now();
  EXPECT_GT(t3, remote);
  EXPECT_EQ(kDeviceA, t3.device());

  // More than a day ahead: not taken over.
  const SyncTimestamp far(wall + SyncClock::kMaxDriftMs + 1000, 0, kDeviceB);
  EXPECT_FALSE(clock.Observe(far));
  EXPECT_LT(clock.Now(), far);

}

TEST(SyncClockTest, MakesDeviceIds) {

  const QString id = SyncClock::NewDeviceId();
  EXPECT_TRUE(SyncClock::IsValidDeviceId(id));
  EXPECT_NE(id, SyncClock::NewDeviceId());
  EXPECT_TRUE(SyncClock::IsValidDeviceId(ResumeStore::NewDeviceId()));
  EXPECT_FALSE(SyncClock::IsValidDeviceId(u"local"_s));
  EXPECT_FALSE(SyncClock::IsValidDeviceId(u"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"_s));

}

TEST(SyncAgeTest, EncodesKeysLikeTheAgeTool) {

  const QMap<QString, QStringList> vectors = ReadVectors();
  ASSERT_TRUE(vectors.contains(u"IDENTITY"_s));

  QByteArray identity;
  for (int i = 1; i <= 32; ++i) identity.append(static_cast<char>(i));
  EXPECT_EQ(vectors[u"IDENTITY"_s].first(), SyncAge::EncodeIdentity(identity));
  EXPECT_EQ(vectors[u"RECIPIENT"_s].first(), SyncAge::EncodeRecipient(SyncAge::RecipientOf(identity)));
  EXPECT_EQ(identity, SyncAge::DecodeIdentity(vectors[u"IDENTITY"_s].first()));
  EXPECT_EQ(identity, SyncAge::DecodeIdentity(vectors[u"IDENTITY"_s].first().toLower()));

  // A changed character fails the checksum, mixed case is refused.
  QString broken = vectors[u"RECIPIENT"_s].first();
  broken[10] = broken[10] == u'q' ? u'p' : u'q';
  EXPECT_TRUE(SyncAge::DecodeRecipient(broken).isEmpty());
  QString mixed = vectors[u"IDENTITY"_s].first();
  mixed[20] = mixed[20].toLower();
  EXPECT_TRUE(SyncAge::DecodeIdentity(mixed).isEmpty());
  EXPECT_TRUE(SyncAge::DecodeIdentity(vectors[u"RECIPIENT"_s].first()).isEmpty());

}

TEST(SyncAgeTest, DecryptsFilesOfAnotherImplementation) {

  const QMap<QString, QStringList> vectors = ReadVectors();
  const QByteArray identity = SyncAge::DecodeIdentity(vectors[u"IDENTITY"_s].first());
  ASSERT_FALSE(identity.isEmpty());

  for (const int size : { 0, 5, 1000 }) {
    const QString key = u"X25519 "_s + QString::number(size);
    ASSERT_TRUE(vectors.contains(key)) << key.toStdString();
    const QByteArray ciphertext = QByteArray::fromBase64(vectors[key].last().toLatin1());
    QByteArray plaintext;
    QString error;
    EXPECT_TRUE(SyncAge::DecryptWithIdentity(ciphertext, identity, &plaintext, &error)) << error.toStdString();
    EXPECT_EQ(Pattern(size), plaintext);
  }

  const QByteArray scrypt = QByteArray::fromBase64(vectors[u"SCRYPT"_s].first().toLatin1());
  QByteArray plaintext;
  QString error;
  EXPECT_TRUE(SyncAge::DecryptWithPassphrase(scrypt, u"correct horse battery"_s, &plaintext, &error)) << error.toStdString();
  EXPECT_EQ("Strawberrytag", plaintext);
  EXPECT_FALSE(SyncAge::DecryptWithPassphrase(scrypt, u"wrong"_s, &plaintext, &error));

}

TEST(SyncAgeTest, RoundTripsAllChunkSizes) {

  const QByteArray identity = SyncAge::NewIdentity();
  const QByteArray recipient = SyncAge::RecipientOf(identity);
  ASSERT_EQ(32, recipient.size());

  for (const int size : { 0, 1, 65535, 65536, 65537, 200000 }) {
    const QByteArray plaintext = Pattern(size);
    const QByteArray ciphertext = SyncAge::EncryptToRecipient(plaintext, recipient);
    ASSERT_TRUE(SyncAge::IsAgeFile(ciphertext));
    QByteArray decrypted;
    QString error;
    EXPECT_TRUE(SyncAge::DecryptWithIdentity(ciphertext, identity, &decrypted, &error)) << size << error.toStdString();
    EXPECT_EQ(plaintext, decrypted) << size;
  }

  // For the check with the Python implementation, see docs/sync-format-v1.md.
  const QByteArray dump_dir = qgetenv("STRAWBERRYTAG_SYNC_AGE_DUMP");
  if (!dump_dir.isEmpty()) {
    QFile identity_file(QString::fromLocal8Bit(dump_dir) + u"/identity.txt"_s);
    if (identity_file.open(QIODevice::WriteOnly)) identity_file.write(SyncAge::EncodeIdentity(identity).toLatin1());
    QFile x25519_file(QString::fromLocal8Bit(dump_dir) + u"/x25519.age"_s);
    if (x25519_file.open(QIODevice::WriteOnly)) x25519_file.write(SyncAge::EncryptToRecipient(Pattern(200000), recipient));
    QFile scrypt_file(QString::fromLocal8Bit(dump_dir) + u"/scrypt.age"_s);
    if (scrypt_file.open(QIODevice::WriteOnly)) scrypt_file.write(SyncAge::EncryptWithPassphrase(Pattern(70000), u"correct horse battery"_s, 10));
  }

}

TEST(SyncAgeTest, RefusesChangedFilesAndOtherKeys) {

  const QByteArray identity = SyncAge::NewIdentity();
  const QByteArray ciphertext = SyncAge::EncryptToRecipient(Pattern(100000), SyncAge::RecipientOf(identity));
  QByteArray plaintext;

  // Another key.
  EXPECT_FALSE(SyncAge::DecryptWithIdentity(ciphertext, SyncAge::NewIdentity(), &plaintext));

  // A changed byte in the header, in the payload and a cut off file.
  QByteArray header_changed = ciphertext;
  header_changed[30] = static_cast<char>(header_changed[30] ^ 1);
  EXPECT_FALSE(SyncAge::DecryptWithIdentity(header_changed, identity, &plaintext));
  QByteArray payload_changed = ciphertext;
  payload_changed[payload_changed.size() - 100] = static_cast<char>(payload_changed[payload_changed.size() - 100] ^ 1);
  EXPECT_FALSE(SyncAge::DecryptWithIdentity(payload_changed, identity, &plaintext));
  EXPECT_FALSE(SyncAge::DecryptWithIdentity(ciphertext.left(ciphertext.size() - 16), identity, &plaintext));
  // Cut at a chunk boundary: the first chunk isn't marked as the last one.
  const qsizetype payload_start = ciphertext.indexOf("\n--- ") + 5 + 43 + 1 + 16;
  EXPECT_FALSE(SyncAge::DecryptWithIdentity(ciphertext.left(payload_start + 65536 + 16), identity, &plaintext));
  // Appended data.
  EXPECT_FALSE(SyncAge::DecryptWithIdentity(ciphertext + "x", identity, &plaintext));

  // A passphrase file isn't decrypted with an identity, and the other way round.
  const QByteArray scrypt = SyncAge::EncryptWithPassphrase("x", u"passphrase"_s, 10);
  EXPECT_FALSE(SyncAge::DecryptWithIdentity(scrypt, identity, &plaintext));
  EXPECT_FALSE(SyncAge::DecryptWithPassphrase(ciphertext, u"passphrase"_s, &plaintext));
  // Too much memory.
  EXPECT_TRUE(SyncAge::EncryptWithPassphrase("x", u"passphrase"_s, SyncAge::kMaxScryptLogN + 1).isEmpty());

}

TEST(SyncFolderTest, SyncsUnencrypted) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  SyncFolder folder_a(dir.path());
  EXPECT_FALSE(folder_a.Exists());
  QString error;
  QByteArray identity;
  ASSERT_TRUE(folder_a.Create(QString(), &identity, &error)) << error.toStdString();
  EXPECT_TRUE(identity.isEmpty());
  EXPECT_EQ(SyncFolder::Encryption::None, folder_a.encryption());

  // Device A writes its own records only, records from B in its store are left out.
  QList<ResumeRecord> records_a;
  records_a << Record(u"album:x|book 1"_s, 1000, SyncTimestamp(2000, 0, kDeviceA));
  records_a << Record(u"album:x|book 2"_s, 5000, SyncTimestamp(2100, 0, kDeviceB));
  bool changed = false;
  ASSERT_TRUE(folder_a.WriteOwnDevice(kDeviceA, records_a, QByteArray(), u"test"_s, &changed, &error)) << error.toStdString();
  EXPECT_TRUE(changed);
  // Unchanged: not written again.
  ASSERT_TRUE(folder_a.WriteOwnDevice(kDeviceA, records_a, QByteArray(), u"test"_s, &changed, &error));
  EXPECT_FALSE(changed);

  // Device B joins and reads A.
  SyncFolder folder_b(dir.path());
  ASSERT_TRUE(folder_b.Open(&error)) << error.toStdString();
  const QList<SyncFolder::DeviceRecords> devices = folder_b.ReadOtherDevices(kDeviceB, QByteArray());
  ASSERT_EQ(1, devices.count());
  EXPECT_EQ(kDeviceA, devices.first().device_id);
  EXPECT_TRUE(devices.first().error.isEmpty());
  ASSERT_EQ(1, devices.first().records.count());
  EXPECT_EQ(records_a.first(), devices.first().records.first());

  // Folders a sync client makes for conflicts, and a file that claims another device, are ignored.
  QDir().mkpath(folder_a.root() + u"/devices/"_s + kDeviceA + u".sync-conflict-20261212"_s);
  QDir().mkpath(folder_a.root() + u"/devices/cccccccccccccccccccccccccccccccc"_s);
  QFile foreign(folder_a.root() + u"/devices/cccccccccccccccccccccccccccccccc/resume.json"_s);
  ASSERT_TRUE(foreign.open(QIODevice::WriteOnly));
  foreign.write(SyncFolder::EncodeRecords(kDeviceA, records_a, u"test"_s));
  foreign.close();
  const QList<SyncFolder::DeviceRecords> devices2 = folder_b.ReadOtherDevices(kDeviceB, QByteArray());
  ASSERT_EQ(2, devices2.count());
  EXPECT_FALSE(devices2[1].error.isEmpty());

}

TEST(SyncFolderTest, SyncsEncrypted) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  SyncFolder folder_a(dir.path());
  QString error;
  QByteArray identity_a;
  ASSERT_TRUE(folder_a.Create(u"a long passphrase"_s, &identity_a, &error)) << error.toStdString();
  EXPECT_EQ(SyncFolder::Encryption::Age, folder_a.encryption());
  EXPECT_TRUE(folder_a.IsKeyOfFolder(identity_a));

  QList<ResumeRecord> records_a;
  records_a << Record(u"mbalbum:1234"_s, 42000, SyncTimestamp(3000, 1, kDeviceA));
  bool changed = false;
  ASSERT_TRUE(folder_a.WriteOwnDevice(kDeviceA, records_a, identity_a, u"test"_s, &changed, &error)) << error.toStdString();
  EXPECT_TRUE(changed);
  // Encrypted on disk: no plain text work key in the file.
  QFile file(folder_a.root() + u"/devices/"_s + kDeviceA + u"/resume.json.age"_s);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  const QByteArray on_disk = file.readAll();
  EXPECT_TRUE(SyncAge::IsAgeFile(on_disk));
  EXPECT_FALSE(on_disk.contains("mbalbum"));
  // Unchanged is detected through decryption, so the file isn't written again.
  ASSERT_TRUE(folder_a.WriteOwnDevice(kDeviceA, records_a, identity_a, u"test"_s, &changed, &error));
  EXPECT_FALSE(changed);

  // Device B: wrong passphrase, then the right one.
  SyncFolder folder_b(dir.path());
  ASSERT_TRUE(folder_b.Open(&error));
  QByteArray identity_b;
  EXPECT_FALSE(folder_b.Unlock(u"wrong passphrase"_s, &identity_b, &error));
  ASSERT_TRUE(folder_b.Unlock(u"a long passphrase"_s, &identity_b, &error)) << error.toStdString();
  EXPECT_EQ(identity_a, identity_b);

  const QList<SyncFolder::DeviceRecords> devices = folder_b.ReadOtherDevices(kDeviceB, identity_b);
  ASSERT_EQ(1, devices.count());
  ASSERT_EQ(1, devices.first().records.count());
  EXPECT_EQ(42000, devices.first().records.first().pos_ms);

  // Without the key the device file can't be read.
  const QList<SyncFolder::DeviceRecords> no_key = folder_b.ReadOtherDevices(kDeviceB, SyncAge::NewIdentity());
  ASSERT_EQ(1, no_key.count());
  EXPECT_FALSE(no_key.first().error.isEmpty());
  EXPECT_TRUE(no_key.first().records.isEmpty());

  // A second setup in the same folder is refused.
  SyncFolder folder_c(dir.path());
  EXPECT_FALSE(folder_c.Create(QString(), nullptr, &error));

}

TEST(SyncFolderTest, RefusesTurnedOffEncryption) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  SyncFolder folder(dir.path());
  QString error;
  QByteArray identity;
  ASSERT_TRUE(folder.Create(u"a long passphrase"_s, &identity, &error)) << error.toStdString();
  EXPECT_TRUE(ResumeSync::CheckFolderKey(folder, identity, &error)) << error.toStdString();
  EXPECT_FALSE(ResumeSync::CheckFolderKey(folder, SyncAge::NewIdentity(), &error));

  // Someone changes the manifest in the shared folder to unencrypted.
  QFile manifest(folder.root() + u"/manifest.json"_s);
  ASSERT_TRUE(manifest.open(QIODevice::ReadWrite));
  QByteArray text = manifest.readAll();
  text.replace("\"age\"", "\"none\"");
  ASSERT_TRUE(manifest.resize(0));
  ASSERT_EQ(text.size(), manifest.write(text));
  manifest.close();

  SyncFolder changed(dir.path());
  ASSERT_TRUE(changed.Open(&error)) << error.toStdString();
  EXPECT_EQ(SyncFolder::Encryption::None, changed.encryption());
  // The device which has the key doesn't sync with it anymore, a device which never had one does.
  EXPECT_FALSE(ResumeSync::CheckFolderKey(changed, identity, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(ResumeSync::CheckFolderKey(changed, QByteArray(), &error));

}

// The manifest has another public key than the one of the own key.
TEST(SyncFolderTest, RefusesSwappedPublicKey) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  SyncFolder folder(dir.path());
  QString error;
  QByteArray identity;
  ASSERT_TRUE(folder.Create(u"a long passphrase"_s, &identity, &error)) << error.toStdString();
  QList<ResumeRecord> records;
  records << Record(u"mbalbum:1234"_s, 42000, SyncTimestamp(3000, 1, kDeviceA));
  bool changed = false;
  ASSERT_TRUE(folder.WriteOwnDevice(kDeviceA, records, identity, u"test"_s, &changed, &error)) << error.toStdString();
  QFile device_file(folder.root() + u"/devices/"_s + kDeviceA + u"/resume.json.age"_s);
  ASSERT_TRUE(device_file.open(QIODevice::ReadOnly));
  const QByteArray before = device_file.readAll();
  device_file.close();

  const QByteArray other_identity = SyncAge::NewIdentity();
  QFile manifest(folder.root() + u"/manifest.json"_s);
  ASSERT_TRUE(manifest.open(QIODevice::ReadWrite));
  QByteArray text = manifest.readAll();
  text.replace(SyncAge::EncodeRecipient(folder.recipient()).toLatin1(), SyncAge::EncodeRecipient(SyncAge::RecipientOf(other_identity)).toLatin1());
  ASSERT_TRUE(manifest.resize(0));
  ASSERT_EQ(text.size(), manifest.write(text));
  manifest.close();

  SyncFolder swapped(dir.path());
  ASSERT_TRUE(swapped.Open(&error)) << error.toStdString();
  EXPECT_FALSE(swapped.IsKeyOfFolder(identity));
  EXPECT_FALSE(ResumeSync::CheckFolderKey(swapped, identity, &error));
  // Also without that check, the device doesn't encrypt its positions for the other key, and its file stays as it was.
  records << Record(u"mbalbum:5678"_s, 1000, SyncTimestamp(4000, 0, kDeviceA));
  error.clear();
  EXPECT_FALSE(swapped.WriteOwnDevice(kDeviceA, records, identity, u"test"_s, &changed, &error));
  EXPECT_FALSE(changed);
  EXPECT_FALSE(error.isEmpty());
  ASSERT_TRUE(device_file.open(QIODevice::ReadOnly));
  EXPECT_EQ(before, device_file.readAll());
  device_file.close();
  // A joining device doesn't take the key of the folder for the new public key.
  QByteArray unlocked;
  EXPECT_FALSE(swapped.Unlock(u"a long passphrase"_s, &unlocked, &error));
  EXPECT_TRUE(unlocked.isEmpty());

}

TEST(SyncFolderTest, RefusesNewerFormats) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  QDir().mkpath(dir.path() + u"/Strawberrytag-Sync"_s);
  QFile manifest(dir.path() + u"/Strawberrytag-Sync/manifest.json"_s);
  ASSERT_TRUE(manifest.open(QIODevice::WriteOnly));
  manifest.write(R"({"format":"strawberrytag-sync","version":2,"min_reader_version":2,"encryption":"none"})");
  manifest.close();
  SyncFolder folder(dir.path());
  QString error;
  EXPECT_FALSE(folder.Open(&error));
  EXPECT_FALSE(error.isEmpty());

}

TEST(SyncFolderTest, MergesTwoDevicesLastWriterWins) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ResumeStore store_a(dir.path() + u"/a.json"_s);
  ResumeStore store_b(dir.path() + u"/b.json"_s);
  store_a.SetDeviceId(kDeviceA);
  store_b.SetDeviceId(kDeviceB);
  qint64 wall = 1765530000000;
  SyncClock clock_a(kDeviceA, [&wall]() { return wall; });
  SyncClock clock_b(kDeviceB, [&wall]() { return wall; });
  store_a.SetClock([&clock_a]() { return clock_a.Now().ToString(); });
  store_b.SetClock([&clock_b]() { return clock_b.Now().ToString(); });
  store_a.SetNow([&wall]() { return wall; });
  store_b.SetNow([&wall]() { return wall; });

  SyncFolder folder(dir.path());
  QString error;
  ASSERT_TRUE(folder.Create(QString(), nullptr, &error));

  auto sync = [&folder](ResumeStore &store, SyncClock &clock) {
    for (const SyncFolder::DeviceRecords &device : folder.ReadOtherDevices(store.device_id(), QByteArray())) {
      for (const ResumeRecord &record : device.records) {
        clock.Observe(SyncTimestamp::FromString(record.t));
        store.ApplyRemote(record);
      }
    }
    bool changed = false;
    QString write_error;
    folder.WriteOwnDevice(store.device_id(), store.Records(), QByteArray(), u"test"_s, &changed, &write_error);
  };

  ResumeRecord record;
  record.work = u"album:author|book"_s;
  record.kind = QLatin1String(ResumeRecord::kKindAudiobook);
  record.pos_ms = 1000;
  store_a.SetLocal(record, true);
  sync(store_a, clock_a);
  sync(store_b, clock_b);
  EXPECT_EQ(1000, store_b.Get(record.work).pos_ms);

  // B listens further, A has the older position.
  wall += 60000;
  record.pos_ms = 90000;
  store_b.SetLocal(record, true);
  sync(store_b, clock_b);
  sync(store_a, clock_a);
  EXPECT_EQ(90000, store_a.Get(record.work).pos_ms);

  // A's clock is behind the wall clock of B, its change after seeing B's still wins.
  wall -= 30000;
  record.pos_ms = 120000;
  store_a.SetLocal(record, true);
  sync(store_a, clock_a);
  sync(store_b, clock_b);
  EXPECT_EQ(120000, store_b.Get(record.work).pos_ms);
  // Syncing again changes nothing on either side.
  sync(store_b, clock_b);
  sync(store_a, clock_a);
  EXPECT_EQ(120000, store_a.Get(record.work).pos_ms);
  EXPECT_EQ(store_a.Get(record.work), store_b.Get(record.work));

}

// The test files of the age project (C2SP/CCTV, without armor and ML-KEM), see tests/data/sync/cctv-age/README.md.
TEST(SyncAgeTest, CctvVectors) {

  const QDir dir(QStringLiteral(STRAWBERRYTAG_CCTV_AGE_DIR));
  const QStringList names = dir.entryList(QDir::Files, QDir::Name);
  ASSERT_GE(names.size(), 90);
  int successes = 0;
  for (const QString &name : names) {
    if (name == u"README.md"_s) continue;
    QFile file(dir.filePath(name));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray data = file.readAll();
    const qsizetype separator = data.indexOf("\n\n");
    ASSERT_GT(separator, 0) << name.toStdString();
    QMultiMap<QByteArray, QByteArray> headers;
    for (const QByteArray &line : data.left(separator).split('\n')) {
      const qsizetype colon = line.indexOf(": ");
      headers.insert(line.left(colon), line.mid(colon + 2));
    }
    QByteArray body = data.mid(separator + 2);
    if (headers.value("compressed") == "zlib") {
      // qUncompress wants the expected size in front; it is only a hint.
      body = qUncompress(QByteArray("\x00\x10\x00\x00", 4) + body);
    }

    const QByteArray expect = headers.value("expect");
    QByteArray plaintext;
    QString error;
    bool ok = false;
    const QList<QByteArray> identities = headers.values("identity");
    if (identities.isEmpty() && headers.contains("passphrase")) {
      ok = SyncAge::DecryptWithPassphrase(body, QString::fromUtf8(headers.value("passphrase")), &plaintext, &error);
    }
    for (const QByteArray &identity : identities) {
      ok = SyncAge::DecryptWithIdentity(body, SyncAge::DecodeIdentity(QString::fromLatin1(identity)), &plaintext, &error);
      if (ok) break;
    }
    if (expect == "success") {
      ++successes;
      EXPECT_TRUE(ok) << name.toStdString() << ": " << error.toStdString();
      EXPECT_EQ(headers.value("payload"), QCryptographicHash::hash(plaintext, QCryptographicHash::Sha256).toHex()) << name.toStdString();
    }
    else {
      EXPECT_FALSE(ok) << name.toStdString() << ": accepted, expected " << expect.toStdString();
    }
  }
  EXPECT_GE(successes, 10);

}

// Interoperability with the Android app: tests/data/sync/interop/ has files encrypted by both, see the README.md there.
// Each side decrypts the files of the other and its own older ones, so files and folders written by older versions stay readable.

namespace {

constexpr char kInteropPassphrase[] = "correct horse battery";
constexpr char kInteropFolderPassphrase[] = "interop folder passphrase";
const QList<int> kInteropSizes = { 0, 65536, 140000 };

QString InteropDir() {
  return QStringLiteral(STRAWBERRYTAG_SYNC_INTEROP_DIR);
}

QByteArray ReadInteropFile(const QString &name) {
  QFile file(InteropDir() + u'/' + name);
  if (!file.open(QIODevice::ReadOnly)) return QByteArray();
  return file.readAll();
}

QByteArray InteropIdentity() {
  return SyncAge::DecodeIdentity(QString::fromLatin1(ReadInteropFile(u"identity.txt"_s)));
}

// The records the device file of each side's folder has.
QList<ResumeRecord> InteropRecords(const QString &device_id) {
  QList<ResumeRecord> records;
  records << Record(u"mbalbum:interop-1"_s, 123456, SyncTimestamp(1765530000000, 7, device_id));
  records << Record(u"album:Autor|H\u00f6rbuch \u00fc"_s, 654321, SyncTimestamp(1765530001000, 0, device_id));
  return records;
}

void ExpectInteropFiles(const QString &side, const QString &device_id) {

  const QByteArray identity = InteropIdentity();
  ASSERT_EQ(SyncAge::kX25519KeySize, identity.size());
  for (const int size : kInteropSizes) {
    const QString name = side + u"-x25519-"_s + QString::number(size) + u".age"_s;
    const QByteArray ciphertext = ReadInteropFile(name);
    ASSERT_TRUE(SyncAge::IsAgeFile(ciphertext)) << name.toStdString();
    QByteArray plaintext;
    QString error;
    EXPECT_TRUE(SyncAge::DecryptWithIdentity(ciphertext, identity, &plaintext, &error)) << name.toStdString() << ": " << error.toStdString();
    EXPECT_EQ(Pattern(size), plaintext) << name.toStdString();
  }

  QByteArray plaintext;
  QString error;
  EXPECT_TRUE(SyncAge::DecryptWithPassphrase(ReadInteropFile(side + u"-scrypt.age"_s), QLatin1String(kInteropPassphrase), &plaintext, &error)) << side.toStdString() << ": " << error.toStdString();
  EXPECT_EQ(Pattern(70000), plaintext);

  // A whole encrypted sync folder: join it with the passphrase and read the device file.
  SyncFolder folder(InteropDir() + u'/' + side + u"-folder"_s);
  ASSERT_TRUE(folder.Open(&error)) << side.toStdString() << ": " << error.toStdString();
  EXPECT_EQ(SyncFolder::Encryption::Age, folder.encryption());
  QByteArray folder_identity;
  ASSERT_TRUE(folder.Unlock(QLatin1String(kInteropFolderPassphrase), &folder_identity, &error)) << side.toStdString() << ": " << error.toStdString();
  EXPECT_TRUE(ResumeSync::CheckFolderKey(folder, folder_identity, &error)) << error.toStdString();
  QList<ResumeRecord> records;
  ASSERT_TRUE(folder.ReadDevice(device_id, folder_identity, &records, &error)) << side.toStdString() << ": " << error.toStdString();
  const QList<ResumeRecord> expected = InteropRecords(device_id);
  ASSERT_EQ(expected.count(), records.count());
  for (const ResumeRecord &record : expected) {
    const auto found = std::find_if(records.cbegin(), records.cend(), [&record](const ResumeRecord &r) { return r.work == record.work; });
    ASSERT_NE(records.cend(), found) << record.work.toStdString();
    EXPECT_EQ(record.pos_ms, found->pos_ms);
    EXPECT_EQ(record.track, found->track);
    EXPECT_EQ(record.track_dur_ms, found->track_dur_ms);
    EXPECT_EQ(record.kind, found->kind);
    EXPECT_EQ(record.t, found->t);
  }

}

}  // namespace

TEST(SyncInteropTest, DecryptsAndroidFiles) {
  ExpectInteropFiles(u"android"_s, kDeviceB);
}

TEST(SyncInteropTest, DecryptsOwnOlderFiles) {
  ExpectInteropFiles(u"desktop"_s, kDeviceA);
}

// Writes the desktop files of tests/data/sync/interop/ again when STRAWBERRYTAG_SYNC_INTEROP_WRITE is set (to any value).
TEST(SyncInteropTest, WritesDesktopFiles) {

  if (qEnvironmentVariableIsEmpty("STRAWBERRYTAG_SYNC_INTEROP_WRITE")) GTEST_SKIP() << "STRAWBERRYTAG_SYNC_INTEROP_WRITE is not set";
  const QByteArray recipient = SyncAge::RecipientOf(InteropIdentity());
  ASSERT_FALSE(recipient.isEmpty());
  auto write = [](const QString &name, const QByteArray &data) {
    ASSERT_FALSE(data.isEmpty());
    QFile file(InteropDir() + u'/' + name);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    ASSERT_EQ(data.size(), file.write(data));
  };
  for (const int size : kInteropSizes) {
    write(u"desktop-x25519-"_s + QString::number(size) + u".age"_s, SyncAge::EncryptToRecipient(Pattern(size), recipient));
  }
  write(u"desktop-scrypt.age"_s, SyncAge::EncryptWithPassphrase(Pattern(70000), QLatin1String(kInteropPassphrase), 10));

  QDir(InteropDir() + u"/desktop-folder"_s).removeRecursively();
  SyncFolder folder(InteropDir() + u"/desktop-folder"_s);
  QString error;
  QByteArray identity;
  ASSERT_TRUE(folder.Create(QLatin1String(kInteropFolderPassphrase), &identity, &error)) << error.toStdString();
  bool changed = false;
  ASSERT_TRUE(folder.WriteOwnDevice(kDeviceA, InteropRecords(kDeviceA), identity, u"interop-test"_s, &changed, &error)) << error.toStdString();

}

// Files in the shared folder which were changed, and the encryption functions with known values.

namespace {

QByteArray ReadAll(const QString &filename) {
  QFile file(filename);
  if (!file.open(QIODevice::ReadOnly)) return QByteArray();
  return file.readAll();
}

bool WriteAll(const QString &filename, const QByteArray &data) {
  QFile file(filename);
  return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(data) == data.size();
}

}  // namespace

TEST(SyncAgeTest, RefusesEmptyAndIncompleteFiles) {

  const QByteArray identity = SyncAge::NewIdentity();
  const QByteArray ciphertext = SyncAge::EncryptToRecipient("x", SyncAge::RecipientOf(identity));
  const qsizetype payload_start = ciphertext.indexOf('\n', ciphertext.indexOf("--- ")) + 1;
  QByteArray plaintext = "unchanged";
  QString error;
  EXPECT_FALSE(SyncAge::IsAgeFile(QByteArray()));
  for (const QByteArray &data : { QByteArray(), QByteArray("age-encryption.org/v1\n"), ciphertext.left(payload_start - 1), ciphertext.left(payload_start), ciphertext.left(payload_start + 16), ciphertext.left(payload_start + 16 + 15) }) {
    error.clear();
    EXPECT_FALSE(SyncAge::DecryptWithIdentity(data, identity, &plaintext, &error)) << data.size();
    EXPECT_FALSE(error.isEmpty()) << data.size();
    EXPECT_FALSE(SyncAge::DecryptWithPassphrase(data, u"passphrase"_s, &plaintext, &error)) << data.size();
  }
  // A failed decryption leaves the output alone.
  EXPECT_EQ("unchanged", plaintext);

}

TEST(SyncAgeTest, UsesFreshRandomness) {

  // Two encryptions of the same data share nothing but the header line: other ephemeral key, file key and payload nonce.
  const QByteArray identity = SyncAge::NewIdentity();
  EXPECT_EQ(SyncAge::kX25519KeySize, identity.size());
  EXPECT_NE(identity, SyncAge::NewIdentity());
  EXPECT_NE(QByteArray(SyncAge::kX25519KeySize, '\0'), identity);
  const QByteArray recipient = SyncAge::RecipientOf(identity);
  const QByteArray a = SyncAge::EncryptToRecipient(Pattern(1000), recipient);
  const QByteArray b = SyncAge::EncryptToRecipient(Pattern(1000), recipient);
  const QList<QByteArray> lines_a = a.split('\n');
  const QList<QByteArray> lines_b = b.split('\n');
  ASSERT_GE(lines_a.size(), 4);
  ASSERT_GE(lines_b.size(), 4);
  EXPECT_EQ(lines_a[0], lines_b[0]);
  EXPECT_NE(lines_a[1], lines_b[1]);  // "-> X25519 <ephemeral public key>"
  EXPECT_NE(lines_a[2], lines_b[2]);  // The wrapped file key.
  EXPECT_NE(lines_a[3], lines_b[3]);  // The header MAC.
  const qsizetype payload_a = a.indexOf('\n', a.indexOf("--- ")) + 1;
  const qsizetype payload_b = b.indexOf('\n', b.indexOf("--- ")) + 1;
  EXPECT_NE(a.mid(payload_a, 16), b.mid(payload_b, 16));  // The payload nonce.
  // The scrypt salt too.
  const QByteArray s1 = SyncAge::EncryptWithPassphrase("x", u"passphrase"_s, 10);
  const QByteArray s2 = SyncAge::EncryptWithPassphrase("x", u"passphrase"_s, 10);
  EXPECT_NE(s1.split('\n')[1], s2.split('\n')[1]);

}

TEST(SyncFolderTest, RefusesEncryptedFileOfAnotherDevice) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  SyncFolder folder(dir.path());
  QString error;
  QByteArray identity;
  ASSERT_TRUE(folder.Create(u"a long passphrase"_s, &identity, &error)) << error.toStdString();
  bool changed = false;
  ASSERT_TRUE(folder.WriteOwnDevice(kDeviceA, QList<ResumeRecord>() << Record(u"work:a"_s, 1000, SyncTimestamp(3000, 0, kDeviceA)), identity, u"test"_s, &changed, &error));

  // The file of A, copied to the folder of B, decrypts, but is refused: it says it's A's, and its records have A's clock.
  ASSERT_TRUE(QDir().mkpath(folder.root() + u"/devices/"_s + kDeviceB));
  ASSERT_TRUE(QFile::copy(folder.root() + u"/devices/"_s + kDeviceA + u"/resume.json.age"_s, folder.root() + u"/devices/"_s + kDeviceB + u"/resume.json.age"_s));
  QList<ResumeRecord> records;
  EXPECT_FALSE(folder.ReadDevice(kDeviceB, identity, &records, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(records.isEmpty());

}

// An old file of a device, put back into the folder, doesn't bring back an old position: the records carry their clock, the newer wins.
// A file which is only encrypted to the public key has no proof.
TEST(SyncFolderTest, RefusesFileWithoutProof) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  SyncFolder folder(dir.path());
  QString error;
  QByteArray identity;
  ASSERT_TRUE(folder.Create(u"a long passphrase"_s, &identity, &error)) << error.toStdString();
  QList<ResumeRecord> records;
  records << Record(u"mbalbum:1234"_s, 42000, SyncTimestamp(3000, 1, kDeviceA));
  const QByteArray plaintext = SyncFolder::EncodeRecords(kDeviceA, records, u"test"_s);
  bool changed = false;
  ASSERT_TRUE(folder.WriteOwnDevice(kDeviceA, records, identity, u"test"_s, &changed, &error)) << error.toStdString();
  const QString filename = folder.root() + u"/devices/"_s + kDeviceA + u"/resume.json.age"_s;
  const QByteArray good = ReadAll(filename);
  QList<ResumeRecord> read;
  ASSERT_TRUE(folder.ReadDevice(kDeviceA, identity, &read, &error)) << error.toStdString();
  // Older versions skip the proof.
  QByteArray decrypted;
  EXPECT_TRUE(SyncAge::DecryptWithIdentity(good, identity, &decrypted, &error)) << error.toStdString();

  // Without a proof.
  const QByteArray without = SyncAge::EncryptToRecipient(plaintext, folder.recipient());
  EXPECT_TRUE(SyncAge::DecryptWithIdentity(without, identity, &decrypted, &error));
  // With the proof of another file: the MAC of the header doesn't match, and neither does the proof.
  const qsizetype proof_start = good.indexOf("-> strawberrytag-proof");
  ASSERT_GT(proof_start, 0);
  const QByteArray proof = good.mid(proof_start, good.indexOf("--- ") - proof_start);
  QByteArray moved = without;
  moved.insert(moved.indexOf("--- "), proof);
  for (const QByteArray &data : { without, moved }) {
    ASSERT_TRUE(WriteAll(filename, data));
    error.clear();
    const QList<SyncFolder::DeviceRecords> devices = folder.ReadOtherDevices(kDeviceB, identity);
    ASSERT_EQ(1, devices.count());
    EXPECT_TRUE(devices.first().records.isEmpty());
    EXPECT_FALSE(devices.first().error.isEmpty());
  }

  // The own file of an older version is written again with the proof, also when the positions are the same.
  ASSERT_TRUE(WriteAll(filename, without));
  ASSERT_TRUE(folder.WriteOwnDevice(kDeviceA, records, identity, u"test"_s, &changed, &error)) << error.toStdString();
  EXPECT_TRUE(changed);
  EXPECT_TRUE(folder.ReadDevice(kDeviceA, identity, &read, &error)) << error.toStdString();

  EXPECT_TRUE(SyncAge::EncryptWithProof(plaintext, QByteArray()).isEmpty());

}

TEST(SyncFolderTest, IgnoresReplayedOldFile) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  SyncFolder folder(dir.path());
  QString error;
  QByteArray identity;
  ASSERT_TRUE(folder.Create(u"a long passphrase"_s, &identity, &error)) << error.toStdString();
  const QString file_a = folder.root() + u"/devices/"_s + kDeviceA + u"/resume.json.age"_s;

  ResumeStore store_b(dir.path() + u"/b.json"_s);
  store_b.SetDeviceId(kDeviceB);
  auto sync_b = [&]() {
    int applied = 0;
    for (const SyncFolder::DeviceRecords &device : folder.ReadOtherDevices(kDeviceB, identity)) {
      EXPECT_TRUE(device.error.isEmpty()) << device.error.toStdString();
      for (const ResumeRecord &record : device.records) {
        if (store_b.ApplyRemote(record)) ++applied;
      }
    }
    return applied;
  };

  bool changed = false;
  const QString work = u"album:author|book"_s;
  ASSERT_TRUE(folder.WriteOwnDevice(kDeviceA, QList<ResumeRecord>() << Record(work, 1000, SyncTimestamp(1765530000000, 0, kDeviceA)), identity, u"test"_s, &changed, &error));
  const QByteArray old_file = ReadAll(file_a);
  ASSERT_FALSE(old_file.isEmpty());
  EXPECT_EQ(1, sync_b());
  ASSERT_TRUE(folder.WriteOwnDevice(kDeviceA, QList<ResumeRecord>() << Record(work, 90000, SyncTimestamp(1765530060000, 0, kDeviceA)), identity, u"test"_s, &changed, &error));
  EXPECT_EQ(1, sync_b());
  EXPECT_EQ(90000, store_b.Get(work).pos_ms);

  ASSERT_TRUE(WriteAll(file_a, old_file));
  EXPECT_EQ(0, sync_b());
  EXPECT_EQ(90000, store_b.Get(work).pos_ms);

}

// A file that can't be decrypted is reported, and changes nothing on this device: its positions stay, its own file is written again.
TEST(SyncFolderTest, KeepsLocalPositionsOnDecryptionErrors) {

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  SyncFolder folder(dir.path());
  QString error;
  QByteArray identity;
  ASSERT_TRUE(folder.Create(u"a long passphrase"_s, &identity, &error)) << error.toStdString();
  const QString work = u"album:author|book"_s;
  bool changed = false;
  ASSERT_TRUE(folder.WriteOwnDevice(kDeviceA, QList<ResumeRecord>() << Record(work, 1000, SyncTimestamp(1765530090000, 0, kDeviceA)), identity, u"test"_s, &changed, &error));
  const QString file_a = folder.root() + u"/devices/"_s + kDeviceA + u"/resume.json.age"_s;
  const QByteArray good = ReadAll(file_a);
  ASSERT_FALSE(good.isEmpty());

  ResumeStore store_b(dir.path() + u"/b.json"_s);
  store_b.SetDeviceId(kDeviceB);
  ASSERT_TRUE(store_b.ApplyRemote(Record(work, 50000, SyncTimestamp(1765530000000, 0, kDeviceB))));
  const QList<ResumeRecord> own_b = store_b.Records();
  ASSERT_TRUE(folder.WriteOwnDevice(kDeviceB, own_b, identity, u"test"_s, &changed, &error));
  const QString file_b = folder.root() + u"/devices/"_s + kDeviceB + u"/resume.json.age"_s;

  QByteArray changed_payload = good;
  changed_payload[changed_payload.size() - 20] = static_cast<char>(changed_payload[changed_payload.size() - 20] ^ 1);
  const QByteArray other_key = SyncAge::EncryptToRecipient(SyncFolder::EncodeRecords(kDeviceA, QList<ResumeRecord>() << Record(work, 1, SyncTimestamp(1765539999999, 0, kDeviceA)), u"test"_s), SyncAge::RecipientOf(SyncAge::NewIdentity()));
  const QList<QByteArray> broken_files = { changed_payload, good.left(good.size() - 1), good + "x", QByteArray(), other_key, "not encrypted" };
  for (const QByteArray &broken : broken_files) {
    ASSERT_TRUE(WriteAll(file_a, broken));
    const QList<SyncFolder::DeviceRecords> devices = folder.ReadOtherDevices(kDeviceB, identity);
    ASSERT_EQ(1, devices.count());
    EXPECT_FALSE(devices.first().error.isEmpty()) << broken.size();
    EXPECT_TRUE(devices.first().records.isEmpty()) << broken.size();
    EXPECT_EQ(50000, store_b.Get(work).pos_ms);
    // The file of the other device is left as it is: only that device writes it.
    EXPECT_EQ(broken, ReadAll(file_a));
  }

  // The own file damaged: it is written again from the positions of this device, nothing is lost.
  ASSERT_TRUE(WriteAll(file_b, good.left(good.size() / 2)));
  ASSERT_TRUE(folder.WriteOwnDevice(kDeviceB, store_b.Records(), identity, u"test"_s, &changed, &error)) << error.toStdString();
  EXPECT_TRUE(changed);
  QList<ResumeRecord> back;
  ASSERT_TRUE(folder.ReadDevice(kDeviceB, identity, &back, &error)) << error.toStdString();
  ASSERT_EQ(1, back.count());
  EXPECT_EQ(50000, back.first().pos_ms);

}

#ifdef Q_OS_UNIX
TEST(SyncFolderTest, DoesNotFollowLinksAndPipes) {

  QTemporaryDir dir;
  QTemporaryDir outside;
  ASSERT_TRUE(dir.isValid());
  ASSERT_TRUE(outside.isValid());
  SyncFolder folder(dir.path());
  QString error;
  QByteArray identity;
  ASSERT_TRUE(folder.Create(QString(), &identity, &error)) << error.toStdString();

  // A link in place of the own file is replaced, the file it leads to stays.
  const QString victim = outside.filePath(u"important"_s);
  {
    QFile file(victim);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("keep");
  }
  const QString own_file = folder.DeviceFile(kDeviceA, u"tags"_s);
  ASSERT_TRUE(QDir().mkpath(QFileInfo(own_file).absolutePath()));
  ASSERT_TRUE(QFile::link(victim, own_file));
  ASSERT_TRUE(folder.WriteOwnDeviceFile(kDeviceA, u"tags"_s, "{}", QByteArray(), &error)) << error.toStdString();
  EXPECT_FALSE(QFileInfo(own_file).isSymLink());
  QFile file(victim);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(QByteArray("keep"), file.readAll());

  // Opening a pipe without a writer would never return.
  const QString other_file = folder.DeviceFile(kDeviceB, u"tags"_s);
  ASSERT_TRUE(QDir().mkpath(QFileInfo(other_file).absolutePath()));
  ASSERT_EQ(0, mkfifo(QFile::encodeName(other_file).constData(), 0600));
  QByteArray data;
  EXPECT_FALSE(folder.ReadDeviceFile(kDeviceB, u"tags"_s, QByteArray(), &data, &error));

}
#endif
