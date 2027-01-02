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
#include <map>
#include <memory>
#include <vector>

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QUuid>

#include "collection/collectionbackend.h"
#include "constants/timeconstants.h"
#include "core/memorydatabase.h"
#include "core/song.h"
#include "includes/shared_ptr.h"
#include "sync/localplaylists.h"
#include "sync/playlistsyncmodule.h"
#include "sync/syncdocument.h"
#include "sync/syncfolder.h"
#include "sync/syncplaylists.h"
#include "sync/syncsongs.h"
#include "sync/syncsongtracker.h"
#include "sync/syncstate.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=returning-void-expression

namespace {

const QString kDeviceA = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
const QString kDeviceB = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;

QJsonObject SharedCases() {
  QFile file(QStringLiteral(STRAWBERRYTAG_SYNC_DATA_DIR) + u"/playlists.json"_s);
  if (!file.open(QIODevice::ReadOnly)) return QJsonObject();
  return QJsonDocument::fromJson(file.readAll()).object();
}

// A UUID of one repeated digit, and back.
QString Id(const QChar c) { return u"%1-%2-%2-%2-%3"_s.arg(QString(8, c), QString(4, c), QString(12, c)); }
QString ListId(const QString &name) { return name == "favorites"_L1 ? name : Id(name[0]); }

SongRef Ref(const QChar c) {
  SongRef ref;
  ref.keys << u"meta:band|album|0|1|%1|10"_s.arg(c);
  ref.title = c;
  return ref;
}

// The files of all devices, as far as they have arrived.
using Files = std::map<QString, std::vector<QJsonObject>>;

// One device with only the rules. Its playlists always show what it knows.
class Device {
 public:
  Device(const QString &device_id, qint64 *now, SyncPlaylists::Random random)
      : clock(device_id, [now]() { return *now; }),
        lists(&clock, nullptr, [](const SongRef &song) { return song.title.isEmpty() ? -1 : static_cast<qint64>(song.title[0].unicode()); }, std::move(random)) {}

  void Edit(const QString &list, const QString &name, const QList<SyncPlaylists::Entry> &entries, const QSet<QString> &unavailable = QSet<QString>(), const SyncPlaylists::Joining joining = SyncPlaylists::Joining::No) {
    if (!lists.locals().contains(list)) {
      SyncPlaylists::Local local;
      local.playlist = list;
      local.name = name;
      lists.SetLocal(list, local);
    }
    missing += unavailable;
    lists.TakeLocal(list, name, entries, missing, joining);
  }

  std::vector<QJsonObject> Write() const {
    std::vector<QJsonObject> files;
    for (int i = 0; i < SyncPlaylists::kFileCount; ++i) files.push_back(lists.OwnFile(i));
    return files;
  }

  void Read(const Files &files) {
    for (const auto &[device, contents] : files) {
      if (device == clock.device_id()) continue;
      for (int i = 0; i < SyncPlaylists::kFileCount; ++i) lists.TakeIn(device, i, SyncPlaylists::ReadFile(contents[static_cast<size_t>(i)], device));
    }
    Project();
  }

  void Project() {
    const QStringList known = lists.locals().keys();
    for (const QString &list : known) {
      const QString twin = lists.FindTwin(list);
      if (!twin.isEmpty()) lists.Replace(list, twin);
    }
    const QStringList all = lists.lists() + lists.locals().keys();
    for (const QString &list : all) {
      if (!lists.IsAlive(list)) {
        lists.RemoveLocal(list);
        continue;
      }
      SyncPlaylists::Local local;
      local.playlist = list;
      local.name = lists.name(list);
      for (const SyncPlaylists::TargetItem &item : lists.Target(list)) {
        if (!missing.contains(item.id)) local.shown << item.id;
      }
      lists.SetLocal(list, local);
    }
  }

  QList<SyncPlaylists::Entry> Entries(const QString &list) const {
    QHash<QString, SongRef> songs;
    for (const SyncPlaylists::TargetItem &item : lists.Target(list)) songs.insert(item.id, item.song);
    QList<SyncPlaylists::Entry> entries;
    const QStringList shown = lists.local(list).shown;
    for (const QString &id : shown) entries << SyncPlaylists::Entry{ id, songs.value(id) };
    return entries;
  }

  // Everything that is shown, for comparing devices.
  QStringList Everything() const {
    QStringList result;
    for (const QString &list : lists.lists()) {
      if (!lists.IsAlive(list)) continue;
      QString line = list + u' ' + lists.name(list) + u':';
      for (const SyncPlaylists::TargetItem &item : lists.Target(list)) line += u' ' + item.id + u'=' + item.song.title;
      result << line;
    }
    return result;
  }

  SyncClock clock;
  SyncPlaylists lists;
  QSet<QString> missing;
};

// "abc" are items with the songs a, b and c, ["1=b"] is the item 1 with the song b.
QList<SyncPlaylists::Entry> ReadEntries(const QJsonValue &value) {
  QList<SyncPlaylists::Entry> entries;
  if (value.isString()) {
    const QString text = value.toString();
    for (const QChar c : text) entries << SyncPlaylists::Entry{ Id(c), Ref(c) };
  }
  const QJsonArray array = value.toArray();
  for (const QJsonValue &entry : array) entries << SyncPlaylists::Entry{ Id(entry.toString()[0]), Ref(entry.toString()[2]) };
  return entries;
}

}  // namespace

// The same file as in the Android tests (SyncPlaylistsTest.kt), both apps have to come to the same results.
TEST(SyncPlaylistsTest, SharedPositions) {

  const QJsonArray positions = SharedCases()["positions"_L1].toArray();
  ASSERT_FALSE(positions.isEmpty());
  for (const QJsonValue &entry : positions) {
    SCOPED_TRACE(entry["case"_L1].toString().toStdString());
    const QStringList result = SyncPlaylists::Positions(entry["after"_L1].toString(), entry["before"_L1].toString(), entry["count"_L1].toInt(), [](const qint64) { return 0LL; });
    EXPECT_EQ(entry["result"_L1].toArray(), QJsonArray::fromStringList(result));
  }

}

TEST(SyncPlaylistsTest, SharedRegisters) {

  const QJsonArray registers = SharedCases()["registers"_L1].toArray();
  ASSERT_FALSE(registers.isEmpty());
  for (const QJsonValue &entry : registers) {
    SCOPED_TRACE(entry["case"_L1].toString().toStdString());
    const SyncPlaylists::Register reg = SyncPlaylists::Register::FromJson(entry["register"_L1].toObject(), entry["head"_L1].toBool());
    EXPECT_EQ(entry["valid"_L1].toBool(), reg.is_valid());
    if (reg.is_valid()) {
      const SyncPlaylists::Register again = SyncPlaylists::Register::FromJson(reg.ToJson(), reg.is_head());
      EXPECT_TRUE(again.is_valid());
      EXPECT_EQ(reg.ToJson(), again.ToJson());
      EXPECT_EQ(entry["register"_L1]["t"_L1], reg.ToJson()["t"_L1]);
    }
  }

}

TEST(SyncPlaylistsTest, SharedEdits) {

  const QJsonArray edits = SharedCases()["edits"_L1].toArray();
  ASSERT_FALSE(edits.isEmpty());
  for (const QJsonValue &entry : edits) {
    SCOPED_TRACE(entry["case"_L1].toString().toStdString());
    qint64 now = 1798812000000;
    std::map<QString, std::unique_ptr<Device>> devices;
    for (const QString &name : {u"a"_s, u"b"_s, u"c"_s}) {
      // Each device starts at another place at the end of a list.
      const qint64 number = name[0].unicode() - u'a';
      devices[name] = std::make_unique<Device>(QString(32, name[0]), &now, [number](const qint64 bound) { return bound * number / 3; });
    }
    Files files;
    const auto sync = [&devices, &files]() {
      for (int i = 0; i < 2; ++i) {
        for (const auto &[name, device] : devices) files[device->clock.device_id()] = device->Write();
        for (const auto &[name, device] : devices) device->Read(files);
      }
    };

    const QJsonArray steps = entry["steps"_L1].toArray();
    for (const QJsonValue &step : steps) {
      const QString action = step[0].toString();
      now += 10;
      if (action == "sync"_L1) {
        sync();
        continue;
      }
      if (action == "wait"_L1) {
        now += step[1].toInteger();
        continue;
      }
      Device &device = *devices.at(step[1].toString());
      const QString list = ListId(step[2].toString(u"0"_s));
      if (action == "edit"_L1) {
        QSet<QString> unavailable;
        const QString missing = step[5].toString();
        for (const QChar c : missing) unavailable << Id(c);
        device.Edit(list, step[3].toString(), ReadEntries(step[4]), unavailable);
      }
      else if (action == "join"_L1) device.Edit(list, step[3].toString(), ReadEntries(step[4]), QSet<QString>(), SyncPlaylists::Joining::Yes);
      else if (action == "remove_song"_L1) {
        QList<SyncPlaylists::Entry> entries = device.Entries(list);
        entries.removeIf([&step](const SyncPlaylists::Entry &item) { return item.song.title == step[3].toString(); });
        device.Edit(list, QString(), entries);
      }
      else if (action == "delete"_L1) device.lists.Delete(list);
      else if (action == "restore"_L1) device.lists.Restore(list);
      else if (action == "write"_L1) files[device.clock.device_id()] = device.Write();
      else if (action == "read"_L1) device.Read(files);
      else if (action == "clean"_L1 || action == "stale"_L1) {
        device.lists.Clean(action == "stale"_L1);
        device.Project();
      }
      else FAIL() << action.toStdString();
    }
    now += 10;
    sync();

    const QJsonObject expected = entry["result"_L1].toObject();
    for (const auto &[name, device] : devices) {
      SCOPED_TRACE(name.toStdString());
      QStringList alive;
      for (const QString &list : device->lists.lists()) {
        if (device->lists.IsAlive(list)) alive << list;
      }
      EXPECT_EQ(expected.count(), alive.count());
      for (auto it = expected.constBegin(); it != expected.constEnd(); ++it) {
        const QString list = ListId(it.key());
        const QJsonObject result = it.value().toObject();
        EXPECT_EQ(result["name"_L1].toString(), device->lists.name(list));
        QString items;
        QStringList songs;
        for (const SyncPlaylists::TargetItem &item : device->lists.Target(list)) {
          items += item.id[0];
          songs << item.song.title;
        }
        if (result.contains("items"_L1)) {
          EXPECT_EQ(result["items"_L1].toString(), items);
        }
        if (result.contains("any"_L1)) {
          EXPECT_TRUE(result["any"_L1].toArray().contains(items)) << items.toStdString();
        }
        if (result["sorted"_L1].toBool()) songs.sort();
        if (result.contains("songs"_L1)) {
          EXPECT_EQ(result["songs"_L1].toArray(), QJsonArray::fromStringList(songs));
        }
      }
      EXPECT_EQ(devices.at(u"a"_s)->Everything(), device->Everything());
    }
  }

}

// Whatever happens in whatever order, all devices have the same at the end.
TEST(SyncPlaylistsTest, AllDevicesComeToTheSameResult) {

  for (quint32 seed = 1; seed <= 300; ++seed) {
    SCOPED_TRACE(seed);
    QRandomGenerator random(seed);
    const auto number = [&random](const qint64 bound) { return static_cast<qint64>(random.generate64() % static_cast<quint64>(bound)); };
    qint64 now = 1798812000000;
    std::vector<std::unique_ptr<Device>> devices;
    const int count = 2 + static_cast<int>(number(3));
    for (int i = 0; i < count; ++i) devices.push_back(std::make_unique<Device>(QString(32, QChar(u'a' + i)), &now, number));
    std::vector<Files> arrived(devices.size());
    int next_song = 0;
    const auto new_entry = [&]() {
      QUuid uuid(static_cast<uint>(random.generate()), static_cast<ushort>(next_song), 0x4111, 0x81, 1, 1, 1, 1, 1, 1, 1);
      return SyncPlaylists::Entry{ uuid.toString(QUuid::WithoutBraces), Ref(QChar(u'A' + static_cast<char16_t>(next_song++ % 20))) };
    };
    for (int step = 0; step < 60; ++step) {
      now += number(5);
      const size_t index = static_cast<size_t>(number(count));
      Device &device = *devices[index];
      const QString list = number(5) == 0 ? u"favorites"_s : Id(QChar(u'1' + static_cast<char16_t>(number(3))));
      switch (number(8)) {
        case 0: {  // A file that arrives somewhere.
          const size_t from = static_cast<size_t>(number(count));
          if (from != index) arrived[index][devices[from]->clock.device_id()] = devices[from]->Write();
          break;
        }
        case 1:
          device.Read(arrived[index]);
          break;
        case 2:
          if (list != "favorites"_L1 && number(3) == 0 && device.lists.locals().contains(list)) device.lists.Delete(list);
          break;
        default: {
          // A deleted list is never made again with its old id.
          if (!device.lists.locals().contains(list) && !device.lists.name(list).isEmpty()) break;
          QList<SyncPlaylists::Entry> entries = device.Entries(list);
          const qint64 action = number(4);
          if (action == 0 && !entries.isEmpty()) entries.removeAt(number(entries.count()));
          else if (action == 1 && entries.count() > 1) entries.move(number(entries.count()), number(entries.count()));
          else if (action == 2) entries.insert(number(entries.count() + 1), new_entry());
          else entries << new_entry() << new_entry();
          const QString name = list == "favorites"_L1 ? QString() : number(10) == 0 ? u"Name %1"_s.arg(step) : device.lists.locals().contains(list) ? device.lists.name(list) : u"New"_s;
          device.Edit(list, name, entries);
          QStringList wanted;
          for (const SyncPlaylists::Entry &item : std::as_const(entries)) wanted << item.id;
          QStringList items;
          for (const SyncPlaylists::TargetItem &item : device.lists.Target(list)) items << item.id;
          // What the user made of it is exactly what it is.
          if (list != "favorites"_L1) {
            ASSERT_EQ(wanted, items);
          }
          ASSERT_EQ(wanted, device.lists.local(list).shown);
          break;
        }
      }
    }
    now += 1000;
    for (int i = 0; i < 2; ++i) {
      Files files;
      for (const auto &device : devices) files[device->clock.device_id()] = device->Write();
      for (const auto &device : devices) device->Read(files);
    }
    for (const auto &device : devices) ASSERT_EQ(devices[0]->Everything(), device->Everything());
    // Nothing more to write.
    Files files;
    for (const auto &device : devices) files[device->clock.device_id()] = device->Write();
    for (const auto &device : devices) {
      device->Read(files);
      ASSERT_EQ(files[device->clock.device_id()], device->Write());
    }
  }

}

TEST(SyncPlaylistsTest, AddsTheNewNamesOfSongs) {

  qint64 now = 1798812000000;
  const auto middle = [](const qint64 bound) { return bound / 2; };
  Device a(kDeviceA, &now, middle);
  Device b(kDeviceB, &now, middle);
  const QString list = Id(u'1');
  a.Edit(list, u"Road"_s, { SyncPlaylists::Entry{ Id(u'2'), Ref(u'x') } });
  Files files;
  files[kDeviceA] = a.Write();
  b.Read(files);
  const SyncTimestamp time = a.lists.LatestTimestamp();

  now += 10;
  EXPECT_FALSE(a.lists.UpdateSongs([](const SongRef&) { return SongRef(); }));
  EXPECT_TRUE(a.lists.UpdateSongs([](const SongRef&) { return Ref(u'y'); }));
  EXPECT_FALSE(a.lists.UpdateSongs([](const SongRef&) { return Ref(u'y'); }));
  EXPECT_TRUE(time == a.lists.LatestTimestamp());
  files[kDeviceA] = a.Write();
  b.Read(files);
  const QList<SyncPlaylists::TargetItem> target = b.lists.Target(list);
  ASSERT_EQ(1, target.count());
  EXPECT_EQ(u"y"_s, target.first().song.title);
  EXPECT_EQ(Ref(u'y').keys + Ref(u'x').keys, target.first().song.keys);
  // The items of other devices are theirs.
  EXPECT_FALSE(b.lists.UpdateSongs([](const SongRef&) { return Ref(u'z'); }));

}

TEST(SyncPlaylistsTest, IgnoresATimeInTheFuture) {

  qint64 now = 1798812000000;
  qint64 wrong = now + 50 * SyncPlaylists::kDayMs;
  Device a(kDeviceA, &now, SyncPlaylists::Random());
  Device b(kDeviceB, &wrong, SyncPlaylists::Random());
  a.Edit(Id(u'1'), u"Road"_s, ReadEntries(u"abc"_s));
  b.Read({{kDeviceA, a.Write()}});
  b.Edit(Id(u'1'), u"Wrong"_s, ReadEntries(u"ab"_s));
  a.Read({{kDeviceB, b.Write()}});
  EXPECT_EQ(u"Road"_s, a.lists.name(Id(u'1')));
  EXPECT_EQ(3, a.lists.Target(Id(u'1')).count());
  // It counts when its time has come.
  now += 50 * SyncPlaylists::kDayMs;
  a.Read({{kDeviceB, b.Write()}});
  EXPECT_EQ(u"Wrong"_s, a.lists.name(Id(u'1')));
  EXPECT_EQ(2, a.lists.Target(Id(u'1')).count());

}

TEST(SyncPlaylistsTest, IgnoresRegistersOfOthersInAFile) {

  qint64 now = 1798812000000;
  Device a(kDeviceA, &now, SyncPlaylists::Random());
  a.Edit(Id(u'1'), u"Road"_s, ReadEntries(u"abc"_s));
  int count = 0;
  for (const QJsonObject &file : a.Write()) {
    count += static_cast<int>(SyncPlaylists::ReadFile(file, kDeviceA).count());
    EXPECT_TRUE(SyncPlaylists::ReadFile(file, kDeviceB).isEmpty());
  }
  EXPECT_EQ(4, count);

}

TEST(SyncPlaylistsTest, KeepsWhatIsNotSyncedInItsPlace) {

  const QSet<QString> radio{ u"r"_s, u"s"_s };
  EXPECT_EQ((QStringList{ u"r"_s, u"b"_s, u"s"_s, u"a"_s, u"c"_s }), SyncPlaylists::Arrange({ u"r"_s, u"a"_s, u"b"_s, u"s"_s }, radio, { u"b"_s, u"a"_s, u"c"_s }));
  // The one before it is gone.
  EXPECT_EQ((QStringList{ u"a"_s, u"r"_s }), SyncPlaylists::Arrange({ u"a"_s, u"b"_s, u"r"_s }, radio, { u"a"_s }));

}

TEST(SyncPlaylistsTest, PositionsStayShortAndSorted) {

  QRandomGenerator random(7);
  const auto number = [&random](const qint64 bound) { return static_cast<qint64>(random.generate64() % static_cast<quint64>(bound)); };
  QStringList positions = SyncPlaylists::Positions(QString(), QString(), 1, number);
  // Always at the same place, and at the end.
  for (int i = 0; i < 2000; ++i) {
    const QString position = SyncPlaylists::Positions(positions.value(0), positions.value(1), 1, number).first();
    ASSERT_LT(positions[0], position);
    if (positions.count() > 1) {
      ASSERT_LT(position, positions[1]);
    }
    ASSERT_LE(position.length(), 200);
    if (position.length() > 64) break;
    positions.insert(1, position);
  }
  QString last = positions.last();
  for (int i = 0; i < 20000; ++i) {
    const QString position = SyncPlaylists::Positions(last, QString(), 1, number).first();
    ASSERT_LT(last, position);
    last = position;
  }
  EXPECT_LE(last.length(), 16);
  const QStringList many = SyncPlaylists::Positions(u"V"_s, u"V00000001"_s, 20000, number);
  ASSERT_EQ(20000, many.count());
  EXPECT_TRUE(std::is_sorted(many.begin(), many.end()));
  EXPECT_LT(u"V"_s, many.first());
  EXPECT_LT(many.last(), u"V00000001"_s);

}

namespace {

Song MakeSong(const QString &title) {
  Song song(Song::Source::Collection);
  song.Init(title, u"Band"_s, u"Album"_s, 182000 * kNsecPerMsec);
  song.set_directory_id(1);
  song.set_url(QUrl::fromLocalFile(u"/a/album/%1.mp3"_s.arg(title)));
  song.set_filetype(Song::FileType::MPEG);
  song.set_valid(true);
  song.set_mtime(1);
  song.set_ctime(1);
  song.set_filesize(1);
  return song;
}

bool WaitFor(const std::function<bool()> &condition) {
  // New songs are looked at after some seconds.
  for (int i = 0; i < 3000 && !condition(); ++i) QTest::qWait(5);
  return condition();
}

// The playlists of a computer without the player.
class FakePlaylists : public LocalPlaylists {
 public:
  struct Playlist {
    QString name;
    bool star = true;
    bool open = false;
    QList<Entry> entries;
  };

  explicit FakePlaylists(SharedPtr<CollectionBackend> backend) : backend_(backend) {}

  QStringList playlists() const override {
    QStringList result;
    for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
      if (it->star) result << it.key();
    }
    return result;
  }
  bool IsFileThere(const QString &filename) const override { return !filename.isEmpty() && !missing_files.contains(filename); }
  bool Exists(const QString &playlist) const override { return all.contains(playlist); }
  Access CheckAccess(const QString &playlist) const override { return busy ? Access::Busy : all.value(playlist).star && all.contains(playlist) ? Access::Ready : Access::Gone; }
  List Read(const QString &playlist) override { return List{ all[playlist].name, all[playlist].entries }; }
  QString Create(const QString &name) override {
    const QString id = QString::number(++next_id);
    all[id].name = name;
    return id;
  }
  void Rename(const QString &playlist, const QString &name) override { all[playlist].name = name; }
  QStringList Apply(const QString &playlist, const QList<Target> &items) override {
    ++applied;
    QHash<QString, Entry> old;
    for (const Entry &entry : std::as_const(all[playlist].entries)) old.insert(entry.id, entry);
    QList<Entry> entries;
    QStringList result;
    for (const Target &target : items) {
      const Song song = target.existing.isEmpty() ? backend_->GetSongById(target.collection_id) : old.value(target.existing).song;
      EXPECT_TRUE(song.is_valid());
      entries << Entry{ target.id, song };
      result << target.id;
    }
    all[playlist].entries = entries;
    return result;
  }
  void Remove(const QString &playlist) override {
    if (all[playlist].open) all[playlist].star = false;
    else all.remove(playlist);
  }
  void AddStar(const QString &playlist) override { all[playlist].star = true; }
  void Save(const QString &playlist) override {
    if (saves) Q_EMIT Saved(playlist);
  }
  void SetMissing(const QString &playlist, const int count) override { missing[playlist] = count; }

  QMap<QString, Playlist> all;
  QSet<QString> missing_files;
  QHash<QString, int> missing;
  bool busy = false;
  bool saves = true;
  int applied = 0;
  int next_id = 0;

 private:
  SharedPtr<CollectionBackend> backend_;
};

// One computer with its own collection and playlists.
class Computer {
 public:
  Computer(const QString &device_id, const QString &folder, const QString &titles) : clock(device_id, [this]() { return now; }), folder_(folder) {
    database = std::make_shared<MemoryDatabase>(nullptr);
    backend = std::make_shared<CollectionBackend>();
    backend->Init(database, nullptr, Song::Source::Collection, u"songs"_s, u"directories"_s, u"subdirectories"_s);
    backend->AddDirectory(u"/a"_s);
    Add(titles);
  }
  ~Computer() {
    Stop();
    backend->Close();
    database->Close();
  }

  void Add(const QString &titles) {
    SongList new_songs;
    for (const QChar c : titles) new_songs << MakeSong(c);
    backend->AddOrUpdateSongs(new_songs);
  }

  Song song(const QChar title) const { return backend->GetSongByUrl(QUrl::fromLocalFile(u"/a/album/%1.mp3"_s.arg(title))); }

  void Start() {
    state = std::make_unique<SyncState>(dir.filePath(u"state.db"_s));
    songs = std::make_unique<SyncSongs>(&*state);
    tracker = std::make_unique<SyncSongTracker>(&*songs, &*state, backend);
    playlists = new FakePlaylists(backend);
    playlists->all = saved;
    playlists->next_id = next_id;
    module = std::make_unique<PlaylistSyncModule>(playlists);
    SyncServices services;
    services.clock = &clock;
    services.state = &*state;
    services.songs = &*songs;
    services.song_tracker = &*tracker;
    module->Init(services);
    QString error;
    ASSERT_TRUE(state->Open(&error) && songs->Load(&error) && module->StateOpened(&error)) << error.toStdString();
    // The setting is the same for all computers of a test.
    module->SetEnabled(false);
    module->SetEnabled(true);
    tracker->Start();
    ASSERT_TRUE(WaitFor([this]() { return tracker->ready(); }));
    QTest::qWait(20);
  }

  void Stop() {
    if (module) {
      saved = playlists->all;
      next_id = playlists->next_id;
    }
    module.reset();
    tracker.reset();
    songs.reset();
    state.reset();
  }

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
    return false;
  }

  void Join() {
    Sync();
    EXPECT_TRUE(module->preview().is_valid());
    module->Confirm();
    Sync();
  }

  QString Create(const QString &name, const QString &titles) {
    const QString id = playlists->Create(name);
    Change(id, [this, &titles](QList<LocalPlaylists::Entry> &entries) {
      for (const QChar c : titles) entries << NewEntry(c);
    });
    return id;
  }
  LocalPlaylists::Entry NewEntry(const QChar title) const { return LocalPlaylists::Entry{ QUuid::createUuid().toString(QUuid::WithoutBraces), song(title) }; }
  void Change(const QString &playlist, const std::function<void(QList<LocalPlaylists::Entry>&)> &change) {
    now += 10;
    change(playlists->all[playlist].entries);
    Q_EMIT playlists->Changed(playlist);
  }
  void Remove(const QString &playlist, const bool everywhere) {
    now += 10;
    playlists->Remove(playlist);
    Q_EMIT playlists->Removed(playlist, everywhere);
  }

  QString IdOf(const QString &name) const {
    for (auto it = playlists->all.constBegin(); it != playlists->all.constEnd(); ++it) {
      if (it->name == name) return it.key();
    }
    return QString();
  }
  // "Name: titles" of each playlist with a star.
  QStringList Show() const {
    QStringList result;
    for (const FakePlaylists::Playlist &playlist : std::as_const(playlists->all)) {
      if (!playlist.star) continue;
      QString titles;
      for (const LocalPlaylists::Entry &entry : playlist.entries) titles += entry.song.title();
      result << playlist.name + u": "_s + titles;
    }
    result.sort();
    return result;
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
  FakePlaylists *playlists = nullptr;
  std::unique_ptr<PlaylistSyncModule> module;
  QMap<QString, FakePlaylists::Playlist> saved;
  int next_id = 0;
};

void Exchange(Computer &a, Computer &b) {
  for (int i = 0; i < 2; ++i) {
    a.now = b.now = std::max(a.now, b.now);
    EXPECT_FALSE(a.Sync());
    EXPECT_FALSE(b.Sync());
  }
}

class PlaylistSyncTest : public ::testing::Test {
 protected:
  void SetUp() override {
    QString error;
    SyncFolder folder(folder_.path());
    ASSERT_TRUE(folder.Create(QString(), nullptr, &error)) << error.toStdString();
  }
  QTemporaryDir folder_;
};

}  // namespace

TEST_F(PlaylistSyncTest, AsksBeforeChangingAnything) {

  Computer a(kDeviceA, folder_.path(), u"abc"_s);
  Computer b(kDeviceB, folder_.path(), u"ab"_s);
  a.Start();
  a.Create(u"Road"_s, u"abc"_s);
  a.Join();
  b.Start();
  b.Create(u"Mine"_s, u"ba"_s);
  b.Sync();
  const PlaylistSyncModule::Preview preview = b.module->preview();
  EXPECT_TRUE(preview.is_valid());
  EXPECT_EQ(1, preview.lists_in);
  EXPECT_EQ(1, preview.lists_out);
  EXPECT_EQ(1, preview.missing);
  EXPECT_EQ((QStringList{ u"Mine: ba"_s }), b.Show());
  EXPECT_EQ(QStringList{ kDeviceA }, SyncFolder(folder_.path()).OtherDevices(u"cccccccccccccccccccccccccccccccc"_s));
  b.Join();
  // The missing song is only counted.
  EXPECT_EQ((QStringList{ u"Mine: ba"_s, u"Road: ab"_s }), b.Show());
  EXPECT_EQ(1, b.module->missing());
  EXPECT_EQ(1, b.playlists->missing.value(b.IdOf(u"Road"_s)));
  Exchange(a, b);
  EXPECT_EQ((QStringList{ u"Mine: ba"_s, u"Road: abc"_s }), a.Show());

}

TEST_F(PlaylistSyncTest, PutsChangesTogether) {

  Computer a(kDeviceA, folder_.path(), u"abcdef"_s);
  Computer b(kDeviceB, folder_.path(), u"abde"_s);
  a.Start();
  b.Start();
  const QString road = a.Create(u"Road"_s, u"abc"_s);
  a.Join();
  b.Join();
  const int applied = b.playlists->applied;
  Exchange(a, b);
  EXPECT_EQ(applied, b.playlists->applied);

  // c is missing on b and keeps its place.
  a.Change(road, [&a](QList<LocalPlaylists::Entry> &entries) { entries.removeFirst(); entries << a.NewEntry(u'f'); });
  b.Change(b.IdOf(u"Road"_s), [&b](QList<LocalPlaylists::Entry> &entries) { entries.prepend(b.NewEntry(u'd')); });
  Exchange(a, b);
  EXPECT_EQ((QStringList{ u"Road: dbcf"_s }), a.Show());
  EXPECT_EQ((QStringList{ u"Road: db"_s }), b.Show());

  // The song comes to the other computer.
  b.Add(u"c"_s);
  EXPECT_TRUE(WaitFor([&b]() { return b.Show() == QStringList{ u"Road: dbc"_s }; }));
  Exchange(b, a);
  EXPECT_EQ((QStringList{ u"Road: dbcf"_s }), a.Show());

}

TEST_F(PlaylistSyncTest, AMissingFileIsNotARemovedSong) {

  Computer a(kDeviceA, folder_.path(), u"abc"_s);
  Computer b(kDeviceB, folder_.path(), u"abc"_s);
  a.Start();
  b.Start();
  a.Create(u"Road"_s, u"abc"_s);
  a.Join();
  b.Join();
  const QString road = b.IdOf(u"Road"_s);
  b.playlists->missing_files << u"/a/album/b.mp3"_s;
  b.Change(road, [](QList<LocalPlaylists::Entry> &entries) { entries.removeAt(1); });
  Exchange(b, a);
  EXPECT_EQ((QStringList{ u"Road: abc"_s }), a.Show());
  b.Change(road, [](QList<LocalPlaylists::Entry> &entries) { entries.removeIf([](const LocalPlaylists::Entry &entry) { return entry.song.title() == "c"_L1; }); });
  Exchange(b, a);
  EXPECT_EQ((QStringList{ u"Road: ab"_s }), a.Show());

}

TEST_F(PlaylistSyncTest, RemovesOnlyHereOrEverywhere) {

  Computer a(kDeviceA, folder_.path(), u"abcde"_s);
  Computer b(kDeviceB, folder_.path(), u"abcde"_s);
  a.Start();
  b.Start();
  a.Create(u"Road"_s, u"abc"_s);
  const QString work = a.Create(u"Work"_s, u"de"_s);
  const QString third = a.Create(u"Third"_s, u"a"_s);
  a.playlists->all[third].open = true;
  a.Join();
  b.Join();
  EXPECT_TRUE(a.module->IsSynced(work));
  b.Remove(b.IdOf(u"Road"_s), false);
  b.Remove(b.IdOf(u"Work"_s), true);
  b.Remove(b.IdOf(u"Third"_s), true);
  Exchange(b, a);
  EXPECT_EQ((QStringList{ u"Road: abc"_s }), a.Show());
  // The one that is open stays without its star.
  EXPECT_TRUE(a.playlists->all.contains(third));
  EXPECT_FALSE(a.playlists->all.contains(work));
  EXPECT_TRUE(b.Show().isEmpty());
  ASSERT_EQ(3, b.module->removed().count());
  EXPECT_EQ(2, a.module->removed().count());
  EXPECT_FALSE(b.module->removed().first().deleted);
  const QList<SyncPlaylists::Removed> removed = b.module->removed();
  for (const SyncPlaylists::Removed &list : removed) b.module->Restore(list.list);
  Exchange(b, a);
  EXPECT_EQ((QStringList{ u"Road: abc"_s, u"Third: a"_s, u"Work: de"_s }), b.Show());
  EXPECT_EQ(b.Show(), a.Show());
  EXPECT_TRUE(b.module->removed().isEmpty());

}

TEST_F(PlaylistSyncTest, PutsTheSamePlaylistsTogether) {

  Computer a(kDeviceA, folder_.path(), u"abc"_s);
  Computer b(kDeviceB, folder_.path(), u"abc"_s);
  a.Start();
  b.Start();
  a.Create(u"Road"_s, u"abc"_s);
  const QString road = b.Create(u"Road"_s, u"abc"_s);
  a.Join();
  b.Join();
  Exchange(a, b);
  EXPECT_EQ((QStringList{ u"Road: abc"_s }), a.Show());
  EXPECT_EQ(a.Show(), b.Show());
  EXPECT_EQ(road, b.IdOf(u"Road"_s));
  b.Change(road, [](QList<LocalPlaylists::Entry> &entries) { std::reverse(entries.begin(), entries.end()); });
  Exchange(b, a);
  EXPECT_EQ((QStringList{ u"Road: cba"_s }), a.Show());

}

TEST_F(PlaylistSyncTest, NothingIsRemovedAfterACrash) {

  Computer a(kDeviceA, folder_.path(), u"abcd"_s);
  Computer b(kDeviceB, folder_.path(), u"abcd"_s);
  a.Start();
  b.Start();
  const QString road = a.Create(u"Road"_s, u"abc"_s);
  a.Join();
  b.Join();
  a.Change(road, [&a](QList<LocalPlaylists::Entry> &entries) { entries << a.NewEntry(u'd'); });
  a.Sync();
  // The playlist was not saved yet.
  const auto before = b.playlists->all;
  b.playlists->saves = false;
  b.Sync();
  EXPECT_EQ((QStringList{ u"Road: abcd"_s }), b.Show());
  b.Stop();
  b.saved = before;
  b.Start();
  Exchange(b, a);
  EXPECT_EQ((QStringList{ u"Road: abcd"_s }), a.Show());
  EXPECT_EQ(a.Show(), b.Show());

  // Changed while the sync wasn't running, and another playlist has got the number of a deleted one.
  b.Stop();
  for (auto it = b.saved.begin(); it != b.saved.end(); ++it) {
    it->name = u"Other"_s;
    it->entries = { LocalPlaylists::Entry{ QUuid::createUuid().toString(QUuid::WithoutBraces), b.song(u'a') } };
  }
  b.Start();
  Exchange(b, a);
  EXPECT_EQ((QStringList{ u"Other: a"_s, u"Road: abcd"_s }), a.Show());
  EXPECT_EQ((QStringList{ u"Other: a"_s }), b.Show());

}

TEST_F(PlaylistSyncTest, WaitsForABusyPlaylist) {

  Computer a(kDeviceA, folder_.path(), u"abcd"_s);
  Computer b(kDeviceB, folder_.path(), u"abcd"_s);
  a.Start();
  b.Start();
  const QString road = a.Create(u"Road"_s, u"abc"_s);
  a.Join();
  b.Join();
  a.Change(road, [](QList<LocalPlaylists::Entry> &entries) { entries.removeFirst(); });
  a.Sync();
  b.playlists->busy = true;
  b.Change(b.IdOf(u"Road"_s), [&b](QList<LocalPlaylists::Entry> &entries) { entries << b.NewEntry(u'd'); });
  b.Sync();
  EXPECT_EQ((QStringList{ u"Road: abcd"_s }), b.Show());
  b.playlists->busy = false;
  EXPECT_TRUE(WaitFor([&b]() { return b.Show() == QStringList{ u"Road: bcd"_s }; }));
  Exchange(a, b);
  EXPECT_EQ(b.Show(), a.Show());

}

TEST_F(PlaylistSyncTest, CopiedProfile) {

  Computer a(kDeviceA, folder_.path(), u"abcd"_s);
  a.Start();
  const QString road = a.Create(u"Road"_s, u"abc"_s);
  a.Join();
  a.Stop();
  Computer copy(kDeviceA, folder_.path(), u"abcd"_s);
  ASSERT_TRUE(QFile::copy(a.dir.filePath(u"state.db"_s), copy.dir.filePath(u"state.db"_s)));
  copy.saved = a.saved;
  copy.next_id = a.next_id;
  copy.now = a.now;
  a.Start();
  a.Change(road, [](QList<LocalPlaylists::Entry> &entries) { entries.removeFirst(); });
  a.Sync();
  copy.Start();
  copy.Change(road, [&copy](QList<LocalPlaylists::Entry> &entries) { entries << copy.NewEntry(u'd'); });
  EXPECT_TRUE(copy.Sync());
  const SyncTimestamp last = copy.clock.Last();
  copy.clock = SyncClock(kDeviceB, [&copy]() { return copy.now; });
  copy.clock.Restore(SyncTimestamp(last.ms(), last.counter(), kDeviceB));
  copy.state->ForgetSeqs();
  copy.module->DeviceIdChanged(kDeviceB);
  Exchange(copy, a);
  EXPECT_EQ((QStringList{ u"Road: bcd"_s }), a.Show());
  EXPECT_EQ(a.Show(), copy.Show());

}
