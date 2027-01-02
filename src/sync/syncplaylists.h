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

#ifndef SYNCPLAYLISTS_H
#define SYNCPLAYLISTS_H

#include <functional>

#include <QtGlobal>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>

#include "songref.h"
#include "synchlc.h"

// The playlists of all devices and the rules for putting them together (docs/sync-format-v1.md, "Playlists"). Both apps have to come to the same
// results. The head of a list and each of its items is a register of its own: the one with the newest time counts. This doesn't know the
// playlists of this device, it's told what they have (TakeLocal) and tells what they should have (Target).
class SyncPlaylists {
 public:
  static constexpr char kFormat[] = "strawberrytag-sync-playlists";
  static constexpr int kVersion = 1;
  static constexpr int kFileCount = 16;
  // The favorites of the phones. The same on all devices, without a head, and every song is only shown once.
  static constexpr char kFavorites[] = "favorites";
  static constexpr int kMaxLists = 1000;
  static constexpr int kMaxItems = 20000;
  static constexpr qint64 kDayMs = 24LL * 60 * 60 * 1000;
  static constexpr qint64 kKeepRemovedMs = 30 * kDayMs;
  static constexpr qint64 kKeepDeletionsMs = 365 * kDayMs;

  // "playlists-0" to "playlists-f".
  static QString FileName(const int index);

  struct Register {
    Register() : deleted(false), joined(false) {}
    bool is_head() const { return item.isEmpty(); }
    bool is_valid() const { return !list.isEmpty() && time.is_valid(); }
    int file_index() const;
    QJsonObject ToJson() const;
    // Invalid when it's damaged.
    static Register FromJson(const QJsonObject &object, const bool head);

    QString list;
    QString item;  // Empty for the head of the list.
    bool deleted;
    SyncTimestamp time;
    // Head:
    QString name;
    bool joined;   // Made from a playlist that was there before the sync was turned on.
    QString into;  // Deleted, because this list has the same songs.
    // Item:
    QString position;
    SongRef song;
  };

  struct Row {
    Row() : gone_ms(0) {}
    QString device;
    Register reg;
    // When it wasn't in the file of its device anymore, 0 while it is.
    qint64 gone_ms;
  };

  // What the sync knows about the playlist of this device that belongs to a list.
  struct Local {
    Local() : hidden(false) {}
    QString playlist;   // Empty when there's none.
    QString name;
    bool hidden;        // Removed only here.
    QStringList shown;  // The items it had last. What isn't there anymore was removed here.
  };

  // Keeps everything over a restart.
  class Storage {
   public:
    virtual ~Storage() = default;
    virtual void SaveRow(const Row &row) = 0;
    virtual void RemoveRow(const QString &device, const QString &list, const QString &item) = 0;
    virtual void SaveLocal(const QString &list, const Local &local) = 0;
    virtual void RemoveLocal(const QString &list) = 0;
  };

  // The id of a song of this device for a reference, -1 when it's missing or ambiguous.
  using SongFinder = std::function<qint64(const SongRef &song)>;
  // A random number from 0 to below bound.
  using Random = std::function<qint64(const qint64 bound)>;

  SyncPlaylists(SyncClock *clock, Storage *storage, SongFinder song_finder, Random random = Random());

  void Load(const QList<Row> &rows, const QHash<QString, Local> &locals);
  // The newest usable time of all registers.
  SyncTimestamp LatestTimestamp() const;

  // Takes in one file of another device. Returns the lists that were changed.
  QSet<QString> TakeIn(const QString &device, const int file_index, const QList<Register> &registers);
  static QList<Register> ReadFile(const QJsonObject &content, const QString &device);
  // Adds the names the songs of the own items have by now, so devices that only know the new tags find them too. This is no change of the
  // item, its time stays. current returns an invalid song when it's missing here.
  bool UpdateSongs(const std::function<SongRef(const SongRef &song)> &current);
  // What belongs into a file of this device.
  QJsonObject OwnFile(const int file_index) const;
  // Forgets what is too old. stale is when this device didn't sync for so long that deletions can be missing in the folder.
  void Clean(const bool stale);
  // The files of the old device id stay in the folder. What was made after written isn't there yet and gets the new id.
  void ChangeDevice(const QString &old_device_id, const SyncTimestamp &written);

  QStringList lists() const;
  bool IsKnown(const QString &list) const { return lists_.contains(list); }
  bool IsAlive(const QString &list) const;
  QString name(const QString &list) const;
  // The list this one was replaced by.
  QString ReplacedBy(const QString &list) const;
  // The list that has one of these items.
  QString FindByItems(const QStringList &items) const;
  // An alive list with this name and the same songs in the same order.
  QString FindTwin(const QString &name, const QList<SongRef> &songs, const QString &except = QString()) const;
  // The same for a list of this device from before the sync, when it's the one of both that goes.
  QString FindTwin(const QString &list) const;

  struct TargetItem {
    TargetItem() : song_id(-1) {}
    QString id;
    SongRef song;
    qint64 song_id;  // -1 when it's missing here.
  };
  // All items in their order.
  QList<TargetItem> Target(const QString &list) const;

  // Lists that are not shown here, but can be: removed only here, or deleted on all devices in the last 30 days.
  struct Removed {
    Removed() : deleted(false), count(0), time_ms(0) {}
    QString list;
    QString name;
    bool deleted;
    int count;
    qint64 time_ms;  // Only for deleted.
  };
  QList<Removed> removed() const;

  const QHash<QString, Local> &locals() const { return locals_; }
  Local local(const QString &list) const { return locals_.value(list); }
  // The same for the same song, also when it's missing here.
  QString Identity(const SongRef &song) const;

  QString ListOf(const QString &playlist) const;
  void SetLocal(const QString &list, const Local &local);
  void RemoveLocal(const QString &list);
  // SetLocal() and TakeLocal() only change it here. It's saved when the playlist itself is saved, otherwise items that were lost in between
  // would look like removed ones after a crash.
  void SaveLocal(const QString &list);

  struct Entry {
    QString id;
    SongRef song;
  };
  enum class Joining { No, Yes };
  // Makes registers for what was changed in the playlist. Entries with an invalid song are not synced. unavailable has items which are not in the
  // playlist anymore only because their file is missing. Returns whether something changed.
  bool TakeLocal(const QString &list, const QString &name, const QList<Entry> &entries, const QSet<QString> &unavailable = QSet<QString>(), const Joining joining = Joining::No);

  void Delete(const QString &list);
  void Restore(const QString &list);
  void Replace(const QString &list, const QString &into);

  // The ids for the playlist: target, with the entries that are not synced behind the same entry as before.
  static QStringList Arrange(const QStringList &current, const QSet<QString> &not_synced, const QStringList &target);
  // count positions after a and before b in ascending order. Empty for no limit.
  static QStringList Positions(const QString &a, const QString &b, const int count, const Random &random);

 private:
  using Key = QPair<QString, QString>;  // List and item.

  struct List {
    Register head;
    QHash<QString, Register> items;
    SyncTimestamp last_change;  // Of the items.
  };

  bool IsUsable(const SyncTimestamp &time) const;
  void Rebuild();
  void Merge(const Register &reg);
  void Put(const Register &reg);
  void RemoveRow(const QString &device, const Key &key);
  QList<Register> Order(const QString &list) const;
  void Respace(const QString &list, const SyncTimestamp &time);

 private:
  SyncClock *clock_;
  Storage *storage_;
  SongFinder song_finder_;
  Random random_;
  QHash<QString, QHash<Key, Row>> rows_;  // By device, also the own ones.
  QHash<QString, List> lists_;            // What counts of them.
  QHash<QString, Local> locals_;
};

#endif  // SYNCPLAYLISTS_H
