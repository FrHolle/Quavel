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

#include <limits>

#include <QJsonObject>
#include <QString>
#include <QTemporaryDir>
#include <QUrl>

#include "constants/timeconstants.h"
#include "core/song.h"
#include "resume/resumerecord.h"
#include "resume/resumestore.h"
#include "resume/resumemanager.h"
#include "resume/workkey.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=returning-void-expression

namespace {

constexpr qint64 kDay = 24LL * 60 * 60 * 1000;
constexpr qint64 kNow = 1800000000000LL;

QString Clock(const qint64 ms, const int counter = 0, const QString &device = u"local"_s) {
  return QStringLiteral("%1-%2-%3").arg(ms, 13, 10, QChar(u'0')).arg(counter, 4, 10, QChar(u'0')).arg(device);
}

Song Chapter(const QString &genre, const int track) {
  Song song;
  song.set_title(u"Kapitel %1"_s.arg(track));
  song.set_album(u"Das  Buch"_s);
  song.set_albumartist(u"Erzählerin"_s);
  song.set_genre(genre);
  song.set_track(track);
  song.set_disc(1);
  song.set_length_nanosec(1801 * kNsecPerSec);
  song.set_url(QUrl::fromLocalFile(u"/musik/buch/%1.mp3"_s.arg(track)));
  return song;
}

ResumeRecord Record(const QString &work, const QString &kind, const qint64 t_ms, const QString &state = u"in_progress"_s) {
  ResumeRecord record;
  record.work = work;
  record.kind = kind;
  record.track = u"mb:1"_s;
  record.pos_ms = 60000;
  record.state = state;
  record.t = Clock(t_ms);
  return record;
}

}  // namespace

TEST(ResumeTest, Normalize) {
  EXPECT_EQ(WorkKey::NormalizeKeyPart(u"  Die   DREI ??? "_s), u"die drei ???"_s);
  // NFKC folds compatibility characters, "ﬁ" becomes "fi".
  EXPECT_EQ(WorkKey::NormalizeKeyPart(u"ﬁnale"_s), u"finale"_s);
}

TEST(ResumeTest, DetectKind) {
  EXPECT_EQ(WorkKey::DetectKind(Chapter(u"Hörbuch"_s, 1)), u"audiobook"_s);
  EXPECT_EQ(WorkKey::DetectKind(Chapter(u"Audiobook; Fantasy"_s, 1)), u"audiobook"_s);
  EXPECT_EQ(WorkKey::DetectKind(Chapter(u"Hörspiel"_s, 1)), u"drama"_s);
  EXPECT_EQ(WorkKey::DetectKind(Chapter(u"Podcast"_s, 1)), u"podcast"_s);
  EXPECT_TRUE(WorkKey::DetectKind(Chapter(u"Rock"_s, 1)).isEmpty());
  EXPECT_TRUE(WorkKey::DetectKind(Chapter(QString(), 1)).isEmpty());

  Song m4b = Chapter(QString(), 1);
  m4b.set_url(QUrl::fromLocalFile(u"/hoerbuecher/buch.M4B"_s));
  EXPECT_EQ(WorkKey::DetectKind(m4b), u"audiobook"_s);
}

TEST(ResumeTest, WorkKeys) {
  // All chapters of an audiobook share the work key, the track keys differ.
  const Song one = Chapter(u"Hörbuch"_s, 1);
  const Song two = Chapter(u"Hörbuch"_s, 2);
  EXPECT_EQ(WorkKey::ForSong(one, u"audiobook"_s), u"album:erzählerin|das buch"_s);
  EXPECT_EQ(WorkKey::ForSong(one, u"audiobook"_s), WorkKey::ForSong(two, u"audiobook"_s));
  EXPECT_NE(WorkKey::SongKey(one), WorkKey::SongKey(two));
  EXPECT_EQ(WorkKey::SongKey(one), u"meta:erzählerin|das buch|1|1|kapitel 1|1802"_s);

  Song with_mbid = one;
  with_mbid.set_musicbrainz_album_id(u"abc"_s);
  with_mbid.set_musicbrainz_track_id(u"t1"_s);
  EXPECT_EQ(WorkKey::ForSong(with_mbid, u"audiobook"_s), u"mbalbum:abc"_s);
  EXPECT_EQ(WorkKey::SongKey(with_mbid), u"mb:t1"_s);

  // Each podcast episode is a work of its own.
  EXPECT_NE(WorkKey::ForSong(Chapter(u"Podcast"_s, 1), u"podcast"_s), WorkKey::ForSong(Chapter(u"Podcast"_s, 2), u"podcast"_s));

  // A missing disc or track number is 0, like on Android.
  Song no_disc = one;
  no_disc.set_disc(-1);
  EXPECT_EQ(WorkKey::SongKey(no_disc), u"meta:erzählerin|das buch|0|1|kapitel 1|1802"_s);

  Song no_album = one;
  no_album.set_album(QString());
  EXPECT_EQ(WorkKey::ForSong(no_album, u"audiobook"_s), u"dir:"_s + QFileInfo(u"/musik/buch"_s).absoluteFilePath());
}

TEST(ResumeTest, CompareClock) {
  EXPECT_LT(ResumeRecord::CompareClock(Clock(100), Clock(200)), 0);
  EXPECT_GT(ResumeRecord::CompareClock(Clock(200, 1), Clock(200, 0)), 0);
  EXPECT_GT(ResumeRecord::CompareClock(Clock(200, 0, u"b"_s), Clock(200, 0, u"a"_s)), 0);
  EXPECT_EQ(ResumeRecord::CompareClock(Clock(200), Clock(200)), 0);
  EXPECT_EQ(ResumeRecord::ClockMilliseconds(Clock(1234)), 1234);
}

TEST(ResumeTest, JsonRoundTrip) {
  ResumeRecord record = Record(u"album:a|b"_s, u"drama"_s, kNow);
  record.speed = 1.25;
  record.pinned = true;
  record.track_dur_ms = 99;
  EXPECT_EQ(ResumeRecord::FromJson(record.ToJson()), record);

  // Unknown fields of newer versions are kept.
  QJsonObject json = record.ToJson();
  json["future"_L1] = u"x"_s;
  const ResumeRecord with_extra = ResumeRecord::FromJson(json);
  EXPECT_EQ(with_extra.extra.value("future"_L1).toString(), u"x"_s);
  EXPECT_FALSE(with_extra.extra.contains("work"_L1));
  EXPECT_EQ(with_extra.ToJson(), json);
}

TEST(ResumeTest, PositionsAreLimited) {

  const ResumeRecord large = ResumeRecord::FromJson(QJsonObject{ { u"pos_ms"_s, std::numeric_limits<qint64>::max() }, { u"track_dur_ms"_s, std::numeric_limits<qint64>::max() } });
  EXPECT_EQ(large.pos_ms, ResumeRecord::kMaxPositionMs);
  EXPECT_EQ(large.track_dur_ms, ResumeRecord::kMaxPositionMs);
  const ResumeRecord negative = ResumeRecord::FromJson(QJsonObject{ { u"pos_ms"_s, std::numeric_limits<qint64>::min() }, { u"track_dur_ms"_s, -1 } });
  EXPECT_EQ(negative.pos_ms, 0);
  EXPECT_EQ(negative.track_dur_ms, 0);

}

TEST(ResumeTest, SafeSpeed) {

  EXPECT_DOUBLE_EQ(ResumeRecord::SafeSpeed(1.5), 1.5);
  EXPECT_DOUBLE_EQ(ResumeRecord::SafeSpeed(0.0), 0.25);
  EXPECT_DOUBLE_EQ(ResumeRecord::SafeSpeed(-2.0), 0.25);
  EXPECT_DOUBLE_EQ(ResumeRecord::SafeSpeed(10.0), 4.0);
  EXPECT_DOUBLE_EQ(ResumeRecord::SafeSpeed(std::numeric_limits<double>::quiet_NaN()), 1.0);
  EXPECT_DOUBLE_EQ(ResumeRecord::SafeSpeed(std::numeric_limits<double>::infinity()), 1.0);

  QJsonObject json = ResumeRecord().ToJson();
  json[u"speed"_s] = 0;
  EXPECT_DOUBLE_EQ(ResumeRecord::FromJson(json).speed, 0.25);

}

TEST(ResumeTest, Expiry) {
  EXPECT_FALSE(Record(u"w"_s, u"podcast"_s, kNow - 89 * kDay).IsExpired(kNow));
  EXPECT_TRUE(Record(u"w"_s, u"podcast"_s, kNow - 91 * kDay).IsExpired(kNow));
  EXPECT_FALSE(Record(u"w"_s, u"drama"_s, kNow - 179 * kDay).IsExpired(kNow));
  EXPECT_FALSE(Record(u"w"_s, u"audiobook"_s, kNow - 364 * kDay).IsExpired(kNow));
  EXPECT_TRUE(Record(u"w"_s, u"audiobook"_s, kNow - 366 * kDay).IsExpired(kNow));

  ResumeRecord pinned = Record(u"w"_s, u"podcast"_s, kNow - 1000 * kDay);
  pinned.pinned = true;
  EXPECT_FALSE(pinned.IsExpired(kNow));
  EXPECT_FALSE(pinned.IsDroppable(kNow, 30));

  // Finished records are hidden right away, but kept for the grace period.
  const ResumeRecord finished = Record(u"w"_s, u"podcast"_s, kNow - 1 * kDay, u"finished"_s);
  EXPECT_TRUE(finished.IsExpired(kNow));
  EXPECT_FALSE(finished.IsDroppable(kNow, 30));
  EXPECT_TRUE(Record(u"w"_s, u"podcast"_s, kNow - 31 * kDay, u"removed"_s).IsDroppable(kNow, 30));

  // A record in progress is only dropped after the expiry plus the grace period.
  EXPECT_FALSE(Record(u"w"_s, u"podcast"_s, kNow - 100 * kDay).IsDroppable(kNow, 30));
  EXPECT_TRUE(Record(u"w"_s, u"podcast"_s, kNow - 121 * kDay).IsDroppable(kNow, 30));
}

TEST(ResumeTest, RewindMsec) {
  EXPECT_EQ(ResumeManager::RewindMsec(10 * 1000), 3000);
  EXPECT_EQ(ResumeManager::RewindMsec(10 * 60 * 1000), 10000);
  EXPECT_EQ(ResumeManager::RewindMsec(3 * 60 * 60 * 1000), 30000);
}

TEST(ResumeTest, StoreLastWriterWins) {

  QTemporaryDir dir;
  ResumeStore store(dir.filePath(u"hoerpositionen.json"_s));
  store.SetNow([]() { return kNow; });

  ResumeRecord local = Record(u"album:a|b"_s, u"audiobook"_s, 0);
  local.pos_ms = 1000;
  local = store.SetLocal(local, true);
  EXPECT_EQ(ResumeRecord::ClockMilliseconds(local.t), kNow);
  EXPECT_EQ(store.device_id().length(), 32);
  EXPECT_TRUE(local.t.endsWith(store.device_id()));
  // The same record again changes nothing.
  EXPECT_FALSE(store.ApplyRemote(local));

  ResumeRecord older = local;
  older.pos_ms = 5;
  older.t = Clock(kNow - 1, 0, u"pixel"_s);
  EXPECT_FALSE(store.ApplyRemote(older));
  EXPECT_EQ(store.Get(u"album:a|b"_s).pos_ms, 1000);

  ResumeRecord newer = local;
  newer.pos_ms = 2000;
  newer.t = Clock(kNow + 1, 0, u"pixel"_s);
  EXPECT_TRUE(store.ApplyRemote(newer));
  EXPECT_EQ(store.Get(u"album:a|b"_s).pos_ms, 2000);

  // A record more than a day ahead of the clock is not taken over.
  ResumeRecord ahead = local;
  ahead.pos_ms = 3000;
  ahead.t = Clock(kNow + kDay + 1, 0, u"pixel"_s);
  EXPECT_FALSE(store.ApplyRemote(ahead));
  ahead.work = u"album:c|d"_s;
  EXPECT_FALSE(store.ApplyRemote(ahead));
  EXPECT_FALSE(store.Get(u"album:c|d"_s).is_valid());
  EXPECT_EQ(store.Get(u"album:a|b"_s).pos_ms, 2000);

  // A second local change in the same millisecond still gets a newer clock value.
  const ResumeRecord first = store.SetLocal(Record(u"x"_s, u"podcast"_s, 0), false);
  const ResumeRecord second = store.SetLocal(Record(u"x"_s, u"podcast"_s, 0), false);
  EXPECT_GT(ResumeRecord::CompareClock(second.t, first.t), 0);

}

// A stored record more than a day ahead of the clock is replaced by any other record, and the local clock doesn't continue after it.
TEST(ResumeTest, StoredRecordAheadIsReplaced) {

  QTemporaryDir dir;
  ResumeStore store(dir.filePath(u"hoerpositionen.json"_s));
  qint64 now_ms = kNow + 30 * kDay;
  store.SetNow([&now_ms]() { return now_ms; });
  ResumeRecord record = Record(u"album:a|b"_s, u"audiobook"_s, 0);
  record.t = Clock(now_ms, 0, u"pixel"_s);
  ASSERT_TRUE(store.ApplyRemote(record));
  store.Flush();

  now_ms = kNow;
  ResumeStore loaded(dir.filePath(u"hoerpositionen.json"_s));
  loaded.SetNow([&now_ms]() { return now_ms; });
  loaded.Load();
  EXPECT_EQ(ResumeRecord::ClockMilliseconds(loaded.SetLocal(Record(u"x"_s, u"podcast"_s, 0), false).t), kNow);
  record.pos_ms = 4000;
  record.t = Clock(kNow - 1, 0, u"pixel"_s);
  EXPECT_TRUE(loaded.ApplyRemote(record));
  EXPECT_EQ(loaded.Get(u"album:a|b"_s).pos_ms, 4000);

}

TEST(ResumeTest, StoreSaveLoadAndPrune) {

  QTemporaryDir dir;
  const QString filename = dir.filePath(u"hoerpositionen.json"_s);

  {
    ResumeStore store(filename);
    store.SetNow([]() { return kNow; });
    store.ApplyRemote(Record(u"fresh"_s, u"podcast"_s, kNow - 10 * kDay));
    store.ApplyRemote(Record(u"expired"_s, u"podcast"_s, kNow - 100 * kDay));
    store.ApplyRemote(Record(u"old"_s, u"podcast"_s, kNow - 200 * kDay));
    store.ApplyRemote(Record(u"done"_s, u"podcast"_s, kNow - 1 * kDay, u"finished"_s));
    store.Flush();
  }

  ResumeStore store(filename);
  store.SetNow([]() { return kNow; });
  store.Load();
  // "old" is past expiry plus grace and dropped, "expired" and "done" are kept but hidden.
  EXPECT_EQ(store.Records().count(), 3);
  EXPECT_FALSE(store.Get(u"old"_s).is_valid());
  ASSERT_EQ(store.Visible().count(), 1);
  EXPECT_EQ(store.Visible().first().work, u"fresh"_s);

}

TEST(ResumeTest, StoreCap) {

  QTemporaryDir dir;
  ResumeStore store(dir.filePath(u"hoerpositionen.json"_s));
  store.SetNow([]() { return kNow; });
  for (int i = 0; i < ResumeStore::kMaxOpenRecords + 5; ++i) {
    store.ApplyRemote(Record(u"w%1"_s.arg(i), u"audiobook"_s, kNow - (1000 - i) * 1000));
  }
  ResumeRecord pinned = Record(u"pinned"_s, u"audiobook"_s, kNow - 300 * kDay);
  pinned.pinned = true;
  store.ApplyRemote(pinned);
  store.Prune();
  // The five oldest unpinned records are dropped, the pinned one stays.
  EXPECT_EQ(store.Records().count(), ResumeStore::kMaxOpenRecords + 1);
  EXPECT_FALSE(store.Get(u"w0"_s).is_valid());
  EXPECT_TRUE(store.Get(u"w5"_s).is_valid());
  EXPECT_TRUE(store.Get(u"pinned"_s).is_valid());

}
