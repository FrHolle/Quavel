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

#include <QCollator>
#include <QJsonObject>
#include <QList>
#include <QLocale>
#include <QFileInfo>
#include <QSet>
#include <QString>
#include <QTemporaryDir>
#include <QUrl>

#include "constants/timeconstants.h"
#include "core/song.h"
#include "resume/resumerecord.h"
#include "resume/resumestore.h"
#include "resume/resumemanager.h"
#include "resume/resumepromptbar.h"
#include "resume/spokenworks.h"
#include "resume/spokenworkssettingspage.h"
#include "resume/spokenworksview.h"
#include "resume/speedbutton.h"
#include "resume/workkey.h"
#include "resume/workresolver.h"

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

namespace {

Song AlbumSong(const QString &genre, const int track, const int seconds, const QString &album = u"Das Buch"_s) {
  Song song = Chapter(genre, track);
  song.set_album(album);
  song.set_length_nanosec(seconds * kNsecPerSec);
  return song;
}

WorkResolver Resolver(const SongList &songs) {
  return WorkResolver([songs](const Song&, bool*) { return songs; });
}

}  // namespace

// An audiobook with songs in between is one work, also for the songs.
TEST(ResumeTest, AlbumDecides) {

  Song first = AlbumSong(u"Hörbuch; Folk Rock"_s, 1, 115);
  // Only one of the files has the MusicBrainz album ID, so it isn't used for the key.
  first.set_musicbrainz_album_id(u"abc"_s);
  const Song chapter = AlbumSong(u"Hörbuch"_s, 2, 243);
  const Song song = AlbumSong(u"Folk Rock"_s, 3, 161);
  WorkResolver resolver = Resolver(SongList() << first << chapter << song);

  const WorkInfo info = resolver.Resolve(first);
  EXPECT_EQ(info.kind, u"audiobook"_s);
  EXPECT_EQ(info.work, u"album:erzählerin|das buch"_s);
  EXPECT_FALSE(info.music_track);
  EXPECT_EQ(resolver.Resolve(chapter).work, info.work);
  const WorkInfo song_info = resolver.Resolve(song);
  EXPECT_EQ(song_info.work, info.work);
  EXPECT_TRUE(song_info.music_track);
  EXPECT_TRUE(resolver.IsSameWork(song, info));
  EXPECT_FALSE(resolver.IsSameWork(AlbumSong(u"Hörbuch"_s, 1, 100, u"Anderes"_s), info));

}

TEST(ResumeTest, MostlyMusicIsMusic) {

  const Song spoken = AlbumSong(u"Hörspiel"_s, 1, 100);
  const Song music = AlbumSong(u"Rock"_s, 2, 100);
  EXPECT_FALSE(Resolver(SongList() << spoken << music).Resolve(spoken).is_valid());
  EXPECT_FALSE(Resolver(SongList() << music).Resolve(music).is_valid());
  EXPECT_EQ(WorkResolver::KindOfAlbum(SongList() << AlbumSong(u"Hörspiel"_s, 1, 101) << music, WorkKey::DefaultGenres()), u"drama"_s);
  // Without the lengths, the songs are counted.
  EXPECT_TRUE(WorkResolver::KindOfAlbum(SongList() << AlbumSong(u"Hörspiel"_s, 1, 0) << music, WorkKey::DefaultGenres()).isEmpty());
  // Without the other songs, the song decides itself.
  WorkResolver alone;
  EXPECT_TRUE(alone.Resolve(spoken).is_valid());

}

TEST(ResumeTest, MarksComeFirst) {

  const Song music = AlbumSong(u"Rock"_s, 1, 100);
  const Song chapter = AlbumSong(u"Hörbuch"_s, 1, 100, u"Kapitel"_s);
  WorkResolver resolver([](const Song &song, bool*) { return SongList() << song; });

  // With the drive on Windows, like the folders from the file dialog.
  const QString root = QFileInfo(u"/musik"_s).absoluteFilePath();
  WorkMarks marks;
  marks.SetAlbum(WorkKey::AlbumKey(music), u"audiobook"_s);
  marks.SetFolder(root + u'/', QLatin1String(WorkMarks::kMusic));
  resolver.SetMarks(WorkMarks::FromJson(marks.ToJson()));
  EXPECT_EQ(resolver.Resolve(music).kind, u"audiobook"_s);
  EXPECT_FALSE(resolver.Resolve(chapter).is_valid());

  // The closest folder wins, and a folder with a similar name isn't inside.
  marks.SetFolder(root + u"/buch"_s, u"drama"_s);
  EXPECT_EQ(marks.Folder(root + u"/buch/cd 1"_s), u"drama"_s);
  EXPECT_EQ(marks.Folder(root + u"/buch 2"_s), u"music"_s);
  EXPECT_TRUE(marks.Folder(root + u'2').isEmpty());
  marks.SetFolder(root + u"/buch"_s, QString());
  EXPECT_EQ(marks.Folder(root + u"/buch"_s), u"music"_s);

  EXPECT_TRUE(WorkMarks::FromJson(u"{\"albums\":{\"album:a|b\":\"unknown\"}}"_s).albums().isEmpty());
  EXPECT_TRUE(WorkMarks::FromJson(u"broken"_s).albums().isEmpty());

}

// One device makes the key from the MusicBrainz ID, the other from the tags.
TEST(ResumeTest, AlternativeKeys) {

  Song chapter = AlbumSong(u"Hörbuch"_s, 1, 100);
  chapter.set_musicbrainz_album_id(u"abc"_s);
  chapter.set_musicbrainz_track_id(u"t1"_s);
  WorkResolver resolver = Resolver(SongList() << chapter);
  const WorkInfo info = resolver.Resolve(chapter);
  EXPECT_EQ(info.work, u"mbalbum:abc"_s);
  EXPECT_EQ(info.work_alt, u"album:erzählerin|das buch"_s);
  EXPECT_EQ(info.track, u"mb:t1"_s);
  EXPECT_EQ(info.track_alt, WorkKey::MetaKey(chapter));

  QTemporaryDir dir;
  ResumeStore store(dir.filePath(u"hoerpositionen.json"_s));
  store.SetNow([]() { return kNow; });
  ResumeRecord desktop = Record(info.work, info.kind, kNow - 2000);
  desktop.work_alt = info.work_alt;
  desktop.track = info.track;
  desktop.track_alt = info.track_alt;
  EXPECT_EQ(ResumeRecord::FromJson(desktop.ToJson()), desktop);
  EXPECT_FALSE(Record(u"a"_s, u"drama"_s, kNow).ToJson().contains("work_alt"_L1));
  EXPECT_TRUE(desktop.IsTrack(info.track_alt, QString()));
  ASSERT_TRUE(store.ApplyRemote(desktop));
  EXPECT_EQ(store.Find(info.work_alt, QString()).work, info.work);

  // A newer record with the other key is the one to continue, and the only one in the list, also when it's finished.
  ASSERT_TRUE(store.ApplyRemote(Record(info.work_alt, info.kind, kNow - 1000)));
  EXPECT_EQ(store.Find(info.work, info.work_alt).work, info.work_alt);
  ASSERT_EQ(store.Visible().count(), 1);
  EXPECT_EQ(store.Visible().first().work, info.work_alt);
  ASSERT_TRUE(store.ApplyRemote(Record(info.work_alt, info.kind, kNow - 500, u"finished"_s)));
  EXPECT_TRUE(store.Visible().isEmpty());

  // Two editions with different IDs and the same tags stay two works.
  EXPECT_FALSE(desktop.IsSameWork(u"mbalbum:def"_s, info.work_alt));

}

// The position before a jump is kept in the file, until the work is finished.
TEST(ResumeTest, PreviousPosition) {

  QTemporaryDir dir;
  const QString filename = dir.filePath(u"hoerpositionen.json"_s);
  ResumeRecord record = Record(u"album:a|b"_s, u"audiobook"_s, kNow);
  {
    ResumeStore store(filename);
    store.SetNow([]() { return kNow; });
    record = store.SetLocal(record, true);
    store.SetPrevious(record);
    // Not synced, so it isn't one of the records.
    EXPECT_EQ(store.Records().count(), 1);
    store.Flush();
  }
  ResumeStore store(filename);
  store.SetNow([]() { return kNow; });
  store.Load();
  EXPECT_EQ(store.Previous(u"album:a|b"_s), record);
  record.state = QLatin1String(ResumeRecord::kStateFinished);
  store.SetLocal(record, true);
  EXPECT_FALSE(store.Previous(u"album:a|b"_s).is_valid());

}

// The works of the collection with their songs in order, like SpokenWorkTest on Android.
TEST(ResumeTest, SpokenWorksOfCollection) {

  // Numbers in titles are only sorted by their value where QCollator supports it.
  QCollator collator;
  collator.setNumericMode(true);
  const QString last_title = collator.compare(u"2"_s, u"10"_s) < 0 ? u"Buch 10"_s : u"Buch 3"_s;
  SongList songs;
  songs << AlbumSong(u"Hörbuch"_s, 1, 600, last_title) << AlbumSong(u"Hörbuch"_s, 3, 600, u"Buch 2"_s) << AlbumSong(u"Hörbuch"_s, 1, 600, u"Buch 2"_s) << AlbumSong(u"Rock"_s, 2, 300, u"Buch 2"_s) << AlbumSong(u"Rock"_s, 1, 600, u"Platte"_s);
  QList<SpokenWork> works = SpokenWork::FromSongs(songs, WorkResolver());
  ASSERT_EQ(works.count(), 2);
  EXPECT_EQ(works[0].title, u"Buch 2"_s);
  EXPECT_EQ(works[1].title, last_title);
  SpokenWork &work = works[0];
  ASSERT_EQ(work.songs.count(), 3);
  EXPECT_EQ(work.songs[0].track(), 1);
  EXPECT_EQ(work.songs[1].track(), 2);
  EXPECT_EQ(work.songs[2].track(), 3);
  EXPECT_EQ(work.length_ms, 25 * 60000);

  const qint64 now = 1800000000000;
  ResumeRecord record;
  record.work = work.info.work;
  record.kind = work.info.kind;
  record.track = WorkKey::SongKey(work.songs[1]);
  record.pos_ms = 120000;
  record.state = QLatin1String(ResumeRecord::kStateInProgress);
  record.t = u"1800000000000-0000-a"_s;
  work.SetRecord(QList<ResumeRecord>() << record, now);
  EXPECT_TRUE(work.in_progress);
  EXPECT_EQ(work.current, 1);
  EXPECT_EQ(work.position_ms, 12 * 60000);
  EXPECT_NEAR(work.progress(), 0.48, 0.001);

  // A work whose chapter is missing isn't offered to continue.
  record.track = u"meta:weg"_s;
  work.SetRecord(QList<ResumeRecord>() << record, now);
  EXPECT_EQ(work.current, -1);

  record.state = QLatin1String(ResumeRecord::kStateFinished);
  work.SetRecord(QList<ResumeRecord>() << record, now);
  EXPECT_TRUE(work.finished);
  EXPECT_FALSE(work.in_progress);

}

// Works in progress without files, like MissingWorkTest on Android.
TEST(ResumeTest, MissingWorks) {

  const qint64 now = 1800000000000;
  const auto record = [&](const QString &work, const int age, const QString &track = QString(), const QString &work_alt = QString(), const QString &track_alt = QString()) {
    ResumeRecord r;
    r.work = work;
    r.work_alt = work_alt;
    r.kind = QLatin1String(ResumeRecord::kKindAudiobook);
    r.track = track;
    r.track_alt = track_alt;
    r.pos_ms = 44000;
    r.state = QLatin1String(ResumeRecord::kStateInProgress);
    r.t = QString::number(now - age) + u"-0000-b"_s;
    return r;
  };

  QList<ResumeRecord> records;
  records << record(u"mbalbum:9"_s, 5, u"mb:9"_s)
          << record(u"mbalbum:1"_s, 4, u"mb:2"_s, u"album:b|buch"_s, u"meta:b|buch|1|5|e|10"_s)
          << record(u"meta:sender|die sendung|0|7|folge 7 | teil 1|600"_s, 3)
          << record(u"dir:/musik/Mein Buch"_s, 2)
          << record(u"album:a|zwei cds"_s, 1, u"meta:a|zwei cds|2|3|x|10"_s)
          << record(u"album:michael ende|die unendliche geschichte"_s, 0, u"meta:michael ende|die unendliche geschichte|1|14|kapitel 14|128"_s);
  QList<MissingWork> missing = MissingWork::FromRecords(records, QList<SpokenWork>(), QSet<QString>(), QList<SpokenWork>(), now);
  ASSERT_EQ(missing.count(), 5);
  EXPECT_EQ(missing[0].title, u"Die unendliche geschichte"_s);
  EXPECT_EQ(missing[0].artist, u"Michael Ende"_s);
  EXPECT_EQ(missing[0].chapter, 14);
  EXPECT_EQ(SpokenWorksView::MissingDetails(missing[0]), u"Michael Ende · Chapter 14 at 0:44 · not on this device"_s);
  EXPECT_EQ(missing[1].chapter, 0);
  EXPECT_EQ(missing[2].title, u"Mein Buch"_s);
  EXPECT_EQ(missing[3].title, u"Folge 7 | teil 1"_s);
  EXPECT_EQ(missing[3].chapter, 0);
  EXPECT_EQ(missing[4].title, u"Buch"_s);
  EXPECT_EQ(missing[4].chapter, 5);

  // Works with files aren't missing, also when they are treated as music here.
  const SongList songs = SongList() << AlbumSong(u"Hörbuch"_s, 1, 600, u"Buch"_s) << AlbumSong(u"Rock"_s, 1, 600, u"Platte"_s);
  const SongList gone = SongList() << AlbumSong(u"Hörbuch"_s, 1, 600, u"Das Alte Buch"_s);
  ResumeRecord finished = record(u"album:a|fertig"_s, 0);
  finished.state = QLatin1String(ResumeRecord::kStateFinished);
  records = QList<ResumeRecord>() << record(WorkKey::AlbumKey(songs[0]), 0) << record(WorkKey::AlbumKey(songs[1]), 0) << record(u"mbalbum:1"_s, 0, QString(), WorkKey::AlbumKey(songs[0])) << finished << record(WorkKey::AlbumKey(gone[0]), 0);
  missing = MissingWork::FromRecords(records, SpokenWork::FromSongs(songs, WorkResolver()), MissingWork::KeysOf(songs), SpokenWork::FromSongs(gone, WorkResolver()), now);
  ASSERT_EQ(missing.count(), 1);
  // The collection still knows the names.
  EXPECT_EQ(missing[0].title, u"Das Alte Buch"_s);
  EXPECT_EQ(missing[0].song.album(), u"Das Alte Buch"_s);

}

TEST(ResumeTest, ExpiryPeriodsCanBeChanged) {

  const qint64 day = 24LL * 60 * 60 * 1000;
  const qint64 now = 1800000000000;
  ResumeRecord record;
  record.work = u"album:a|b"_s;
  record.kind = QLatin1String(ResumeRecord::kKindAudiobook);
  record.state = QLatin1String(ResumeRecord::kStateInProgress);
  record.t = QString::number(now - 400 * day) + u"-0000-a"_s;
  EXPECT_TRUE(record.IsExpired(now));
  ResumeRecord::SetExpiryDays(record.kind, 0);
  EXPECT_FALSE(record.IsExpired(now));
  ResumeRecord::SetExpiryDays(record.kind, 500);
  EXPECT_FALSE(record.IsExpired(now));
  ResumeRecord::SetExpiryDays(record.kind, ResumeRecord::DefaultExpiryDays(record.kind));
  EXPECT_TRUE(record.IsExpired(now));

}

TEST(ResumeTest, SettingsAndSpeedTexts) {

  EXPECT_EQ(SpokenWorksSettingsPage::GenresFromText(u" Hörbuch \n\nhörbuch\nRadio  Play\n"_s), QStringList() << u"Hörbuch"_s << u"Radio Play"_s);
  QLocale::setDefault(QLocale::c());
  EXPECT_EQ(SpeedButton::SpeedText(1.25), u"1.25×"_s);
  EXPECT_EQ(SpeedButton::SpeedText(1.0), u"1×"_s);

  // Every reason has its own text, which also comes first for a work.
  EXPECT_NE(SpeedButton::ToolTipText(ResumeManager::SpeedLimit::Radio, false, 1.0), SpeedButton::ToolTipText(ResumeManager::SpeedLimit::Unsupported, false, 1.0));
  EXPECT_NE(SpeedButton::ToolTipText(ResumeManager::SpeedLimit::SongInWork, true, 1.0), SpeedButton::ToolTipText(ResumeManager::SpeedLimit::None, true, 1.0));
  EXPECT_TRUE(SpeedButton::ToolTipText(ResumeManager::SpeedLimit::None, false, 0.5).contains(u"0.5×"_s));

}

TEST(ResumeTest, SpeedSteps) {

  const QList<double> music = ResumeManager::SpeedSteps(false);
  EXPECT_EQ(QList<double>() << 0.25 << 0.5 << 0.6 << 0.7 << 0.8 << 0.9 << 1.0 << 1.25 << 1.5 << 2.0, music);
  EXPECT_DOUBLE_EQ(0.25, ResumeRecord::SafeSpeed(music.first()));

  EXPECT_DOUBLE_EQ(0.9, ResumeManager::NextSpeed(music, 1.0, false));
  EXPECT_DOUBLE_EQ(1.25, ResumeManager::NextSpeed(music, 1.0, true));
  EXPECT_DOUBLE_EQ(0.25, ResumeManager::NextSpeed(music, 0.25, false));
  EXPECT_DOUBLE_EQ(2.0, ResumeManager::NextSpeed(music, 2.0, true));
  // Between two steps.
  EXPECT_DOUBLE_EQ(0.7, ResumeManager::NextSpeed(music, 0.75, false));
  EXPECT_DOUBLE_EQ(0.8, ResumeManager::NextSpeed(music, 0.75, true));

}

TEST(ResumeTest, PromptQuestion) {
  EXPECT_EQ(ResumePromptBar::Question(u"Das Buch"_s, u"Kapitel 7"_s, 5025000), u"Das Buch – Kapitel 7: Continue at 1:23:45?"_s);
  EXPECT_EQ(ResumePromptBar::Question(u"Dämmerland"_s, u"Dämmerland"_s, 65000), u"Dämmerland: Continue at 1:05?"_s);
  EXPECT_EQ(ResumePromptBar::Question(QString(), QString(), 65000), u"Continue at 1:05?"_s);
}
