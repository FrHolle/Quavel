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
#include <vector>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include "collection/collectionbackend.h"
#include "constants/timeconstants.h"
#include "core/memorydatabase.h"
#include "core/song.h"
#include "includes/shared_ptr.h"
#include "sync/syncdocument.h"
#include "sync/syncfolder.h"
#include "sync/syncsongs.h"
#include "sync/syncsongtracker.h"
#include "sync/syncstate.h"
#include "sync/titlestats.h"
#include "sync/titlesyncmodule.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=returning-void-expression

namespace {

const QString kDeviceA = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
const QString kDeviceB = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
const QString kPhone = u"cccccccccccccccccccccccccccccccc"_s;

QJsonObject SharedCases() {
  QFile file(QStringLiteral(STRAWBERRYTAG_SYNC_DATA_DIR) + u"/title-stats.json"_s);
  if (!file.open(QIODevice::ReadOnly)) return QJsonObject();
  return QJsonDocument::fromJson(file.readAll()).object();
}

Song MakeSong(const QString &title, const int track) {
  Song song(Song::Source::Collection);
  song.Init(title, u"Band"_s, u"Album"_s, 182000 * kNsecPerMsec);
  song.set_track(track);
  song.set_directory_id(1);
  song.set_url(QUrl::fromLocalFile(u"/a/album/%1.mp3"_s.arg(track)));
  song.set_filetype(Song::FileType::MPEG);
  song.set_valid(true);
  song.set_mtime(1);
  song.set_ctime(1);
  song.set_filesize(1);
  return song;
}

bool WaitFor(const std::function<bool()> &condition) {
  for (int i = 0; i < 1000 && !condition(); ++i) QTest::qWait(5);
  return condition();
}

// One computer with its own collection. The steps of ResumeSync are made by hand, so the order of everything is known.
class Computer {
 public:
  Computer(const QString &device_id, const QString &folder) : clock(device_id, [this]() { return now; }), folder_(folder) {
    database = std::make_shared<MemoryDatabase>(nullptr);
    backend = std::make_shared<CollectionBackend>();
    backend->Init(database, nullptr, Song::Source::Collection, u"songs"_s, u"directories"_s, u"subdirectories"_s);
    backend->AddDirectory(u"/a"_s);
  }
  ~Computer() {
    Stop();
    backend->Close();
    database->Close();
  }

  void Start(const bool ratings = true, const bool plays = true) {
    state = std::make_unique<SyncState>(dir.filePath(u"state.db"_s));
    songs = std::make_unique<SyncSongs>(&*state);
    tracker = std::make_unique<SyncSongTracker>(&*songs, &*state, backend);
    module = std::make_unique<TitleSyncModule>(backend);
    SyncServices services;
    services.clock = &clock;
    services.state = &*state;
    services.songs = &*songs;
    services.song_tracker = &*tracker;
    module->Init(services);
    module->SetOptions(ratings, plays, false);
    QString error;
    ASSERT_TRUE(state->Open(&error) && songs->Load(&error) && module->StateOpened(&error)) << error.toStdString();
    tracker->Start();
    ASSERT_TRUE(WaitFor([this]() { return tracker->ready(); }));
  }

  void Stop() {
    module.reset();
    tracker.reset();
    songs.reset();
    state.reset();
  }

  // Returns whether the profile was copied.
  bool Sync() {
    now += 1000;
    SharedPtr<SyncJob> job = module->CreateJob();
    SyncJob::Context context;
    context.device_id = clock.device_id();
    context.app = u"test"_s;
    QString error;
    EXPECT_TRUE(job->Run(folder_, context, &error)) << error.toStdString();
    if (job->profile_copied) return true;
    int devices = 0;
    QStringList errors;
    module->Finish(job, &devices, &errors);
    EXPECT_TRUE(errors.isEmpty()) << errors.join(u' ').toStdString();
    Settle();
    return false;
  }

  void Join() {
    Sync();
    EXPECT_TRUE(module->preview().is_valid());
    module->Confirm();
    Settle();
    Sync();
  }

  // The updates of the collection are queued.
  static void Settle() {
    for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
  }

  void Add(const QString &title, const int track, const int playcount = 0, const float rating = -1.0F) {
    Song song = MakeSong(title, track);
    song.set_playcount(static_cast<uint>(playcount));
    song.set_rating(rating);
    backend->AddOrUpdateSongs(SongList() << song);
  }

  Song song(const int track) const { return backend->GetSongByUrl(QUrl::fromLocalFile(u"/a/album/%1.mp3"_s.arg(track))); }
  void Play(const int track, const int times = 1) {
    for (int i = 0; i < times; ++i) backend->IncrementPlayCount(song(track).id());
    Settle();
  }
  void Rate(const int track, const float rating) {
    now += 10;
    backend->UpdateSongRating(song(track).id(), rating);
    Settle();
  }

  qint64 now = 1798812000000;
  SyncClock clock;
  QTemporaryDir dir;
  SyncFolder folder_;
  SharedPtr<Database> database;
  SharedPtr<CollectionBackend> backend;
  std::unique_ptr<SyncState> state;
  std::unique_ptr<SyncSongs> songs;
  std::unique_ptr<SyncSongTracker> tracker;
  std::unique_ptr<TitleSyncModule> module;
};

}  // namespace

// The same file as in the Android tests (TitleStatsTest.kt), both apps have to come to the same results.
TEST(TitleStatsTest, SharedCases) {

  const QJsonObject cases = SharedCases();
  const QJsonObject song{{"k"_L1, QJsonArray() << u"meta:a|b|0|1|c|10"_s}};

  const QJsonArray ratings = cases["ratings"_L1].toArray();
  ASSERT_FALSE(ratings.isEmpty());
  for (const QJsonValue &entry : ratings) {
    SCOPED_TRACE(entry["case"_L1].toString().toStdString());
    QList<TitleStats::Rating> list;
    const QJsonArray values = entry["ratings"_L1].toArray();
    for (const QJsonValue &value : values) {
      const TitleStats::Record record = TitleStats::Record::FromJson({{"id"_L1, kDeviceA}, {"song"_L1, song}, {"rating"_L1, value}});
      ASSERT_TRUE(record.rating.is_set());
      list << record.rating;
    }
    EXPECT_FLOAT_EQ(static_cast<float>(entry["result"_L1].toDouble(0.0)), TitleStats::MergeRatings(list).value);
    std::reverse(list.begin(), list.end());
    EXPECT_FLOAT_EQ(static_cast<float>(entry["result"_L1].toDouble(0.0)), TitleStats::MergeRatings(list).value);
  }

  const QJsonArray plays = cases["plays"_L1].toArray();
  ASSERT_FALSE(plays.isEmpty());
  for (const QJsonValue &entry : plays) {
    SCOPED_TRACE(entry["case"_L1].toString().toStdString());
    QList<TitleStats::Plays> list;
    const QJsonArray values = entry["plays"_L1].toArray();
    for (const QJsonValue &value : values) {
      const TitleStats::Record record = TitleStats::Record::FromJson({{"id"_L1, kDeviceA}, {"song"_L1, song}, {"plays"_L1, value}});
      ASSERT_TRUE(record.has_plays);
      list << record.plays;
    }
    const TitleStats::Totals totals = TitleStats::MergePlays(list);
    EXPECT_EQ(entry["result"_L1].toArray(), QJsonArray() << totals.plays << totals.skips << totals.last_played);
  }

  const QJsonArray records = cases["records"_L1].toArray();
  ASSERT_FALSE(records.isEmpty());
  for (const QJsonValue &entry : records) {
    SCOPED_TRACE(entry["case"_L1].toString().toStdString());
    const TitleStats::Record record = TitleStats::Record::FromJson(entry["record"_L1].toObject());
    EXPECT_EQ(entry["valid"_L1].toBool(), record.is_valid());
    EXPECT_EQ(entry["rating"_L1].toBool(), record.rating.is_set());
    EXPECT_EQ(entry["plays"_L1].toBool(), record.has_plays);
    if (entry["case"_L1].toString() == "complete"_L1) {
      EXPECT_EQ(entry["record"_L1].toObject(), record.ToJson());
    }
  }

}

class TitleSyncTest : public ::testing::Test {
 protected:
  void SetUp() override {
    QString error;
    SyncFolder folder(folder_.path());
    ASSERT_TRUE(folder.Create(QString(), nullptr, &error)) << error.toStdString();
  }

  // What a phone writes: it has only counted plays.
  void WritePhone(const qint64 seq, const QString &title, const int track, const qint64 count, const QJsonValue &rating = QJsonValue(), const qint64 rating_ms = 0) {
    TitleStats::Record record;
    record.uid = u"0123456789abcdef0123456789abcdef"_s;
    record.song = SongRef::FromSong(MakeSong(title, track));
    record.has_plays = true;
    record.plays.count = count;
    record.plays.last_played = count > 0 ? 1798812000 : 0;
    if (rating_ms > 0) {
      record.rating.value = static_cast<float>(rating.toDouble(0.0));
      record.rating.time = SyncTimestamp(rating_ms, 0, kPhone);
    }
    SyncDocument document;
    document.name = u"titles-0"_s;
    document.format = QLatin1String(TitleStats::kFormat);
    document.seq = seq;
    document.content["kind"_L1] = u"phone"_s;
    document.content["records"_L1] = QJsonArray() << record.ToJson();
    QString error;
    ASSERT_EQ(SyncDocument::WriteResult::Written, document.WriteOwn(SyncFolder(folder_.path()), kPhone, QByteArray(), u"test"_s, &error)) << error.toStdString();
  }

  QTemporaryDir folder_;
};

TEST_F(TitleSyncTest, AsksBeforeChangingAnything) {

  Computer computer(kDeviceA, folder_.path());
  computer.Add(u"One"_s, 1, 12, 0.8F);
  computer.Add(u"Two"_s, 2, 3);
  WritePhone(1, u"One"_s, 1, 5, 0.4, computer.now - 1000);
  computer.Start();
  computer.Sync();
  const TitleSyncModule::Preview preview = computer.module->preview();
  EXPECT_TRUE(preview.ratings);
  EXPECT_TRUE(preview.plays);
  EXPECT_EQ(1, preview.ratings_in);
  EXPECT_EQ(1, preview.ratings_out);
  EXPECT_EQ(1, preview.plays_in);
  EXPECT_EQ(2, preview.plays_out);
  EXPECT_EQ(12U, computer.song(1).playcount());
  EXPECT_FLOAT_EQ(0.8F, computer.song(1).rating());
  EXPECT_TRUE(SyncFolder(folder_.path()).OtherDevices(kPhone).isEmpty());

  // Played while it waits: it's in the number from before.
  computer.Play(1);
  computer.Join();
  EXPECT_EQ(18U, computer.song(1).playcount());
  EXPECT_EQ(3U, computer.song(2).playcount());
  EXPECT_FLOAT_EQ(0.4F, computer.song(1).rating());
  EXPECT_FALSE(computer.module->preview().is_valid());

}

TEST_F(TitleSyncTest, AddsThePlaysOfAllDevices) {

  Computer a(kDeviceA, folder_.path());
  Computer b(kDeviceB, folder_.path());
  a.Add(u"One"_s, 1, 12);
  b.Add(u"One"_s, 1, 30);
  a.Start();
  a.Join();
  a.Play(1, 2);
  EXPECT_EQ(14U, a.song(1).playcount());
  a.Sync();
  b.Start();
  b.Join();
  // The higher number from before is used, 2 plays of it can be those of the other computer.
  EXPECT_EQ(30U, b.song(1).playcount());
  b.Play(1);
  b.Sync();
  a.Sync();
  EXPECT_EQ(31U, a.song(1).playcount());
  EXPECT_EQ(31U, b.song(1).playcount());
  // Both played it before they sync again.
  a.Play(1, 3);
  b.Play(1, 4);
  a.Sync();
  b.Sync();
  a.Sync();
  EXPECT_EQ(38U, a.song(1).playcount());
  EXPECT_EQ(38U, b.song(1).playcount());

  a.backend->IncrementSkipCount(a.song(1).id(), 0.5F);
  a.Settle();
  a.Sync();
  b.Sync();
  EXPECT_EQ(1U, b.song(1).skipcount());
  EXPECT_GT(b.song(1).lastplayed(), 0);

  // Reset on one of them, a play the other one counts later stays.
  a.now += 100000;
  b.now += 100000;
  a.backend->ResetPlayStatistics(a.song(1).id());
  a.Settle();
  EXPECT_EQ(0U, a.song(1).playcount());
  a.Sync();
  b.Sync();
  EXPECT_EQ(0U, b.song(1).playcount());
  EXPECT_EQ(0U, b.song(1).skipcount());
  b.Play(1);
  b.Sync();
  a.Sync();
  EXPECT_EQ(1U, a.song(1).playcount());

}

TEST_F(TitleSyncTest, CountsExactlyWithAPhone) {

  Computer computer(kDeviceA, folder_.path());
  computer.Add(u"One"_s, 1, 12);
  WritePhone(1, u"One"_s, 1, 5);
  computer.Start();
  computer.Join();
  EXPECT_EQ(17U, computer.song(1).playcount());
  computer.Play(1);
  WritePhone(2, u"One"_s, 1, 7);
  computer.Sync();
  EXPECT_EQ(20U, computer.song(1).playcount());
  // The same file again changes nothing, and a deleted one neither.
  computer.Sync();
  EXPECT_EQ(20U, computer.song(1).playcount());
  ASSERT_TRUE(QDir(folder_.path() + u"/Strawberrytag-Sync/devices/"_s + kPhone).removeRecursively());
  computer.Sync();
  EXPECT_EQ(20U, computer.song(1).playcount());

}

TEST_F(TitleSyncTest, TheNewestRatingWins) {

  Computer a(kDeviceA, folder_.path());
  Computer b(kDeviceB, folder_.path());
  a.Add(u"One"_s, 1, 0, 0.8F);
  b.Add(u"One"_s, 1, 0, 0.6F);
  a.Start();
  a.Join();
  b.Start();
  b.Join();
  a.Sync();
  EXPECT_FLOAT_EQ(0.8F, a.song(1).rating());
  EXPECT_FLOAT_EQ(0.8F, b.song(1).rating());

  b.now += 100000;
  b.Rate(1, 0.2F);
  b.Sync();
  a.Sync();
  EXPECT_FLOAT_EQ(0.2F, a.song(1).rating());
  // The clock of a is behind, but it has seen the newer rating.
  a.Rate(1, 1.0F);
  a.Sync();
  b.Sync();
  EXPECT_FLOAT_EQ(1.0F, b.song(1).rating());
  b.Rate(1, 0.0F);
  b.Sync();
  a.Sync();
  EXPECT_LE(a.song(1).rating(), 0.0F);

  // A device whose clock is days ahead doesn't win.
  a.Rate(1, 0.6F);
  WritePhone(1, u"One"_s, 1, 0, 0.2, a.now + 5LL * SyncClock::kMaxDriftMs);
  a.Sync();
  EXPECT_FLOAT_EQ(0.6F, a.song(1).rating());

}

TEST_F(TitleSyncTest, NoticesWhatHappenedWhileItWasOff) {

  Computer computer(kDeviceA, folder_.path());
  computer.Add(u"One"_s, 1, 12, 0.8F);
  computer.Add(u"Two"_s, 2, 4, 0.6F);
  WritePhone(1, u"One"_s, 1, 5);
  computer.Start();
  computer.Join();
  computer.Stop();

  // Played and rated without the sync, and the other song lost its numbers.
  computer.Play(1, 3);
  computer.Rate(1, 0.4F);
  computer.backend->ResetPlayStatistics(computer.song(2).id());
  computer.backend->UpdateSongRating(computer.song(2).id(), -1.0F);
  computer.now += 1000;
  computer.Start();
  computer.Sync();
  EXPECT_EQ(20U, computer.song(1).playcount());
  EXPECT_FLOAT_EQ(0.4F, computer.song(1).rating());
  EXPECT_EQ(4U, computer.song(2).playcount());
  EXPECT_FLOAT_EQ(0.6F, computer.song(2).rating());

  // Nothing is counted twice at the next start.
  computer.Stop();
  computer.Start();
  computer.Sync();
  EXPECT_EQ(20U, computer.song(1).playcount());

  // Only the play counts are turned off for a while: the others keep what was published.
  computer.module->SetOptions(true, false, false);
  computer.Play(1, 2);
  computer.Sync();
  Computer other(kDeviceB, folder_.path());
  other.Add(u"One"_s, 1);
  other.Start();
  other.Join();
  EXPECT_EQ(20U, other.song(1).playcount());
  computer.module->SetOptions(true, true, false);
  computer.Settle();
  computer.Sync();
  other.Sync();
  EXPECT_EQ(22U, computer.song(1).playcount());
  EXPECT_EQ(22U, other.song(1).playcount());

}

TEST_F(TitleSyncTest, KeepsCountsAgainstFiles) {

  Computer computer(kDeviceA, folder_.path());
  computer.Add(u"One"_s, 1, 12, 0.8F);
  computer.Start();
  computer.Join();
  QSignalSpy seen_spy(&*computer.tracker, &SyncSongTracker::SongsSeen);

  // The file has the number another computer has saved, and there's a new file with a number.
  Song song = computer.song(1);
  song.set_playcount(40);
  song.set_rating(0.2F);
  song.set_genre(u"Rock"_s);
  computer.backend->AddOrUpdateSongs(SongList() << song);
  EXPECT_EQ(40U, computer.song(1).playcount());
  WritePhone(1, u"New"_s, 3, 5);
  computer.Sync();
  EXPECT_EQ(1, computer.module->missing());
  computer.Add(u"New"_s, 3, 9, 0.6F);
  ASSERT_TRUE(seen_spy.wait(10000));
  computer.Settle();
  EXPECT_EQ(12U, computer.song(1).playcount());
  EXPECT_FLOAT_EQ(0.8F, computer.song(1).rating());
  EXPECT_EQ(9U, computer.song(3).playcount());
  EXPECT_FLOAT_EQ(0.6F, computer.song(3).rating());
  EXPECT_EQ(0, computer.module->missing());

}

TEST_F(TitleSyncTest, ACopiedProfileLosesNothing) {

  Computer a(kDeviceA, folder_.path());
  a.Add(u"One"_s, 1, 12);
  a.Start();
  a.Join();
  a.Play(1, 2);
  a.Sync();
  a.Stop();

  // The copy has the same state and device id.
  Computer copy(kDeviceA, folder_.path());
  copy.Add(u"One"_s, 1, 14);
  ASSERT_TRUE(QFile::copy(a.dir.filePath(u"state.db"_s), copy.dir.filePath(u"state.db"_s)));
  a.Start();
  a.Play(1, 3);
  a.Sync();
  copy.Start();
  copy.Play(1);
  ASSERT_TRUE(copy.Sync());
  copy.clock = SyncClock(kDeviceB, [&copy]() { return copy.now; });
  copy.state->ForgetSeqs();
  copy.module->DeviceIdChanged(kDeviceB);
  EXPECT_FALSE(copy.Sync());
  copy.Play(1, 4);
  copy.Sync();
  a.Sync();
  EXPECT_EQ(21U, copy.song(1).playcount());
  EXPECT_EQ(21U, a.song(1).playcount());

}

// Three computers that play, rate, sync and restart in any order. At the end all have the same, and no play is lost or counted twice.
TEST_F(TitleSyncTest, AlwaysEndsTheSame) {

  for (quint32 seed = 1; seed <= 12; ++seed) {
    SCOPED_TRACE(seed);
    QTemporaryDir folder_dir;
    QString error;
    ASSERT_TRUE(SyncFolder(folder_dir.path()).Create(QString(), nullptr, &error)) << error.toStdString();
    QRandomGenerator random(seed);
    std::vector<std::unique_ptr<Computer>> computers;
    const QStringList device_ids = QStringList() << kDeviceA << kDeviceB << kPhone;
    for (const QString &device_id : device_ids) {
      computers.push_back(std::make_unique<Computer>(device_id, folder_dir.path()));
      computers.back()->Add(u"One"_s, 1, 10);
      computers.back()->Add(u"Two"_s, 2);
      computers.back()->Start();
      computers.back()->Join();
    }
    uint plays[2] = {10, 0};
    for (int step = 0; step < 120; ++step) {
      Computer &computer = *computers[random.bounded(3)];
      const int track = random.bounded(1, 3);
      switch (random.bounded(6)) {
        case 0:
        case 1:
          // Without waiting for what the sync has just sent to the collection.
          computer.backend->IncrementPlayCount(computer.song(track).id());
          ++plays[track - 1];
          break;
        case 2:
          computer.Rate(track, static_cast<float>(random.bounded(0, 11)) / 10.0F);
          break;
        case 3:
          computer.Stop();
          computer.Settle();
          computer.Start();
          break;
        default:
          computer.Sync();
          break;
      }
      computer.now += random.bounded(5000);
    }
    for (int i = 0; i < 2; ++i) {
      for (const std::unique_ptr<Computer> &computer : computers) computer->Sync();
    }
    for (int track = 1; track <= 2; ++track) {
      for (const std::unique_ptr<Computer> &computer : computers) {
        EXPECT_EQ(plays[track - 1], computer->song(track).playcount());
        EXPECT_NEAR(std::max(computers[0]->song(track).rating(), 0.0F), std::max(computer->song(track).rating(), 0.0F), 0.001F);
      }
    }
  }

}

// Joining and syncing a large collection, and a single play in it only writes one file.
TEST_F(TitleSyncTest, LargeCollection) {

  constexpr int kSongs = 10000;
  Computer a(kDeviceA, folder_.path());
  Computer b(kDeviceB, folder_.path());
  SongList songs;
  for (int i = 1; i <= kSongs; ++i) {
    Song song = MakeSong(u"Title %1"_s.arg(i), i);
    song.set_playcount(static_cast<uint>(i % 7));
    song.set_rating(static_cast<float>(i % 11) / 10.0F);
    songs << song;
  }
  a.backend->AddOrUpdateSongs(songs);
  for (Song &song : songs) {
    song.set_playcount(0);
    song.set_rating(-1.0F);
  }
  b.backend->AddOrUpdateSongs(songs);

  a.Start();
  a.Join();
  b.Start();
  b.Join();
  ASSERT_TRUE(WaitFor([&b]() { return b.song(kSongs).playcount() == kSongs % 7; }));
  EXPECT_EQ(5U, b.song(5).playcount());
  EXPECT_FLOAT_EQ(0.5F, b.song(5).rating());

  QMap<QString, QDateTime> times;
  const QDir own_dir(folder_.path() + u"/Strawberrytag-Sync/devices/"_s + kDeviceA);
  const QFileInfoList before = own_dir.entryInfoList(QDir::Files);
  EXPECT_EQ(16, before.count());
  for (const QFileInfo &info : before) times.insert(info.fileName(), info.lastModified());
  QTest::qWait(20);
  a.Play(5);
  a.Sync();
  int changed = 0;
  const QFileInfoList after = own_dir.entryInfoList(QDir::Files);
  for (const QFileInfo &info : after) changed += info.lastModified() != times.value(info.fileName());
  EXPECT_EQ(1, changed);
  b.Sync();
  EXPECT_EQ(6U, b.song(5).playcount());

}
