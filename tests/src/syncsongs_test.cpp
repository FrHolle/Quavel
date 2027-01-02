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

#include "gtest_include.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include "collection/collectionbackend.h"
#include "constants/timeconstants.h"
#include "core/database.h"
#include "core/memorydatabase.h"
#include "core/song.h"
#include "includes/shared_ptr.h"
#include "resume/workkey.h"
#include "resume/resumestore.h"
#include "constants/spokenworkssettings.h"
#include "core/settings.h"
#include "sync/resumesync.h"
#include "sync/songref.h"
#include "sync/syncmodule.h"
#include "sync/syncage.h"
#include "sync/syncdocument.h"
#include "sync/syncfolder.h"
#include "sync/syncsongs.h"
#include "sync/syncsongtracker.h"
#include "sync/syncstate.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=returning-void-expression

namespace {

const QString kDeviceA = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
const QString kDeviceB = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
const QString kFormat = u"strawberrytag-sync-test"_s;
const QString kName = u"test-0"_s;

using Result = SongRefIndex::Result;
using WriteResult = SyncDocument::WriteResult;
using DecodeResult = SyncDocument::DecodeResult;

Song MakeSong(const int id, const QString &path, const QString &title, const qint64 length_ms = 182000, const QString &artist = u"Band"_s, const QString &album = u"Album"_s, const int track = 1) {
  Song song(Song::Source::Collection);
  song.Init(title, artist, album, length_ms * kNsecPerMsec);
  song.set_track(track);
  song.set_id(id);
  song.set_directory_id(1);
  song.set_url(QUrl::fromLocalFile(path));
  song.set_filetype(Song::FileType::MPEG);
  song.set_valid(true);
  song.set_mtime(1);
  song.set_ctime(1);
  song.set_filesize(1);
  return song;
}

SyncDocument MakeDocument(const qint64 seq, const QString &value) {
  SyncDocument document;
  document.name = kName;
  document.format = kFormat;
  document.seq = seq;
  document.content["records"_L1] = QJsonArray() << value;
  return document;
}

}  // namespace

TEST(SongRefTest, MakesReferences) {

  Song song = MakeSong(1, u"/music/Große  Alben/01 Lied.MP3"_s, u"Lied"_s);
  song.set_musicbrainz_track_id(u"1234"_s);
  SongRef ref = SongRef::FromSong(song);
  EXPECT_EQ(QStringList() << u"mb:1234"_s << WorkKey::MetaKey(song), ref.keys);
  EXPECT_EQ(QStringList() << u"große alben/01 lied.mp3"_s, ref.files);
  EXPECT_EQ(182000, ref.length_ms);
  EXPECT_EQ(ref, SongRef::FromJson(ref.ToJson()));

  // The same name composed and decomposed.
  EXPECT_EQ(SongRef::FileEnd(u"/a/b/\u00fc.mp3"_s), SongRef::FileEnd(u"/c/b/u\u0308.mp3"_s));
  EXPECT_EQ(u"x.mp3"_s, SongRef::FileEnd(u"/x.mp3"_s));

  // At most 8 keys are written, the newest "meta:" key is one of them.
  SongRef many;
  for (int i = 0; i < 9; ++i) many.keys << u"mb:%1"_s.arg(i);
  many.keys << u"meta:a|b|1|1|new|10"_s << u"meta:a|b|1|1|old|10"_s;
  const SongRef written = SongRef::FromJson(many.ToJson());
  EXPECT_EQ(8, written.keys.count());
  EXPECT_EQ(u"meta:a|b|1|1|new|10"_s, written.keys.last());

}

TEST(SongRefTest, RefusesDamagedReferences) {

  EXPECT_FALSE(SongRef::FromJson(QJsonObject()).is_valid());
  QJsonObject object;
  object["k"_L1] = QJsonArray() << u"mb:1"_s;
  EXPECT_FALSE(SongRef::FromJson(object).is_valid());
  object["k"_L1] = QJsonArray() << QString(u"meta:"_s + QString(SongRef::kMaxTextLength, u'x'));
  EXPECT_FALSE(SongRef::FromJson(object).is_valid());
  object["k"_L1] = QJsonArray() << 5;
  EXPECT_FALSE(SongRef::FromJson(object).is_valid());
  object["k"_L1] = QJsonArray() << u"meta:a|b|1|1|c|10"_s;
  object["ms"_L1] = -5;
  EXPECT_TRUE(SongRef::FromJson(object).is_valid());
  EXPECT_EQ(0, SongRef::FromJson(object).length_ms);

}

TEST(SongRefIndexTest, FindsSongs) {

  SongRefIndex index;
  index.Set(1, SongRef::FromSong(MakeSong(1, u"/a/album/01.mp3"_s, u"One"_s)));
  index.Set(2, SongRef::FromSong(MakeSong(2, u"/a/album/02.mp3"_s, u"Two"_s)));

  // Another folder and name, and a length on the other side of the rounding.
  EXPECT_EQ(1, index.Find(SongRef::FromSong(MakeSong(9, u"/b/x/y.mp3"_s, u"One"_s, 183100))).id);
  EXPECT_EQ(1, index.Find(SongRef::FromSong(MakeSong(9, u"/b/x/y.mp3"_s, u"One"_s, 185000))).id);
  EXPECT_EQ(Result::Missing, index.Find(SongRef::FromSong(MakeSong(9, u"/b/x/y.mp3"_s, u"One"_s, 185001))).result);
  EXPECT_EQ(Result::Missing, index.Find(SongRef::FromSong(MakeSong(9, u"/a/album/01.mp3"_s, u"Three"_s))).result);

  index.Remove(1);
  EXPECT_EQ(Result::Missing, index.Find(SongRef::FromSong(MakeSong(9, u"/a/album/01.mp3"_s, u"One"_s))).result);

}

TEST(SongRefIndexTest, TellsDuplicatesApartByFile) {

  SongRefIndex index;
  index.Set(1, SongRef::FromSong(MakeSong(1, u"/a/album/01.mp3"_s, u"One"_s)));
  index.Set(2, SongRef::FromSong(MakeSong(2, u"/a/best of/07.mp3"_s, u"One"_s)));

  EXPECT_EQ(2, index.Find(SongRef::FromSong(MakeSong(9, u"/b/Best Of/07.mp3"_s, u"One"_s))).id);
  const SongRefIndex::Match match = index.Find(SongRef::FromSong(MakeSong(9, u"/b/other/07.mp3"_s, u"One"_s)));
  EXPECT_EQ(Result::Ambiguous, match.result);
  EXPECT_EQ(-1, match.id);
  EXPECT_EQ(QList<qint64>() << 1 << 2, match.candidates);

}

TEST(SongRefIndexTest, NeedsTheFileForWeakMatches) {

  SongRefIndex index;
  index.Set(1, SongRef::FromSong(MakeSong(1, u"/a/album/01.mp3"_s, u"Track 1"_s, 182000, QString(), QString())));
  EXPECT_EQ(Result::Ambiguous, index.Find(SongRef::FromSong(MakeSong(9, u"/b/other/01.mp3"_s, u"Track 1"_s, 182000, QString(), QString()))).result);
  EXPECT_EQ(1, index.Find(SongRef::FromSong(MakeSong(9, u"/b/album/01.mp3"_s, u"Track 1"_s, 182000, QString(), QString()))).id);

  // Unknown length.
  index.Set(2, SongRef::FromSong(MakeSong(2, u"/a/album/02.mp3"_s, u"Two"_s, 0)));
  EXPECT_EQ(Result::Ambiguous, index.Find(SongRef::FromSong(MakeSong(9, u"/b/x/y.mp3"_s, u"Two"_s))).result);
  EXPECT_EQ(2, index.Find(SongRef::FromSong(MakeSong(9, u"/b/album/02.mp3"_s, u"Two"_s))).id);

}

TEST(SongRefIndexTest, FindsSwappedSongs) {

  // The tags of two files were swapped on the other device, here they are as before.
  SongRefIndex index;
  const SongRef one = SongRef::FromSong(MakeSong(1, u"/a/album/01.mp3"_s, u"One"_s));
  const SongRef two = SongRef::FromSong(MakeSong(2, u"/a/album/02.mp3"_s, u"Two"_s));
  index.Set(1, one);
  index.Set(2, two);

  SongRef swapped = SongRef::FromSong(MakeSong(9, u"/b/album/01.mp3"_s, u"Two"_s));
  swapped.AddEarlier(one.keys, QStringList());
  EXPECT_EQ(1, index.Find(swapped).id);

  // With other file names nobody can know which one is meant.
  swapped.files = QStringList() << u"x/y.mp3"_s;
  EXPECT_EQ(Result::Ambiguous, index.Find(swapped).result);

}

// The same file as in the Android tests (SyncModulesTest.kt), both apps have to come to the same results.
TEST(SongRefIndexTest, SharedCases) {

  QFile file(QStringLiteral(STRAWBERRYTAG_SYNC_DATA_DIR) + u"/song-refs.json"_s);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  const QJsonObject cases = QJsonDocument::fromJson(file.readAll()).object();

  SongRefIndex index;
  const QJsonArray songs = cases["songs"_L1].toArray();
  for (const QJsonValue &song : songs) index.Set(song["id"_L1].toInteger(), SongRef::FromJson(song["song"_L1].toObject()));
  ASSERT_EQ(9, index.count());

  const QJsonArray finds = cases["finds"_L1].toArray();
  ASSERT_FALSE(finds.isEmpty());
  for (const QJsonValue &find : finds) {
    SCOPED_TRACE(find["case"_L1].toString().toStdString());
    const SongRefIndex::Match match = index.Find(SongRef::FromJson(find["song"_L1].toObject()));
    const QString result = match.result == Result::Found ? u"found"_s : match.result == Result::Missing ? u"missing"_s : u"ambiguous"_s;
    EXPECT_EQ(find["result"_L1].toString(), result);
    EXPECT_EQ(find["id"_L1].toInteger(-1), match.id);
    QJsonArray candidates;
    for (const qint64 id : match.candidates) candidates << id;
    EXPECT_EQ(find["candidates"_L1].toArray(), candidates);
  }

  const QJsonArray file_ends = cases["file_ends"_L1].toArray();
  ASSERT_FALSE(file_ends.isEmpty());
  for (const QJsonValue &file_end : file_ends) EXPECT_EQ(file_end[1].toString(), SongRef::FileEnd(file_end[0].toString()));

  const QJsonArray documents = cases["documents"_L1].toArray();
  ASSERT_FALSE(documents.isEmpty());
  for (const QJsonValue &entry : documents) {
    SCOPED_TRACE(entry["case"_L1].toString().toStdString());
    SyncDocument document;
    const DecodeResult decoded = SyncDocument::Decode(entry["data"_L1].toString().toUtf8(), kDeviceB, kFormat, 1, &document);
    const QString result = decoded == DecodeResult::Success ? u"success"_s : decoded == DecodeResult::TooNew ? u"too_new"_s : decoded == DecodeResult::OtherDevice ? u"other_device"_s : u"damaged"_s;
    EXPECT_EQ(entry["result"_L1].toString(), result);
    if (decoded == DecodeResult::Success) {
      EXPECT_EQ(entry["seq"_L1].toInteger(-1), document.seq);
    }
  }

}

TEST(SyncStateTest, ReservesSeqs) {

  QTemporaryDir dir;
  const QString filename = dir.filePath(u"sub/state.db"_s);
  const QByteArray hash_a = SyncDocument::ContentHash(MakeDocument(0, u"a"_s).content);
  const QByteArray hash_b = SyncDocument::ContentHash(MakeDocument(0, u"b"_s).content);
  QString error;
  {
    SyncState state(filename);
    ASSERT_TRUE(state.Open(&error)) << error.toStdString();
    EXPECT_EQ(1, state.ReserveSeq(kName, hash_a));
    EXPECT_EQ(1, state.ReserveSeq(kName, hash_a));
    EXPECT_EQ(2, state.ReserveSeq(kName, hash_b));
    EXPECT_EQ(1, state.ReserveSeq(u"other"_s, hash_b));
    EXPECT_TRUE(state.SetValue(u"x"_s, QString()));
    EXPECT_EQ(QString(), state.Value(u"x"_s, u"default"_s));
    EXPECT_EQ(u"default"_s, state.Value(u"y"_s, u"default"_s));
  }
  SyncState state(filename);
  ASSERT_TRUE(state.Open(&error)) << error.toStdString();
  EXPECT_EQ(2, state.ReserveSeq(kName, hash_b));
  EXPECT_EQ(3, state.ReserveSeq(kName, hash_a));
  EXPECT_TRUE(state.ForgetSeqs());
  EXPECT_EQ(1, state.ReserveSeq(kName, hash_a));

}

TEST(SyncStateTest, UpdatesSchemas) {

  QTemporaryDir dir;
  QString error;
  SyncState state(dir.filePath(u"state.db"_s));
  ASSERT_TRUE(state.Open(&error)) << error.toStdString();
  const QStringList step1 = QStringList() << u"CREATE TABLE a (x INTEGER)"_s;
  const QStringList step2 = QStringList() << u"ALTER TABLE a ADD COLUMN y INTEGER"_s;
  const QStringList broken = QStringList() << u"CREATE TABLE b (x INTEGER)"_s << u"NO SQL"_s;
  EXPECT_TRUE(state.EnsureSchema(u"a"_s, {step1}, &error)) << error.toStdString();
  EXPECT_TRUE(state.EnsureSchema(u"a"_s, {step1}, &error)) << error.toStdString();
  EXPECT_FALSE(state.EnsureSchema(u"a"_s, {step1, broken}, &error));
  EXPECT_TRUE(state.EnsureSchema(u"a"_s, {step1, step2}, &error)) << error.toStdString();
  EXPECT_FALSE(state.EnsureSchema(u"a"_s, {step1}, &error));
  QSqlQuery q(state.db());
  EXPECT_TRUE(q.exec(u"SELECT y FROM a"_s));
  // The broken step left nothing behind.
  EXPECT_FALSE(q.exec(u"SELECT x FROM b"_s));

}

class SyncSongsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    QString error;
    ASSERT_TRUE(state_.Open(&error)) << error.toStdString();
    ASSERT_TRUE(songs_.Load(&error)) << error.toStdString();
  }

  QTemporaryDir dir_;
  SyncState state_{dir_.filePath(u"state.db"_s)};
  SyncSongs songs_{&state_};
};

TEST_F(SyncSongsTest, RemembersEarlierKeysAndFiles) {

  const Song song = MakeSong(1, u"/a/album/01.mp3"_s, u"One"_s);
  bool changed = false;
  const qint64 id = songs_.Observe(song, &changed);
  ASSERT_NE(-1, id);
  EXPECT_TRUE(changed);
  EXPECT_EQ(id, songs_.Observe(song, &changed));
  EXPECT_FALSE(changed);

  const Song retagged = MakeSong(1, u"/a/album/01.mp3"_s, u"Uno"_s);
  EXPECT_EQ(id, songs_.Observe(retagged, &changed));
  EXPECT_TRUE(changed);
  const Song renamed = MakeSong(1, u"/a/album/uno.mp3"_s, u"Uno"_s);
  EXPECT_EQ(id, songs_.Observe(renamed));

  // Also after a restart.
  SyncSongs loaded(&state_);
  QString error;
  ASSERT_TRUE(loaded.Load(&error)) << error.toStdString();
  const SyncSongs::Entry entry = loaded.entry(id);
  EXPECT_EQ(QStringList() << WorkKey::MetaKey(retagged) << WorkKey::MetaKey(song), entry.ref.keys);
  EXPECT_EQ(QStringList() << u"album/uno.mp3"_s << u"album/01.mp3"_s, entry.ref.files);
  EXPECT_EQ(32, entry.uid.length());
  EXPECT_EQ(id, loaded.IdOf(renamed));
  EXPECT_EQ(-1, loaded.IdOf(song));

  // A device with the old tags finds it, and is found.
  EXPECT_EQ(id, loaded.Find(SongRef::FromSong(song)).id);
  SongRefIndex other;
  other.Set(5, SongRef::FromSong(song));
  EXPECT_EQ(5, other.Find(entry.ref).id);

}

TEST_F(SyncSongsTest, KeepsMissingSongs) {

  const Song song = MakeSong(1, u"/a/album/01.mp3"_s, u"One"_s);
  const qint64 id = songs_.Observe(song);
  songs_.Remove(song);
  EXPECT_FALSE(songs_.entry(id).is_present());
  EXPECT_EQ(Result::Missing, songs_.Find(SongRef::FromSong(song)).result);

  // SQLite gives the id of the deleted song to another one.
  const Song other = MakeSong(1, u"/a/album/02.mp3"_s, u"Two"_s, 99000);
  const qint64 other_id = songs_.Observe(other);
  EXPECT_NE(id, other_id);

  // Back at another place, with another id.
  const Song back = MakeSong(7, u"/b/x/y.mp3"_s, u"One"_s);
  EXPECT_EQ(id, songs_.Observe(back));
  EXPECT_TRUE(songs_.entry(id).is_present());
  EXPECT_EQ(id, songs_.Find(SongRef::FromSong(song)).id);

}

TEST_F(SyncSongsTest, TellsAReplacedFileFromARetaggedOne) {

  const qint64 id = songs_.Observe(MakeSong(1, u"/a/album/01.mp3"_s, u"One"_s));
  // Another song with the same file name and the same collection id, but another length.
  const qint64 other_id = songs_.Observe(MakeSong(1, u"/a/album/01.mp3"_s, u"Other"_s, 300000));
  EXPECT_NE(id, other_id);
  EXPECT_FALSE(songs_.entry(id).is_present());
  // The first song is found again when it's somewhere else.
  EXPECT_EQ(id, songs_.Observe(MakeSong(2, u"/a/album/01b.mp3"_s, u"One"_s)));
  // An id of a song that wasn't reported as deleted.
  const qint64 third_id = songs_.Observe(MakeSong(2, u"/a/album/03.mp3"_s, u"Three"_s));
  EXPECT_NE(id, third_id);
  EXPECT_FALSE(songs_.entry(id).is_present());

}

TEST_F(SyncSongsTest, KeepsTheSongsOfACueSheetApart) {

  Song one = MakeSong(1, u"/a/album/all.flac"_s, u"One"_s);
  one.set_cue_path(u"/a/album/all.cue"_s);
  one.set_beginning_nanosec(0);
  one.set_length_nanosec(100 * kNsecPerSec);
  Song two = MakeSong(2, u"/a/album/all.flac"_s, u"Two"_s, 100000, u"Band"_s, u"Album"_s, 2);
  two.set_cue_path(u"/a/album/all.cue"_s);
  two.set_beginning_nanosec(100 * kNsecPerSec);
  two.set_length_nanosec(100 * kNsecPerSec);
  const qint64 id_one = songs_.Observe(one);
  const qint64 id_two = songs_.Observe(two);
  EXPECT_NE(id_one, id_two);
  EXPECT_EQ(id_one, songs_.IdOf(one));
  EXPECT_EQ(id_two, songs_.IdOf(two));
  EXPECT_EQ(id_two, songs_.Find(SongRef::FromSong(two)).id);

}

TEST_F(SyncSongsTest, HandlesLargeCollections) {

  constexpr int kCount = 50000;
  SongList songs;
  for (int i = 1; i <= kCount; ++i) songs << MakeSong(i, u"/music/artist %1/album/%2.mp3"_s.arg(i / 100).arg(i), u"Title %1"_s.arg(i), 180000 + i, u"Artist %1"_s.arg(i / 100), u"Album"_s, i % 100);

  {
    SyncState::Transaction transaction(state_);
    songs_.RemoveAllExcept(songs);
    for (const Song &song : std::as_const(songs)) ASSERT_NE(-1, songs_.Observe(song));
    ASSERT_TRUE(transaction.Commit());
  }
  for (const Song &song : std::as_const(songs)) songs_.Observe(song);
  SyncSongs loaded(&state_);
  QString error;
  ASSERT_TRUE(loaded.Load(&error)) << error.toStdString();
  for (const Song &song : std::as_const(songs)) ASSERT_EQ(Result::Found, loaded.Find(SongRef::FromSong(song)).result);
  EXPECT_EQ(kCount, loaded.ids().count());

}

class SyncDocumentTest : public ::testing::TestWithParam<bool> {
 protected:
  void SetUp() override {
    QString error;
    ASSERT_TRUE(folder_.Create(GetParam() ? u"passphrase"_s : QString(), &identity_, &error)) << error.toStdString();
  }

  WriteResult Write(const QString &device_id, const SyncDocument &document) {
    QString error;
    const WriteResult result = document.WriteOwn(folder_, device_id, identity_, u"test"_s, &error);
    EXPECT_EQ(result == WriteResult::Error, !error.isEmpty()) << error.toStdString();
    return result;
  }

  QTemporaryDir dir_;
  SyncFolder folder_{dir_.path()};
  QByteArray identity_;
};

INSTANTIATE_TEST_SUITE_P(PlainAndEncrypted, SyncDocumentTest, ::testing::Bool());

TEST_P(SyncDocumentTest, WritesOnlyChanges) {

  EXPECT_EQ(WriteResult::Written, Write(kDeviceA, MakeDocument(1, u"a"_s)));
  EXPECT_EQ(WriteResult::Unchanged, Write(kDeviceA, MakeDocument(1, u"a"_s)));
  EXPECT_EQ(WriteResult::Unchanged, Write(kDeviceA, MakeDocument(2, u"a"_s)));
  EXPECT_EQ(WriteResult::Written, Write(kDeviceA, MakeDocument(2, u"b"_s)));

  QFile file(folder_.DeviceFile(kDeviceA, kName));
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(GetParam(), !file.readAll().contains(kFormat.toLatin1()));
  file.close();

  // A damaged file is written again.
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write("damaged");
  file.close();
  EXPECT_EQ(WriteResult::Written, Write(kDeviceA, MakeDocument(2, u"b"_s)));

}

TEST_P(SyncDocumentTest, NoticesACopiedProfile) {

  EXPECT_EQ(WriteResult::Written, Write(kDeviceA, MakeDocument(5, u"original"_s)));
  // The copy, or the restored backup, knows less.
  EXPECT_EQ(WriteResult::Copied, Write(kDeviceA, MakeDocument(4, u"copy"_s)));
  // Both changed something since the copy.
  EXPECT_EQ(WriteResult::Copied, Write(kDeviceA, MakeDocument(5, u"copy"_s)));
  EXPECT_EQ(WriteResult::Written, Write(kDeviceA, MakeDocument(6, u"original 2"_s)));

}

TEST_P(SyncDocumentTest, ReadsOtherDevices) {

  ASSERT_EQ(WriteResult::Written, Write(kDeviceA, MakeDocument(1, u"a"_s)));
  ASSERT_EQ(WriteResult::Written, Write(kDeviceB, MakeDocument(3, u"b"_s)));

  SyncDocument::FileStamps stamps;
  const QStringList names = QStringList() << kName << u"test-1"_s;
  const auto read = [&]() { return SyncDocument::ReadOthers(folder_, kDeviceA, identity_, names, kFormat, 1, &stamps); };
  QList<SyncDocument::RemoteFile> files = read();
  ASSERT_EQ(1, files.count());
  EXPECT_EQ(kDeviceB, files[0].device_id);
  EXPECT_EQ(DecodeResult::Success, files[0].result);
  EXPECT_EQ(kName, files[0].document.name);
  EXPECT_EQ(3, files[0].document.seq);
  EXPECT_EQ(MakeDocument(3, u"b"_s).content, files[0].document.content);

  // Nothing new, then something new.
  EXPECT_TRUE(read().isEmpty());
  ASSERT_EQ(WriteResult::Written, Write(kDeviceB, MakeDocument(4, u"longer"_s)));
  EXPECT_EQ(1, read().count());

  // A file that needs a newer version is reported every time, and never replaced by its own device.
  SyncDocument newer = MakeDocument(5, u"newer"_s);
  newer.version = 2;
  newer.min_reader_version = 2;
  ASSERT_EQ(WriteResult::Written, Write(kDeviceB, newer));
  for (int i = 0; i < 2; ++i) {
    files = read();
    ASSERT_EQ(1, files.count());
    EXPECT_EQ(DecodeResult::TooNew, files[0].result);
    EXPECT_FALSE(files[0].error.isEmpty());
  }
  EXPECT_EQ(WriteResult::Error, Write(kDeviceB, MakeDocument(6, u"older version"_s)));

  // A file of another device.
  ASSERT_TRUE(QFile::remove(folder_.DeviceFile(kDeviceB, kName)));
  ASSERT_TRUE(QFile::copy(folder_.DeviceFile(kDeviceA, kName), folder_.DeviceFile(kDeviceB, kName)));
  files = read();
  ASSERT_EQ(1, files.count());
  EXPECT_EQ(DecodeResult::OtherDevice, files[0].result);

}

TEST_P(SyncDocumentTest, LeavesResumePositionsAlone) {

  ASSERT_EQ(WriteResult::Written, Write(kDeviceB, MakeDocument(1, u"b"_s)));
  // A device folder without resume.json is no error for the resume positions.
  EXPECT_TRUE(folder_.ReadOtherDevices(kDeviceA, identity_).isEmpty());
  QString error;
  EXPECT_TRUE(folder_.WriteOwnDevice(kDeviceB, QList<ResumeRecord>(), identity_, u"test"_s, nullptr, &error)) << error.toStdString();
  const QList<SyncFolder::DeviceRecords> devices = folder_.ReadOtherDevices(kDeviceA, identity_);
  ASSERT_EQ(1, devices.count());
  EXPECT_TRUE(devices[0].error.isEmpty());

}

TEST(SyncFolderNameTest, ChecksFileNames) {

  EXPECT_TRUE(SyncFolder::IsValidFileName(u"titles-0"_s));
  EXPECT_TRUE(SyncFolder::IsValidFileName(u"tags-ack"_s));
  const QStringList invalid_names = QStringList() << QString() << u"../x"_s << u"a/b"_s << u"a.b"_s << u"-a"_s << u"A"_s << u"a\n"_s;
  for (const QString &name : invalid_names) {
    EXPECT_FALSE(SyncFolder::IsValidFileName(name)) << name.toStdString();
  }

}

class SyncSongTrackerTest : public ::testing::Test {
 protected:
  void SetUp() override {
    QString error;
    ASSERT_TRUE(state_.Open(&error)) << error.toStdString();
    ASSERT_TRUE(songs_.Load(&error)) << error.toStdString();
    database_ = std::make_shared<MemoryDatabase>(nullptr);
    backend_ = std::make_shared<CollectionBackend>();
    backend_->Init(database_, nullptr, Song::Source::Collection, u"songs"_s, u"directories"_s, u"subdirectories"_s);
    backend_->AddDirectory(u"/a"_s);
  }

  void TearDown() override {
    backend_->Close();
    database_->Close();
  }

  QTemporaryDir dir_;
  SyncState state_{dir_.filePath(u"state.db"_s)};
  SyncSongs songs_{&state_};
  SharedPtr<Database> database_;
  SharedPtr<CollectionBackend> backend_;
};

TEST_F(SyncSongTrackerTest, FollowsTheCollection) {

  backend_->AddOrUpdateSongs(SongList() << MakeSong(-1, u"/a/album/01.mp3"_s, u"One"_s) << MakeSong(-1, u"/a/album/02.mp3"_s, u"Two"_s));
  SyncSongTracker tracker(&songs_, &state_, backend_);
  QSignalSpy ready_spy(&tracker, &SyncSongTracker::Ready);
  QSignalSpy updated_spy(&tracker, &SyncSongTracker::SongsUpdated);
  tracker.Start();
  ASSERT_TRUE(ready_spy.wait());
  EXPECT_EQ(2, songs_.ids().count());

  // New tags for the first song.
  Song song = backend_->GetSongByUrl(QUrl::fromLocalFile(u"/a/album/01.mp3"_s));
  ASSERT_TRUE(song.is_valid());
  const qint64 id = tracker.IdFor(song);
  const QString old_key = WorkKey::MetaKey(song);
  song.set_title(u"Uno"_s);
  updated_spy.clear();
  backend_->AddOrUpdateSongs(SongList() << song);
  ASSERT_TRUE(updated_spy.wait(10000));
  EXPECT_EQ(QList<qint64>() << id, updated_spy.first().first().value<QList<qint64>>());
  EXPECT_EQ(QStringList() << WorkKey::MetaKey(song) << old_key, songs_.entry(id).ref.keys);

  // New tags and a new file name right after each other, as the tag editor does it.
  const QString uno_key = WorkKey::MetaKey(song);
  song.set_title(u"Un"_s);
  backend_->AddOrUpdateSongs(SongList() << song);
  song.set_url(QUrl::fromLocalFile(u"/a/album/uno.mp3"_s));
  backend_->AddOrUpdateSongs(SongList() << song);
  updated_spy.clear();
  ASSERT_TRUE(updated_spy.wait(10000));
  EXPECT_EQ(2, songs_.ids().count());
  EXPECT_EQ(id, songs_.IdOf(song));
  EXPECT_EQ(QStringList() << WorkKey::MetaKey(song) << uno_key << old_key, songs_.entry(id).ref.keys);

  // Both at once, so no key and no file name is known.
  song.set_title(u"Eins"_s);
  song.set_url(QUrl::fromLocalFile(u"/a/album/eins.mp3"_s));
  updated_spy.clear();
  backend_->AddOrUpdateSongs(SongList() << song);
  ASSERT_TRUE(updated_spy.wait(10000));
  EXPECT_EQ(2, songs_.ids().count());
  EXPECT_EQ(id, songs_.IdOf(song));
  song.set_title(u"Un"_s);
  song.set_url(QUrl::fromLocalFile(u"/a/album/uno.mp3"_s));
  updated_spy.clear();
  backend_->AddOrUpdateSongs(SongList() << song);
  ASSERT_TRUE(updated_spy.wait(10000));

  // Moved by another program: added first, deleted afterwards.
  updated_spy.clear();
  backend_->AddOrUpdateSongs(SongList() << MakeSong(-1, u"/a/moved/01.mp3"_s, u"Un"_s));
  backend_->DeleteSongs(SongList() << song);
  ASSERT_TRUE(updated_spy.wait(10000));
  EXPECT_EQ(2, songs_.ids().count());
  EXPECT_EQ(id, songs_.IdOf(backend_->GetSongByUrl(QUrl::fromLocalFile(u"/a/moved/01.mp3"_s))));
  EXPECT_EQ(QStringList() << u"moved/01.mp3"_s << u"album/uno.mp3"_s << u"album/eins.mp3"_s << u"album/01.mp3"_s, songs_.entry(id).ref.files);

  // Stopped, and changed in the meantime.
  tracker.Stop();
  Song two = backend_->GetSongByUrl(QUrl::fromLocalFile(u"/a/album/02.mp3"_s));
  const qint64 id_two = songs_.IdOf(two);
  two.set_title(u"Due"_s);
  backend_->AddOrUpdateSongs(SongList() << two);
  ready_spy.clear();
  tracker.Start();
  ASSERT_TRUE(ready_spy.wait());
  EXPECT_EQ(2, songs_.entry(id_two).ref.keys.count());

}

namespace {

class FakeJob : public SyncJob {
 public:
  explicit FakeJob(const SyncDocument &document) : document_(document) {}
  bool Run(const SyncFolder &folder, const Context &context, QString *error) override {
    files = SyncDocument::ReadOthers(folder, context.device_id, context.identity, QStringList() << kName, kFormat, 1, nullptr);
    return RunOnQuit(folder, context, error);
  }
  bool RunOnQuit(const SyncFolder &folder, const Context &context, QString *error) override {
    const WriteResult result = document_.WriteOwn(folder, context.device_id, context.identity, context.app, error);
    profile_copied = result == WriteResult::Copied;
    return result != WriteResult::Error;
  }
  QList<SyncDocument::RemoteFile> files;

 private:
  SyncDocument document_;
};

class FakeModule : public SyncModule {
 public:
  void Init(const SyncServices &services) override { services_ = services; }
  bool enabled() const override { return enabled_; }
  bool uses_songs() const override { return true; }
  bool StateOpened(QString *error) override {
    return services_.state->EnsureSchema(u"fake"_s, {{u"CREATE TABLE fake (id INTEGER)"_s}}, error);
  }
  SyncTimestamp LatestTimestamp() const override { return SyncTimestamp(); }
  void DeviceIdChanged(const QString &device_id) override { new_device_id_ = device_id; }
  SharedPtr<SyncJob> CreateJob() override {
    SyncDocument document = MakeDocument(0, value_);
    document.seq = services_.state->ReserveSeq(kName, SyncDocument::ContentHash(document.content));
    return std::make_shared<FakeJob>(document);
  }
  void Finish(SharedPtr<SyncJob> job, int *other_devices, QStringList *errors) override {
    Q_UNUSED(errors)
    const FakeJob &fake_job = static_cast<const FakeJob&>(*job);
    *other_devices = std::max(*other_devices, static_cast<int>(fake_job.files.count()));
    ++finished_;
  }

  SyncServices services_;
  bool enabled_ = true;
  QString value_ = u"first"_s;
  QString new_device_id_;
  int finished_ = 0;
};

}  // namespace

TEST_F(SyncSongTrackerTest, RunsModules) {

  backend_->AddOrUpdateSongs(SongList() << MakeSong(-1, u"/a/album/01.mp3"_s, u"One"_s));
  QTemporaryDir folder_dir;
  SharedPtr<ResumeStore> store = std::make_shared<ResumeStore>(dir_.filePath(u"resume.json"_s));
  store->SetDeviceId(kDeviceA);
  ResumeSync sync(store, nullptr, backend_);
  FakeModule *module = new FakeModule;
  sync.AddModule(module);
  sync.Init();
  EXPECT_EQ(ResumeSync::State::Off, sync.state());
  EXPECT_FALSE(module->services_.state->is_open());

  // The resume positions are synced at once, the module after the collection was read.
  sync.Setup(folder_dir.path(), QString());
  const auto wait_for = [](const std::function<bool()> &condition) {
    // When the collection is ready during a sync, the next one is 10 seconds later.
    for (int i = 0; i < 2000 && !condition(); ++i) QTest::qWait(10);
    return condition();
  };
  ASSERT_TRUE(wait_for([&]() { return module->finished_ == 1 && sync.state() == ResumeSync::State::Idle; })) << sync.last_error().toStdString();
  SyncFolder folder(folder_dir.path());
  QString error;
  ASSERT_TRUE(folder.Open(&error)) << error.toStdString();
  EXPECT_TRUE(folder.HasDeviceFile(kDeviceA, kName));
  EXPECT_TRUE(folder.HasDeviceFile(kDeviceA, u"resume"_s));
  EXPECT_EQ(1, module->services_.songs->ids().count());

  // The original of this profile writes on, here it's a copy: a new device id, the files of the old one stay.
  ASSERT_EQ(WriteResult::Written, MakeDocument(50, u"original"_s).WriteOwn(folder, kDeviceA, QByteArray(), u"test"_s, &error)) << error.toStdString();
  module->value_ = u"copy"_s;
  sync.SyncNow();
  ASSERT_TRUE(wait_for([&]() { return module->finished_ == 2 && sync.state() == ResumeSync::State::Idle; })) << sync.last_error().toStdString();
  const QString device_id = store->device_id();
  EXPECT_NE(kDeviceA, device_id);
  EXPECT_TRUE(SyncClock::IsValidDeviceId(device_id));
  EXPECT_EQ(device_id, module->new_device_id_);
  EXPECT_EQ(device_id, module->services_.clock->Now().device());
  EXPECT_TRUE(folder.HasDeviceFile(device_id, kName));
  EXPECT_EQ(1, sync.other_devices());
  Settings s;
  s.beginGroup(SpokenWorksSettings::kSettingsGroup);
  EXPECT_EQ(device_id, s.value(SpokenWorksSettings::kDeviceId).toString());
  s.endGroup();
  SyncDocument original;
  QByteArray data;
  ASSERT_TRUE(folder.ReadDeviceFile(kDeviceA, kName, QByteArray(), &data, &error)) << error.toStdString();
  ASSERT_EQ(DecodeResult::Success, SyncDocument::Decode(data, kDeviceA, kFormat, 1, &original));
  EXPECT_EQ(50, original.seq);

  // Turned off: only the resume positions are synced.
  module->enabled_ = false;
  Q_EMIT module->EnabledChanged();
  EXPECT_FALSE(module->services_.song_tracker->ready());
  sync.SyncNow();
  ASSERT_TRUE(wait_for([&]() { return sync.state() == ResumeSync::State::Idle; }));
  EXPECT_EQ(2, module->finished_);
  sync.Disable();
  EXPECT_EQ(ResumeSync::State::Off, sync.state());

}
