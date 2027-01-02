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

#include "config.h"

#include "gtest_include.h"

#include <algorithm>
#include <functional>

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "resume/resumerecord.h"
#include "resume/resumestore.h"
#include "resume/workkey.h"
#include "resume/workresolver.h"
#include "serversync/serversync.h"
#include "serversync/serversyncapi.h"
#include "serversync/serversyncconnector.h"
#include "serversync/serversyncplan.h"
#include "serversync/serversyncstate.h"
#ifdef HAVE_SUBSONIC
#  include "serversync/subsonicsyncapi.h"
#endif
#ifdef HAVE_JELLYFIN
#  include "serversync/jellyfinsyncapi.h"
#endif

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr qint64 kNow = 1798900000000;
constexpr qint64 kHour = 3600000;

using Content = ServerSync::Content;

Song MakeSong(const QString &id, const QString &work = u"Buch"_s) {
  Song song(Song::Source::Subsonic);
  song.set_song_id(id);
  song.set_title(id);
  song.set_album(work);
  song.set_valid(true);
  return song;
}

// The album is the work, music has no kind.
WorkInfo Resolve(const Song &song) {
  WorkInfo info;
  if (song.album() == "Musik"_L1) return info;
  info.kind = u"audiobook"_s;
  info.work = "w:"_L1 + song.album();
  info.track = "t:"_L1 + song.song_id();
  return info;
}

ResumeRecord MakeRecord(const QString &work, const QString &id, const qint64 position_ms, const qint64 heard_ms, const QString &state = QLatin1String(ResumeRecord::kStateInProgress)) {
  ResumeRecord record;
  record.work = "w:"_L1 + work;
  record.kind = u"audiobook"_s;
  record.track = "t:"_L1 + id;
  record.pos_ms = position_ms;
  record.track_dur_ms = 10 * kHour;
  record.state = state;
  record.t = QStringLiteral("%1-0000-%2").arg(heard_ms, 13, 10, QLatin1Char('0')).arg(u"a"_s.repeated(32));
  return record;
}

ServerSyncPlan::ServerPosition MakePosition(const QString &id, const qint64 position_ms, const qint64 heard_ms, const bool own = true, const QString &work = u"Buch"_s) {
  ServerSyncPlan::ServerPosition position;
  position.song = MakeSong(id, work);
  position.position_ms = position_ms;
  position.heard_ms = heard_ms;
  position.own = own;
  return position;
}

ServerSyncPlan::Positions Plan(const ServerSyncPlan::ServerPositionList &server, const QList<ResumeRecord> &records, const QMap<QString, qint64> &sent = QMap<QString, qint64>()) {
  return ServerSyncPlan::PlanPositions(server, records, sent, kNow, Resolve, [](const ResumeRecord &record) { return record.track.sliced(2); });
}

QStringList Ids(const QString &ids) {
  return ids.split(u' ', Qt::SkipEmptyParts);
}

// A server in memory. The answers can fail, and be held back until Answer().
class FakeApi : public ServerSyncApi {
 public:
  Result Answer(const QString &request) {
    requests << request;
    if (fail_once) {
      fail_once = false;
      return failure;
    }
    if (fail_after == 0) return failure;
    if (fail_after > 0) --fail_after;
    return Result::Ok();
  }
  static Result NotFound() { Result result; result.not_found = true; result.code = 70; return result; }

  bool Supports(const Content content) const override { Q_UNUSED(content) return true; }
  bool Ready() override { return ready; }
  void Abort() override {}
  QString account() const override { return account_name; }
  QString server_name() const override { return u"musik.example"_s; }
  bool has_comments() const override { return comments; }

  void GetPositions(const Receive<ServerSyncPlan::ServerPositionList> &receive) override { receive(Answer(u"positions"_s), positions); }
  void SetPosition(const QString &song_id, const qint64 position_ms, const qint64 heard_ms, const Done &done) override {
    const Result result = Answer("put "_L1 + song_id);
    if (result.ok) {
      positions.removeIf([&song_id](const ServerSyncPlan::ServerPosition &position) { return position.song.song_id() == song_id; });
      positions << MakePosition(song_id, position_ms, heard_ms, comments);
    }
    done(result);
  }
  void RemovePosition(const QString &song_id, const Done &done) override {
    const Result result = Answer("remove "_L1 + song_id);
    if (result.ok) positions.removeIf([&song_id](const ServerSyncPlan::ServerPosition &position) { return position.song.song_id() == song_id; });
    done(result);
  }
  void GetSong(const QString &song_id, const Receive<SongInfo> &receive) override {
    SongInfo info;
    info.song_id = song_id;
    info.server_rating = ratings.value(song_id);
    info.rating = static_cast<float>(info.server_rating) / 5.0F;
    receive(Answer("song "_L1 + song_id), info);
  }
  void CheckRatings(const Done &done) override { done(Answer(u"check"_s)); }
  int ServerRating(const float rating) const override { return ServerSyncPlan::WholeStars(rating); }
  void SetRating(const QString &song_id, const float rating, const Done &done) override {
    const Result result = Answer(QStringLiteral("rate %1 %2").arg(song_id).arg(ServerRating(rating)));
    if (result.ok) ratings[song_id] = ServerRating(rating);
    done(result);
  }
  void GetFavorites(const Receive<SongList> &receive) override { receive(Answer(u"favorites"_s), favorites); }
  void SetFavorite(const QString &song_id, const bool favorite, const Done &done) override { done(Answer((favorite ? "star "_L1 : "unstar "_L1) + song_id)); }
  void GetQueue(const Receive<Queue> &receive) override { receive(Answer(u"queue"_s), queue); }
  void SaveQueue(const ServerSyncPlan::Queue &mine, const Done &done) override {
    const Result result = Answer("save "_L1 + mine.song_ids.join(u' '));
    if (result.ok) {
      queue = Queue();
      for (const QString &id : mine.song_ids) queue.songs << MakeSong(id);
      queue.index = mine.index;
      queue.position_ms = mine.position_ms;
      queue.changed_ms = mine.time_ms + 1000;
    }
    done(result);
  }
  void GetPlaylists(const Receive<PlaylistList> &receive) override {
    PlaylistList list;
    for (QMap<QString, QStringList>::const_iterator it = playlists.cbegin(); it != playlists.cend(); ++it) {
      Playlist playlist;
      playlist.id = it.key();
      playlist.name = it.key();
      list << playlist;
    }
    Result result = Answer(u"playlists"_s);
    result.incomplete = incomplete;
    receive(result, list);
  }
  void GetPlaylist(const QString &id, const Receive<PlaylistSongs> &receive) override {
    const Result result = Answer("playlist "_L1 + id);
    PlaylistSongs songs;
    for (const QString &song_id : playlists.value(id)) songs.songs << MakeSong(song_id);
    Result list_result = result.ok && !playlists.contains(id) ? NotFound() : result;
    list_result.incomplete = incomplete;
    receive(list_result, songs);
  }
  void CreatePlaylist(const QString &name, const QStringList &song_ids, const Done &done) override {
    playlists[name] = song_ids;
    done(Answer("create "_L1 + name));
  }
  void ChangePlaylist(const QString &id, const PlaylistSongs &current, const QStringList &target, const Done &done) override {
    Q_UNUSED(current)
    const Result result = Answer("change "_L1 + id);
    if (result.ok) playlists[id] = target;
    done(result);
  }
  void RenamePlaylist(const QString &id, const QString &name, const Done &done) override { Q_UNUSED(name) done(Answer("rename "_L1 + id)); }
  void DeletePlaylist(const QString &id, const Done &done) override {
    playlists.remove(id);
    done(Answer("delete "_L1 + id));
  }

  QString account_name = u"https://musik.example\nuser"_s;
  bool ready = true;
  bool comments = true;
  QStringList requests;
  int fail_after = -1;
  bool fail_once = false;
  bool incomplete = false;
  Result failure;
  ServerSyncPlan::ServerPositionList positions;
  QMap<QString, int> ratings;
  SongList favorites;
  Queue queue;
  QMap<QString, QStringList> playlists;
};

class ServerSyncTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(directory_.isValid());
    store_ = std::make_shared<ResumeStore>(directory_.filePath(u"hoerpositionen.json"_s));
    store_->SetNow([]() { return kNow; });
    Create();
  }
  void Create() {
    api_ = new FakeApi;
    sync_ = std::make_unique<ServerSync>(api_, directory_.path());
    sync_->SetNow([this]() { return now_; });
    sync_->SetDelay(0);
    sync_->SetResume(store_, Resolve);
    sync_->AccountChanged();
  }
  void Process() const {
    for (int i = 0; i < 5; ++i) {
      QEventLoop loop;
      QTimer::singleShot(5, &loop, &QEventLoop::quit);
      loop.exec();
    }
  }
  void TurnOn(const Content content) {
    sync_->TurnOn(content);
    Process();
    api_->requests.clear();
  }
  void Store(const ResumeRecord &record) { EXPECT_TRUE(store_->ApplyRemote(record)); }

  QTemporaryDir directory_;
  SharedPtr<ResumeStore> store_;
  qint64 now_ = kNow;
  FakeApi *api_ = nullptr;
  std::unique_ptr<ServerSync> sync_;
};

}  // namespace

// Decisions

TEST(ServerSyncPlanTest, CommentKeepsTheTimeOfListening) {

  const QString comment = ServerSyncPlan::BookmarkComment(1798900000123, 65000);
  EXPECT_EQ(comment, u"Quavel 2027-01-02T14:26:40.123Z @65000"_s);
  EXPECT_TRUE(ServerSyncPlan::IsOwnBookmark(comment));
  EXPECT_EQ(ServerSyncPlan::BookmarkHeard(comment, 65000, kNow), 1798900000123);
  // Another program moved the bookmark and kept the comment.
  EXPECT_EQ(ServerSyncPlan::BookmarkHeard(comment, 70000, kNow), kNow);
  EXPECT_EQ(ServerSyncPlan::BookmarkHeard(u"Kapitel 3"_s, 65000, kNow), kNow);
  EXPECT_FALSE(ServerSyncPlan::IsOwnBookmark(u"Kapitel 3"_s));
  // The form written by the Android app, without milliseconds if they are zero.
  EXPECT_EQ(ServerSyncPlan::BookmarkHeard(u"Quavel 2027-01-02T14:26:40Z @65000"_s, 65000, kNow - 1), 1798900000000);

}

TEST(ServerSyncPlanTest, LaterTimeOfListeningWins) {

  // The server was listened to later, even though its position is before the local one.
  ServerSyncPlan::Positions plan = Plan({MakePosition(u"1"_s, 1000, kNow - 1000)}, {MakeRecord(u"Buch"_s, u"1"_s, 90000, kNow - 5000)});
  ASSERT_EQ(plan.take.count(), 1);
  EXPECT_EQ(plan.take[0].pos_ms, 1000);
  EXPECT_EQ(ResumeRecord::ClockMilliseconds(plan.take[0].t), kNow - 1000);
  EXPECT_TRUE(plan.put.isEmpty());

  plan = Plan({MakePosition(u"1"_s, 90000, kNow - 5000)}, {MakeRecord(u"Buch"_s, u"1"_s, 1000, kNow - 1000)});
  EXPECT_TRUE(plan.take.isEmpty());
  ASSERT_EQ(plan.put.count(), 1);
  EXPECT_EQ(plan.put[0].song_id, u"1"_s);

}

TEST(ServerSyncPlanTest, WrongClockOfTheServerDoesNotWinForever) {

  const ServerSyncPlan::Positions plan = Plan({MakePosition(u"1"_s, 1000, kNow + 100 * kHour)}, {});
  ASSERT_EQ(plan.take.count(), 1);
  EXPECT_EQ(ResumeRecord::ClockMilliseconds(plan.take[0].t), kNow);

}

TEST(ServerSyncPlanTest, OneBookmarkForAWork) {

  // The next chapter gets a bookmark, the own one of the previous chapter is removed, the one of another program stays.
  const ServerSyncPlan::Positions plan = Plan({MakePosition(u"1"_s, 1000, kNow - 5000), MakePosition(u"2"_s, 1000, kNow - 6000, false)}, {MakeRecord(u"Buch"_s, u"3"_s, 2000, kNow - 1000)});
  ASSERT_EQ(plan.put.count(), 1);
  EXPECT_EQ(plan.put[0].song_id, u"3"_s);
  EXPECT_EQ(plan.remove, QStringList{u"1"_s});

}

TEST(ServerSyncPlanTest, FinishedWorkRemovesOnlyTheOwnBookmark) {

  const ServerSyncPlan::Positions plan = Plan({MakePosition(u"1"_s, 1000, kNow - 5000), MakePosition(u"2"_s, 1000, kNow - 6000, false)}, {MakeRecord(u"Buch"_s, u"2"_s, 2000, kNow - 1000, QLatin1String(ResumeRecord::kStateFinished))});
  EXPECT_TRUE(plan.put.isEmpty());
  EXPECT_TRUE(plan.take.isEmpty());
  EXPECT_EQ(plan.remove, QStringList{u"1"_s});

}

TEST(ServerSyncPlanTest, RemovedBookmarkIsNotCreatedAgain) {

  const ResumeRecord record = MakeRecord(u"Buch"_s, u"1"_s, 2000, kNow - 1000);
  EXPECT_TRUE(Plan({}, {record}, {{u"w:Buch"_s, kNow - 1000}}).is_empty());
  EXPECT_EQ(Plan({}, {record}, {{u"w:Buch"_s, kNow - 2000}}).put.count(), 1);

}

TEST(ServerSyncPlanTest, MusicAndEqualPositionsAreLeftAlone) {

  EXPECT_TRUE(Plan({MakePosition(u"1"_s, 1000, kNow, false, u"Musik"_s)}, {}).is_empty());
  // The own report of the playback, a bit later than the local time.
  EXPECT_TRUE(Plan({MakePosition(u"1"_s, 60500, kNow - 500)}, {MakeRecord(u"Buch"_s, u"1"_s, 60000, kNow - 1000)}).is_empty());

}

TEST(ServerSyncPlanTest, MergePlaylist) {

  using ServerSyncPlan::MergePlaylist;
  const QStringList base = Ids(u"a b c"_s);
  EXPECT_EQ(MergePlaylist(base, Ids(u"a b c d"_s), Ids(u"a b c"_s)), Ids(u"a b c d"_s));
  EXPECT_EQ(MergePlaylist(base, base, Ids(u"b c"_s)), Ids(u"b c"_s));
  // Additions of both sides, each after the song it followed.
  EXPECT_EQ(MergePlaylist(base, Ids(u"a x b c"_s), Ids(u"a b c y"_s)), Ids(u"a x b c y"_s));
  // Removals of both sides.
  EXPECT_EQ(MergePlaylist(base, Ids(u"b c"_s), Ids(u"a b"_s)), Ids(u"b"_s));
  // The own order, and the addition of the other side.
  EXPECT_EQ(MergePlaylist(base, Ids(u"c b a"_s), Ids(u"a b c y"_s)), Ids(u"c y b a"_s));
  // The same song twice, one of them was removed here.
  EXPECT_EQ(MergePlaylist(Ids(u"a b a"_s), Ids(u"a b"_s), Ids(u"a b a c"_s)), Ids(u"a b c"_s));

}

TEST(ServerSyncPlanTest, ChangePlaylist) {

  using ServerSyncPlan::ChangePlaylist;
  using Type = ServerSyncPlan::PlaylistChange::Type;
  EXPECT_EQ(ChangePlaylist(Ids(u"a b"_s), Ids(u"a b"_s)).type, Type::None);
  EXPECT_EQ(ChangePlaylist(Ids(u"a b"_s), Ids(u"a b c d"_s)).type, Type::Append);
  EXPECT_EQ(ChangePlaylist(Ids(u"a b"_s), Ids(u"a b c d"_s)).song_ids, Ids(u"c d"_s));
  EXPECT_EQ(ChangePlaylist(Ids(u"a b c d"_s), Ids(u"b d"_s)).type, Type::Remove);
  EXPECT_EQ(ChangePlaylist(Ids(u"a b c d"_s), Ids(u"b d"_s)).indexes, (QList<int>{2, 0}));
  EXPECT_EQ(ChangePlaylist(Ids(u"a b"_s), Ids(u"b a"_s)).type, Type::Replace);

}

TEST(ServerSyncPlanTest, MovePlaylist) {

  const auto apply = [](const QString &from, const QString &to) {
    QStringList current = Ids(from);
    const QList<QPair<int, int>> moves = ServerSyncPlan::MovePlaylist(current, Ids(to));
    for (const QPair<int, int> &move : moves) current.move(move.first, move.second);
    EXPECT_EQ(current, Ids(to)) << from.toStdString();
    return moves.count();
  };
  EXPECT_EQ(apply(u"a b c d"_s, u"a b c d"_s), 0);
  EXPECT_EQ(apply(u"a b c d"_s, u"b c d a"_s), 1);
  EXPECT_EQ(apply(u"a b c d"_s, u"d a b c"_s), 1);
  EXPECT_LE(apply(u"a b c d"_s, u"d c b a"_s), 3);
  EXPECT_LE(apply(u"a b a c"_s, u"c a b a"_s), 1);

}

TEST(ServerSyncPlanTest, CutQueue) {

  ServerSyncPlan::Queue queue = ServerSyncPlan::CutQueue({u"a"_s, QString(), u"b"_s, u"c"_s}, 2, 1000, kNow);
  EXPECT_TRUE(queue.is_valid());
  EXPECT_EQ(queue.song_ids, Ids(u"a b c"_s));
  EXPECT_EQ(queue.index, 1);
  EXPECT_EQ(queue.skipped, 1);
  // A song of this device is playing.
  EXPECT_FALSE(ServerSyncPlan::CutQueue({u"a"_s, QString()}, 1, 0, kNow).is_valid());

  QStringList many;
  for (int i = 0; i < 2000; ++i) many << QString::number(i);
  queue = ServerSyncPlan::CutQueue(many, 1000, 0, kNow);
  EXPECT_EQ(queue.song_ids.count(), ServerSyncPlan::kMaxQueue);
  EXPECT_EQ(queue.song_ids[queue.index], u"1000"_s);
  queue = ServerSyncPlan::CutQueue(many, 1999, 0, kNow);
  EXPECT_EQ(queue.song_ids.count(), ServerSyncPlan::kMaxQueue);
  EXPECT_EQ(queue.song_ids[queue.index], u"1999"_s);

}

TEST(ServerSyncPlanTest, WholeStarsAreRoundedUp) {

  EXPECT_EQ(ServerSyncPlan::WholeStars(0.0F), 0);
  EXPECT_EQ(ServerSyncPlan::WholeStars(0.1F), 1);
  EXPECT_EQ(ServerSyncPlan::WholeStars(0.6F), 3);
  EXPECT_EQ(ServerSyncPlan::WholeStars(0.7F), 4);
  EXPECT_EQ(ServerSyncPlan::WholeStars(1.0F), 5);

}

TEST(ServerSyncPlanTest, ScrobbleIsOnlyRepeatedIfItIsMissing) {

  EXPECT_TRUE(ServerSyncPlan::WasCounted(kNow, kNow));
  EXPECT_TRUE(ServerSyncPlan::WasCounted(kNow - 1000, kNow));
  EXPECT_FALSE(ServerSyncPlan::WasCounted(kNow - kHour, kNow));
  // The server doesn't tell.
  EXPECT_TRUE(ServerSyncPlan::WasCounted(0, kNow));

}

TEST(ServerSyncPlanTest, ParseTime) {

  EXPECT_EQ(ServerSyncPlan::ParseTime(u"2027-01-02T14:26:40.000Z"_s), 1798900000000);
  EXPECT_EQ(ServerSyncPlan::ParseTime(u"2027-01-02T14:26:40"_s), 1798900000000);
  EXPECT_EQ(ServerSyncPlan::ParseTime(u"2027-01-02T15:26:40+01:00"_s), 1798900000000);
  EXPECT_EQ(ServerSyncPlan::ParseTime(u"gestern"_s), 0);
  EXPECT_EQ(ServerSyncPlan::ParseTime(QString()), 0);

}

// State

TEST(ServerSyncStateTest, IsKept) {

  QTemporaryDir directory;
  const QString filename = directory.filePath(u"state.json"_s);
  {
    ServerSyncState state(filename);
    EXPECT_FALSE(state.has_active());
    state.SetActive(Content::Ratings, true);
    state.RememberSong({u"k1"_s, u"k2"_s}, u"7"_s);
    state.SetSent({{u"w:Buch"_s, kNow}});
    state.SetMark(u"7"_s, true);
    state.SetRating(u"7"_s, 0.7F);
    state.SetFavorite(u"8"_s, false);
    state.EditPlaylist(u"p"_s, Ids(u"a b"_s), Ids(u"a"_s));
    state.SetConnected(4, {u"p"_s, Ids(u"a"_s)});
    state.RememberPlaylist({u"p"_s, u"Liste"_s, Ids(u"a b"_s), kNow});
  }
  const ServerSyncState state(filename);
  EXPECT_TRUE(state.IsActive(Content::Ratings));
  EXPECT_FALSE(state.IsActive(Content::Positions));
  EXPECT_EQ(state.SongId(u"k2"_s), u"7"_s);
  EXPECT_EQ(state.sent().value(u"w:Buch"_s), kNow);
  EXPECT_TRUE(state.HasMark(u"7"_s));
  EXPECT_FLOAT_EQ(state.PendingRatings().value(u"7"_s).rating, 0.7F);
  EXPECT_FALSE(state.pending_favorites().value(u"8"_s, true));
  EXPECT_EQ(state.playlist_edits().value(u"p"_s).mine, Ids(u"a"_s));
  EXPECT_EQ(state.connected().value(4).id, u"p"_s);
  ASSERT_EQ(state.DeletedPlaylists().count(), 1);
  EXPECT_EQ(state.DeletedPlaylists()[0].name, u"Liste"_s);

}

TEST(ServerSyncStateTest, HalfStarStaysUntilTheServerHasAnotherValue) {

  ServerSyncState state;
  state.SetRating(u"1"_s, 0.7F);
  // Not sent yet, whatever the server has.
  EXPECT_FLOAT_EQ(state.ResolveRating(u"1"_s, 2, 0.4F), 0.7F);
  state.RatingSent(u"1"_s, 0.7F, 4);
  EXPECT_TRUE(state.PendingRatings().isEmpty());
  EXPECT_FLOAT_EQ(state.ResolveRating(u"1"_s, 4, 0.8F), 0.7F);
  EXPECT_FLOAT_EQ(state.ResolveRating(u"1"_s, 3, 0.6F), 0.6F);
  // And it doesn't come back.
  EXPECT_FLOAT_EQ(state.ResolveRating(u"1"_s, 4, 0.8F), 0.8F);

}

TEST(ServerSyncStateTest, ChangedWhileSendingStaysPending) {

  ServerSyncState state;
  state.SetRating(u"1"_s, 0.4F);
  state.SetRating(u"1"_s, 1.0F);
  state.RatingSent(u"1"_s, 0.4F, 2);
  EXPECT_EQ(state.PendingRatings().count(), 1);

}

TEST(ServerSyncStateTest, DeletedPlaylistIsKeptFor30Days) {

  ServerSyncState state;
  state.RememberPlaylist({u"p"_s, u"Liste"_s, Ids(u"a"_s), 0});
  state.EditPlaylist(u"p"_s, Ids(u"a"_s), Ids(u"a b"_s));
  state.PlaylistsSeen({u"p"_s}, kNow);
  EXPECT_TRUE(state.DeletedPlaylists().isEmpty());
  state.PlaylistsSeen({}, kNow);
  EXPECT_EQ(state.DeletedPlaylists().count(), 1);
  EXPECT_TRUE(state.playlist_edits().isEmpty());
  state.PlaylistsSeen({}, kNow + ServerSyncState::kKeepDeletedMsec + 1);
  EXPECT_TRUE(state.DeletedPlaylists().isEmpty());

}

// Sync

TEST_F(ServerSyncTest, NothingIsRequestedWhileEverythingIsOff) {

  Store(MakeRecord(u"Buch"_s, u"1"_s, 2000, kNow - 1000));
  sync_->Playing(MakeSong(u"1"_s));
  sync_->Rate({u"1"_s}, 1.0F);
  sync_->SetFavorite({u"1"_s}, true);
  sync_->SyncSoon();
  Process();
  EXPECT_TRUE(api_->requests.isEmpty()) << api_->requests.join(u',').toStdString();

}

TEST_F(ServerSyncTest, PreviewOnlyReads) {

  api_->positions << MakePosition(u"1"_s, 1000, kNow - 1000);
  ServerSync::Preview preview;
  sync_->LoadPreview(Content::Positions, [&preview](const ServerSync::Result &result, const ServerSync::Preview &p) { EXPECT_TRUE(result.ok); preview = p; });
  Process();
  EXPECT_EQ(preview.take, 1);
  EXPECT_EQ(preview.send, 0);
  EXPECT_EQ(api_->requests, QStringList{u"positions"_s});
  EXPECT_TRUE(store_->Records().isEmpty());
  EXPECT_FALSE(sync_->IsActive(Content::Positions));

}

TEST_F(ServerSyncTest, PositionsInBothDirections) {

  const Song song = MakeSong(u"2"_s, u"Zweites"_s);
  TurnOn(Content::Positions);
  EXPECT_TRUE(QFile::exists(directory_.filePath(u"hoerpositionen.vor-server.json"_s)) || store_->Records().isEmpty());
  sync_->Playing(song);
  api_->positions << MakePosition(u"1"_s, 1000, kNow - 1000);
  ResumeRecord record = MakeRecord(u"Zweites"_s, u"2"_s, 5000, kNow - 500);
  record.track = WorkKey::SongKey(song);
  Store(record);
  sync_->SyncSoon();
  Process();
  EXPECT_EQ(store_->Get(u"w:Buch"_s).pos_ms, 1000);
  EXPECT_EQ(api_->requests.count(u"put 2"_s), 1) << api_->requests.join(u',').toStdString();
  // The position that was taken over isn't sent back.
  EXPECT_FALSE(api_->requests.contains(u"put 1"_s));

  api_->requests.clear();
  sync_->SyncSoon();
  Process();
  EXPECT_EQ(api_->requests.count(u"put 2"_s), 0);

}

TEST_F(ServerSyncTest, AbortedAnswerChangesNothing) {

  TurnOn(Content::Positions);
  Store(MakeRecord(u"Buch"_s, u"1"_s, 2000, kNow - 1000));
  api_->fail_after = 0;
  api_->failure.unclear = true;
  api_->failure.error = u"kaputt"_s;
  sync_->SyncSoon();
  Process();
  EXPECT_EQ(sync_->error(), u"kaputt"_s);
  EXPECT_EQ(store_->Get(u"w:Buch"_s).pos_ms, 2000);

  api_->fail_after = -1;
  sync_->SyncSoon();
  Process();
  EXPECT_TRUE(sync_->error().isEmpty());

}

TEST(ServerSyncPlanTest, WrongClockOfTheServerDoesNotWinAgain) {

  // Taken over once, listened here later.
  const ServerSyncPlan::Positions plan = Plan({MakePosition(u"1"_s, 1000, kNow + kHour, false)}, {MakeRecord(u"Buch"_s, u"1"_s, 90000, kNow - 1000)}, {{u"w:Buch"_s, kNow - 5000}});
  EXPECT_TRUE(plan.take.isEmpty());
  EXPECT_EQ(plan.put.count(), 1);

}

TEST(ServerSyncPlanTest, InterruptedReplaceIsFinished) {

  QStringList base;
  for (int i = 0; i < 450; ++i) base << QString::number(i);
  QStringList mine = base;
  std::reverse(mine.begin(), mine.end());
  EXPECT_TRUE(ServerSyncPlan::IsInterruptedReplace(base, mine, base + mine.first(200)));
  EXPECT_TRUE(ServerSyncPlan::IsInterruptedReplace(base, mine, base + mine));
  EXPECT_TRUE(ServerSyncPlan::IsInterruptedReplace(base, mine, base.first(50) + mine));
  EXPECT_FALSE(ServerSyncPlan::IsInterruptedReplace(base, mine, base));
  EXPECT_FALSE(ServerSyncPlan::IsInterruptedReplace(base, mine, mine));
  EXPECT_FALSE(ServerSyncPlan::IsInterruptedReplace(base, mine, base + QStringList{u"x"_s}));
  EXPECT_FALSE(ServerSyncPlan::IsInterruptedReplace(base.first(3), mine.last(3), base.first(3) + mine.last(3)));

}

TEST_F(ServerSyncTest, ErrorOfOneSongDoesNotStopTheOthers) {

  TurnOn(Content::Ratings);
  api_->fail_once = true;
  api_->failure.code = 50;
  sync_->Rate({u"1"_s, u"2"_s}, 0.8F);
  Process();
  EXPECT_EQ(api_->requests, (QStringList{u"rate 1 4"_s, u"rate 2 4"_s}));
  EXPECT_EQ(sync_->state()->PendingRatings().keys(), QStringList{u"1"_s});

}

TEST_F(ServerSyncTest, RefusedLoginStopsEverything) {

  TurnOn(Content::Ratings);
  api_->fail_once = true;
  api_->failure.code = 40;
  sync_->Rate({u"1"_s, u"2"_s}, 0.8F);
  Process();
  EXPECT_EQ(api_->requests, QStringList{u"rate 1 4"_s});

}

TEST_F(ServerSyncTest, IncompletePlaylistIsNotChanged) {

  TurnOn(Content::Playlists);
  api_->playlists[u"p"_s] = Ids(u"a b"_s);
  api_->incomplete = true;
  sync_->EditPlaylist(u"p"_s, Ids(u"a b"_s), Ids(u"a"_s));
  Process();
  EXPECT_EQ(api_->playlists[u"p"_s], Ids(u"a b"_s));
  EXPECT_TRUE(sync_->state()->playlist_edits().isEmpty());
  EXPECT_FALSE(sync_->error().isEmpty());

}

TEST_F(ServerSyncTest, IncompleteListDoesNotDeletePlaylists) {

  TurnOn(Content::Playlists);
  sync_->state()->RememberPlaylist(ServerSyncState::PlaylistCopy{u"p"_s, u"p"_s, Ids(u"a"_s), 0});
  api_->incomplete = true;
  sync_->LoadPlaylists([](const ServerSyncApi::Result&, const ServerSyncApi::PlaylistList&) {});
  EXPECT_TRUE(sync_->DeletedPlaylists().isEmpty());
  api_->incomplete = false;
  sync_->LoadPlaylists([](const ServerSyncApi::Result&, const ServerSyncApi::PlaylistList&) {});
  EXPECT_EQ(sync_->DeletedPlaylists().count(), 1);

}

TEST_F(ServerSyncTest, ErrorOfOneContentDoesNotStopTheOthers) {

  TurnOn(Content::Ratings);
  TurnOn(Content::Queue);
  api_->fail_once = true;
  api_->failure.code = 50;
  api_->failure.error = u"verboten"_s;
  sync_->Rate({u"1"_s}, 0.8F);
  sync_->QueueChanged(ServerSyncPlan::CutQueue(Ids(u"a b"_s), 1, 5000, kNow));
  Process();
  EXPECT_EQ(api_->requests, (QStringList{u"rate 1 4"_s, u"save a b"_s}));
  EXPECT_EQ(sync_->error(), u"verboten"_s);
  EXPECT_EQ(sync_->state()->PendingRatings().count(), 1);

}

TEST_F(ServerSyncTest, ServerWithoutCommentsRemembersTheOwnPositions) {

  api_->comments = false;
  const Song song = MakeSong(u"2"_s);
  TurnOn(Content::Positions);
  sync_->Playing(song);
  ResumeRecord record = MakeRecord(u"Buch"_s, u"2"_s, 5000, kNow - 500);
  record.track = WorkKey::SongKey(song);
  Store(record);
  sync_->SyncSoon();
  Process();
  ASSERT_EQ(api_->positions.count(), 1);

  record.state = QLatin1String(ResumeRecord::kStateFinished);
  record.t = MakeRecord(u"Buch"_s, u"2"_s, 0, kNow - 100).t;
  Store(record);
  sync_->SyncSoon();
  Process();
  EXPECT_TRUE(api_->positions.isEmpty());

}

TEST_F(ServerSyncTest, PendingChangesSurviveAndOnlyGoToTheirServer) {

  TurnOn(Content::Ratings);
  api_->ready = false;
  sync_->Rate({u"1"_s}, 0.8F);
  Process();
  EXPECT_TRUE(api_->requests.isEmpty());

  // Another server starts without anything switched on.
  api_->ready = true;
  api_->account_name = u"https://anderer.example\nuser"_s;
  sync_->AccountChanged();
  Process();
  EXPECT_FALSE(sync_->IsActive(Content::Ratings));
  EXPECT_TRUE(api_->requests.isEmpty());

  // The change is sent after a restart.
  Create();
  Process();
  EXPECT_TRUE(sync_->IsActive(Content::Ratings));
  EXPECT_EQ(api_->requests, QStringList{u"rate 1 4"_s});

}

TEST_F(ServerSyncTest, HalfStarBackAndForth) {

  TurnOn(Content::Ratings);
  QSignalSpy spy(&*sync_, &ServerSync::HalfStarRounded);
  sync_->Rate({u"1"_s}, 0.7F);
  Process();
  EXPECT_EQ(spy.count(), 1);
  EXPECT_EQ(api_->ratings.value(u"1"_s), 4);
  EXPECT_FLOAT_EQ(sync_->ResolveRating(u"1"_s, 4, 0.8F), 0.7F);
  EXPECT_FLOAT_EQ(sync_->ResolveRating(u"1"_s, 5, 1.0F), 1.0F);
  sync_->Rate({u"1"_s}, 0.0F);
  Process();
  EXPECT_EQ(api_->ratings.value(u"1"_s), 0);
  EXPECT_EQ(spy.count(), 1);

}

TEST_F(ServerSyncTest, FavoritesShowThePendingChange) {

  TurnOn(Content::Favorites);
  api_->favorites << MakeSong(u"1"_s) << MakeSong(u"2"_s);
  api_->fail_after = 0;
  sync_->SetFavorite({u"1"_s}, false);
  Process();
  EXPECT_EQ(api_->requests, QStringList{u"unstar 1"_s});
  api_->fail_after = -1;
  SongList favorites;
  sync_->LoadFavorites([&favorites](const ServerSync::Result &result, const SongList &songs) { EXPECT_TRUE(result.ok); favorites = songs; });
  Process();
  ASSERT_EQ(favorites.count(), 1);
  EXPECT_EQ(favorites[0].song_id(), u"2"_s);

}

TEST_F(ServerSyncTest, OwnQueueIsNotOffered) {

  TurnOn(Content::Queue);
  QSignalSpy spy(&*sync_, &ServerSync::QueueOffered);
  sync_->QueueChanged(ServerSyncPlan::CutQueue(Ids(u"a b"_s), 1, 5000, kNow));
  Process();
  EXPECT_EQ(api_->requests, QStringList{u"save a b"_s});
  sync_->SyncSoon();
  Process();
  EXPECT_EQ(spy.count(), 0);

  // Another device continued with it, it's offered once.
  api_->queue.position_ms = 99000;
  api_->queue.changed_ms = kNow + kHour;
  sync_->SyncSoon();
  Process();
  ASSERT_EQ(spy.count(), 1);
  sync_->QueueAnswered(api_->queue);
  sync_->SyncSoon();
  Process();
  EXPECT_EQ(spy.count(), 1);

}

TEST_F(ServerSyncTest, LateQueueDoesNotReplaceANewerOne) {

  TurnOn(Content::Queue);
  QSignalSpy spy(&*sync_, &ServerSync::QueueOffered);
  api_->queue.songs << MakeSong(u"x"_s);
  api_->queue.changed_ms = kNow + 1000;
  now_ = kNow + 2 * kHour;
  sync_->QueueChanged(ServerSyncPlan::CutQueue(Ids(u"a b"_s), 1, 5000, kNow));
  Process();
  EXPECT_EQ(spy.count(), 1);
  EXPECT_FALSE(api_->requests.contains(u"save a b"_s));

}

TEST_F(ServerSyncTest, PlaylistChangedOnBothSides) {

  api_->playlists[u"p"_s] = Ids(u"a b c"_s);
  TurnOn(Content::Playlists);
  sync_->EditPlaylist(u"p"_s, Ids(u"a b c"_s), Ids(u"a c"_s));
  api_->playlists[u"p"_s] = Ids(u"a b c d"_s);
  Process();
  EXPECT_EQ(api_->playlists.value(u"p"_s), Ids(u"a c d"_s));
  EXPECT_TRUE(sync_->state()->playlist_edits().isEmpty());

  // The next change is made on what is shown here, which doesn't have the song of the other side yet.
  sync_->EditPlaylist(u"p"_s, Ids(u"a c"_s), Ids(u"c a"_s));
  Process();
  EXPECT_EQ(api_->playlists.value(u"p"_s), Ids(u"c d a"_s));

}

TEST_F(ServerSyncTest, DeletedPlaylistCanBeRestored) {

  api_->playlists[u"p"_s] = Ids(u"a b"_s);
  TurnOn(Content::Playlists);
  ServerSyncApi::Playlist playlist;
  playlist.id = u"p"_s;
  playlist.name = u"Liste"_s;
  sync_->DeletePlaylist(playlist, [](const ServerSync::Result &result) { EXPECT_TRUE(result.ok); });
  Process();
  EXPECT_TRUE(api_->playlists.isEmpty());
  ASSERT_EQ(sync_->DeletedPlaylists().count(), 1);
  sync_->RestorePlaylist(sync_->DeletedPlaylists()[0], [](const ServerSync::Result &result) { EXPECT_TRUE(result.ok); });
  Process();
  EXPECT_EQ(api_->playlists.value(u"Liste"_s), Ids(u"a b"_s));
  EXPECT_TRUE(sync_->DeletedPlaylists().isEmpty());

}

TEST(ServerSyncConnectorTest, SongIds) {

  Song local(Song::Source::Collection);
  local.set_valid(true);
  QStringList song_ids;
  EXPECT_TRUE(ServerSyncConnector::SongIds(Song::Source::Subsonic, SongList() << MakeSong(u"1"_s) << local, &song_ids));
  EXPECT_EQ(song_ids, (QStringList{u"1"_s, QString()}));
  // A song of the server that couldn't be loaded must not look like it was removed.
  EXPECT_FALSE(ServerSyncConnector::SongIds(Song::Source::Subsonic, SongList() << MakeSong(u"1"_s) << Song(Song::Source::Subsonic), &song_ids));

}

// Answers of the servers

#ifdef HAVE_SUBSONIC

namespace {
QJsonObject Json(const char *json) {
  return QJsonDocument::fromJson(json).object();
}
}  // namespace

TEST(SubsonicSyncApiTest, ParseReply) {

  QJsonObject response;
  EXPECT_TRUE(SubsonicSyncApi::ParseReply(QNetworkReply::NoError, 200, R"({"subsonic-response":{"status":"ok"}})", &response).ok);

  ServerSyncApi::Result result = SubsonicSyncApi::ParseReply(QNetworkReply::NoError, 200, R"({"subsonic-response":{"status":"failed","error":{"code":70,"message":"weg"}}})", &response);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.not_found);
  EXPECT_FALSE(result.unclear);
  EXPECT_EQ(result.error, u"weg"_s);

  // A request that never reached the server, and one without an answer.
  EXPECT_FALSE(SubsonicSyncApi::ParseReply(QNetworkReply::ConnectionRefusedError, 0, QByteArray(), &response).unclear);
  EXPECT_TRUE(SubsonicSyncApi::ParseReply(QNetworkReply::TimeoutError, 0, QByteArray(), &response).unclear);
  EXPECT_TRUE(SubsonicSyncApi::ParseReply(QNetworkReply::UnknownServerError, 502, "<html>", &response).unclear);
  result = SubsonicSyncApi::ParseReply(QNetworkReply::ContentNotFoundError, 404, "<html>", &response);
  EXPECT_FALSE(result.unclear);
  EXPECT_TRUE(result.unsupported);

}

TEST(SubsonicSyncApiTest, ParseBookmarks) {

  // IDs as numbers, a broken entry, a single object instead of a list.
  const ServerSyncPlan::ServerPositionList positions = SubsonicSyncApi::ParseBookmarks(Json(R"({"bookmarks":{"bookmark":[
    {"position":65000,"comment":"Quavel 2027-01-02T14:26:40.123Z @65000","changed":"2027-01-02T20:00:00Z","entry":{"id":7,"title":"Kapitel 1","album":"Buch","duration":600}},
    {"position":1000,"comment":"","changed":"2027-01-02T14:26:40Z","entry":{"id":"8","title":"Kapitel 2"}},
    {"position":1000},
    "kaputt"]}})"));
  ASSERT_EQ(positions.count(), 2);
  EXPECT_EQ(positions[0].song.song_id(), u"7"_s);
  EXPECT_EQ(positions[0].song.length_nanosec(), 600000000000);
  EXPECT_TRUE(positions[0].own);
  EXPECT_EQ(positions[0].heard_ms, 1798900000123);
  EXPECT_FALSE(positions[1].own);
  EXPECT_EQ(positions[1].heard_ms, 1798900000000);
  EXPECT_EQ(SubsonicSyncApi::ParseBookmarks(Json(R"({"bookmarks":{"bookmark":{"position":1,"entry":{"id":"1"}}}})")).count(), 1);
  EXPECT_TRUE(SubsonicSyncApi::ParseBookmarks(Json(R"({"bookmarks":{}})")).isEmpty());

}

TEST(SubsonicSyncApiTest, ParseQueue) {

  ServerSyncApi::Queue queue = SubsonicSyncApi::ParseQueue(Json(R"({"playQueue":{"current":"b","position":5000,"changed":"2027-01-02T14:26:40Z","entry":[{"id":"a"},{"id":"b"},{"id":"b"}]}})"));
  EXPECT_EQ(queue.songs.count(), 3);
  EXPECT_EQ(queue.index, 1);
  EXPECT_EQ(queue.position_ms, 5000);
  // The same song twice.
  queue = SubsonicSyncApi::ParseQueue(Json(R"({"playQueueByIndex":{"currentIndex":2,"entry":[{"id":"a"},{"id":"b"},{"id":"b"}]}})"));
  EXPECT_EQ(queue.index, 2);
  queue = SubsonicSyncApi::ParseQueue(Json(R"({"playQueueByIndex":{"currentIndex":99,"entry":[{"id":"a"}]}})"));
  EXPECT_EQ(queue.index, 0);

}

TEST(SubsonicSyncApiTest, ParsePlaylistsAndSongInfo) {

  const ServerSyncApi::PlaylistList playlists = SubsonicSyncApi::ParsePlaylists(Json(R"({"playlists":{"playlist":[{"id":1,"name":"Meine","owner":"User","songCount":3},{"id":"2","name":"Fremd","owner":"andere"},{"id":"3","name":"Klug","owner":"user","readonly":true}]}})"), u"user"_s);
  ASSERT_EQ(playlists.count(), 3);
  EXPECT_FALSE(playlists[0].read_only);
  EXPECT_EQ(playlists[0].song_count, 3);
  EXPECT_TRUE(playlists[1].read_only);
  EXPECT_TRUE(playlists[2].read_only);

  const ServerSyncApi::SongInfo info = SubsonicSyncApi::ParseSongInfo(Json(R"({"id":"1","userRating":4,"playCount":12,"played":"2027-01-02T14:26:40Z","starred":"2026-01-01T00:00:00Z"})"));
  EXPECT_FLOAT_EQ(info.rating, 0.8F);
  EXPECT_EQ(info.playcount, 12);
  EXPECT_EQ(info.played_ms, 1798900000000);
  EXPECT_TRUE(info.favorite);
  EXPECT_EQ(SubsonicSyncApi::ParseSongInfo(Json(R"({"id":"1"})")).playcount, -1);

}

#endif  // HAVE_SUBSONIC

#ifdef HAVE_JELLYFIN

TEST(JellyfinSyncApiTest, ParsePositions) {

  const QJsonObject response = QJsonDocument::fromJson(R"({"Items":[
    {"Id":"a","Type":"AudioBook","Name":"Kapitel 1","Album":"Buch","Artists":["Autor"],"RunTimeTicks":6000000000,"UserData":{"PlaybackPositionTicks":650000000,"LastPlayedDate":"2027-01-02T14:26:40.1234567Z","Rating":7,"PlayCount":3}},
    {"Id":"b","Type":"Movie","UserData":{"PlaybackPositionTicks":650000000}},
    {"Id":"c","Type":"Audio","UserData":{"PlaybackPositionTicks":0}}]})").object();
  const ServerSyncPlan::ServerPositionList positions = JellyfinSyncApi::ParsePositions(response);
  ASSERT_EQ(positions.count(), 1);
  EXPECT_EQ(positions[0].position_ms, 65000);
  EXPECT_EQ(positions[0].heard_ms, 1798900000123);
  EXPECT_EQ(positions[0].song.length_nanosec(), 600000000000);
  EXPECT_EQ(positions[0].song.artist(), u"Autor"_s);

  // Half stars are exact.
  const ServerSyncApi::SongInfo info = JellyfinSyncApi::ParseUserData(u"a"_s, response["Items"_L1].toArray()[0].toObject()["UserData"_L1].toObject());
  EXPECT_FLOAT_EQ(info.rating, 0.7F);
  EXPECT_EQ(info.playcount, 3);

}

#endif  // HAVE_JELLYFIN
