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

#include <algorithm>
#include <utility>

#include <QRandomGenerator>

#include "syncplaylists.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr char kDigits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
constexpr int kBase = 62;
constexpr int kDigitCount = 8;
constexpr qint64 kRange = 218340105584896;  // 62^8
// At the end of a list the positions go on with small steps, so they stay short. The random start keeps songs that two devices add at the same
// time from being mixed.
constexpr qint64 kStep = 238328;      // 62^3
constexpr qint64 kJump = 916132832;   // 62^5
constexpr int kMaxPositionLength = 200;
constexpr int kMaxOwnPositionLength = 64;
constexpr qsizetype kMaxDeviceRows = 500000;

int DigitValue(const QChar c) {
  if (c >= u'0' && c <= u'9') return c.unicode() - u'0';
  if (c >= u'A' && c <= u'Z') return c.unicode() - u'A' + 10;
  if (c >= u'a' && c <= u'z') return c.unicode() - u'a' + 36;
  return -1;
}

qint64 PositionValue(const QString &position) {
  qint64 value = 0;
  for (int i = 0; i < kDigitCount; ++i) value = value * kBase + (i < position.length() ? DigitValue(position[i]) : 0);
  return value;
}

QString PositionText(qint64 value) {
  QString text(kDigitCount, u'0');
  for (int i = kDigitCount - 1; i >= 0; --i) {
    text[i] = QLatin1Char(kDigits[value % kBase]);
    value /= kBase;
  }
  return text;
}

QString WithoutTrailingZeros(QString position) {
  while (position.endsWith(u'0')) position.chop(1);
  return position;
}

bool IsValidPosition(const QString &position) {
  return position.length() <= kMaxPositionLength && std::all_of(position.cbegin(), position.cend(), [](const QChar c) { return DigitValue(c) != -1; });
}

// A UUID in lower case without braces.
bool IsValidId(const QString &id) {

  if (id.length() != 36) return false;
  for (int i = 0; i < 36; ++i) {
    const QChar c = id[i];
    if (i == 8 || i == 13 || i == 18 || i == 23) {
      if (c != u'-') return false;
    }
    else if (!((c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f'))) {
      return false;
    }
  }
  return true;

}

bool IsFavorites(const QString &list) { return list == QLatin1String(SyncPlaylists::kFavorites); }

// Which of the numbers belong to the longest ascending part. The others were moved.
QList<bool> LongestAscending(const QList<int> &numbers) {

  QList<int> tails;  // Index of the smallest last number for each length.
  QList<int> previous(numbers.count(), -1);
  for (int i = 0; i < numbers.count(); ++i) {
    const auto it = std::lower_bound(tails.begin(), tails.end(), numbers[i], [&numbers](const int index, const int number) { return numbers[index] < number; });
    if (it != tails.begin()) previous[i] = *(it - 1);
    if (it == tails.end()) tails << i;
    else *it = i;
  }
  QList<bool> result(numbers.count(), false);
  for (int i = tails.isEmpty() ? -1 : tails.last(); i != -1; i = previous[i]) result[i] = true;
  return result;

}

}  // namespace

SyncPlaylists::SyncPlaylists(SyncClock *clock, Storage *storage, SongFinder song_finder, Random random)
    : clock_(clock),
      storage_(storage),
      song_finder_(std::move(song_finder)),
      random_(random ? std::move(random) : [](const qint64 bound) { return static_cast<qint64>(QRandomGenerator::global()->generate64() % static_cast<quint64>(bound)); }) {}

QString SyncPlaylists::FileName(const int index) { return u"playlists-"_s + QString::number(index, 16); }

int SyncPlaylists::Register::file_index() const { return (is_head() ? list : item).left(1).toInt(nullptr, 16); }

QJsonObject SyncPlaylists::Register::ToJson() const {

  QJsonObject object;
  if (is_head()) {
    object["id"_L1] = list;
    object["name"_L1] = name;
    if (joined) object["joined"_L1] = true;
    if (!into.isEmpty()) object["into"_L1] = into;
  }
  else {
    object["list"_L1] = list;
    object["id"_L1] = item;
    if (!deleted) {
      object["pos"_L1] = position;
      object["song"_L1] = song.ToJson();
    }
  }
  if (deleted) object["deleted"_L1] = true;
  object["t"_L1] = time.ToString();
  return object;

}

SyncPlaylists::Register SyncPlaylists::Register::FromJson(const QJsonObject &object, const bool head) {

  Register reg;
  reg.time = SyncTimestamp::FromString(object["t"_L1].toString());
  reg.deleted = object["deleted"_L1].toBool();
  if (!reg.time.is_valid()) return Register();
  if (head) {
    reg.list = object["id"_L1].toString();
    reg.name = object["name"_L1].toString();
    reg.joined = object["joined"_L1].toBool();
    reg.into = object["into"_L1].toString();
    if (!IsValidId(reg.list) || reg.name.length() > SongRef::kMaxTextLength || (!reg.into.isEmpty() && !IsValidId(reg.into))) return Register();
  }
  else {
    reg.list = object["list"_L1].toString();
    reg.item = object["id"_L1].toString();
    if ((!IsValidId(reg.list) && !IsFavorites(reg.list)) || !IsValidId(reg.item)) return Register();
    if (!reg.deleted) {
      const QString position = object["pos"_L1].toString();
      reg.song = SongRef::FromJson(object["song"_L1].toObject());
      if (!IsValidPosition(position) || !reg.song.is_valid()) return Register();
      reg.position = WithoutTrailingZeros(position);
      if (reg.position.isEmpty()) return Register();
    }
  }
  return reg;

}

void SyncPlaylists::Load(const QList<Row> &rows, const QHash<QString, Local> &locals) {

  rows_.clear();
  for (const Row &row : rows) rows_[row.device].insert(Key(row.reg.list, row.reg.item), row);
  locals_ = locals;
  Rebuild();

}

// A device with a wrong clock must not win forever. It counts when its time has come.
bool SyncPlaylists::IsUsable(const SyncTimestamp &time) const {
  return time.is_valid() && time.ms() <= clock_->WallMs() + SyncClock::kMaxDriftMs;
}

SyncTimestamp SyncPlaylists::LatestTimestamp() const {

  SyncTimestamp latest;
  for (const List &list : lists_) {
    latest = std::max({latest, list.head.time, list.last_change});
  }
  return latest;

}

void SyncPlaylists::Merge(const Register &reg) {

  if (!IsUsable(reg.time)) return;
  List &list = lists_[reg.list];
  if (reg.is_head()) {
    if (reg.time > list.head.time) list.head = reg;
    return;
  }
  Register &item = list.items[reg.item];
  if (reg.time > item.time) item = reg;
  if (reg.time > list.last_change) list.last_change = reg.time;

}

void SyncPlaylists::Rebuild() {

  lists_.clear();
  for (const QHash<Key, Row> &rows : std::as_const(rows_)) {
    for (const Row &row : rows) Merge(row.reg);
  }

}

void SyncPlaylists::Put(const Register &reg) {

  Row row;
  row.device = clock_->device_id();
  row.reg = reg;
  rows_[row.device].insert(Key(reg.list, reg.item), row);
  if (storage_) storage_->SaveRow(row);
  Merge(reg);

}

void SyncPlaylists::RemoveRow(const QString &device, const Key &key) {

  rows_[device].remove(key);
  if (storage_) storage_->RemoveRow(device, key.first, key.second);

}

QList<SyncPlaylists::Register> SyncPlaylists::ReadFile(const QJsonObject &content, const QString &device) {

  QList<Register> registers;
  for (const bool head : {true, false}) {
    const QJsonArray array = content[head ? "lists"_L1 : "items"_L1].toArray();
    for (const QJsonValue &value : array) {
      const Register reg = Register::FromJson(value.toObject(), head);
      if (reg.is_valid() && reg.time.device() == device) registers << reg;
    }
  }
  return registers;

}

QSet<QString> SyncPlaylists::TakeIn(const QString &device, const int file_index, const QList<Register> &registers) {

  QHash<Key, Row> &rows = rows_[device];
  QSet<Key> seen;
  QSet<QString> changed;
  for (const Register &reg : registers) {
    if (reg.file_index() != file_index) continue;
    clock_->Observe(reg.time);
    const Key key(reg.list, reg.item);
    seen << key;
    // A file could bring new entries again and again, the old ones stay for a while.
    if (rows.count() >= kMaxDeviceRows && !rows.contains(key)) continue;
    Row &row = rows[key];
    // The same change, but the device knows more names of the song by now.
    const bool renamed = row.reg.is_valid() && reg.time == row.reg.time && !(reg.song == row.reg.song);
    const bool newer = !row.reg.is_valid() || reg.time > row.reg.time || renamed;
    if (row.gone_ms == 0 && !newer) continue;
    row.device = device;
    row.gone_ms = 0;
    if (newer) {
      row.reg = reg;
      changed << reg.list;
    }
    if (storage_) storage_->SaveRow(row);
  }
  // A device leaves out what another one has changed later. Until that arrives here too, the old one counts.
  for (Row &row : rows) {
    if (row.gone_ms != 0 || row.reg.file_index() != file_index || seen.contains(Key(row.reg.list, row.reg.item))) continue;
    row.gone_ms = clock_->WallMs();
    if (storage_) storage_->SaveRow(row);
  }
  Rebuild();
  return changed;

}

bool SyncPlaylists::UpdateSongs(const std::function<SongRef(const SongRef &song)> &current) {

  const QHash<Key, Row> rows = rows_.value(clock_->device_id());
  bool changed = false;
  for (Row row : rows) {
    if (row.reg.is_head() || row.reg.deleted) continue;
    SongRef song = current(row.reg.song);
    if (!song.is_valid()) continue;
    song.AddEarlier(row.reg.song.keys, row.reg.song.files);
    // As it's written and read again.
    song = SongRef::FromJson(song.ToJson());
    if (!song.is_valid() || song == row.reg.song) continue;
    row.reg.song = song;
    rows_[row.device].insert(Key(row.reg.list, row.reg.item), row);
    if (storage_) storage_->SaveRow(row);
    changed = true;
  }
  if (changed) Rebuild();
  return changed;

}

QJsonObject SyncPlaylists::OwnFile(const int file_index) const {

  const QHash<Key, Row> rows = rows_.value(clock_->device_id());
  QList<Key> keys;
  for (auto it = rows.constBegin(); it != rows.constEnd(); ++it) {
    if (it->reg.file_index() == file_index) keys << it.key();
  }
  std::sort(keys.begin(), keys.end());
  QJsonArray lists;
  QJsonArray items;
  for (const Key &key : std::as_const(keys)) {
    const Register &reg = rows.constFind(key)->reg;
    // Only what still counts.
    const auto list = lists_.constFind(reg.list);
    if (list == lists_.constEnd()) continue;
    if ((reg.is_head() ? list->head : list->items.value(reg.item)).time != reg.time) continue;
    if (reg.is_head()) lists << reg.ToJson();
    else items << reg.ToJson();
  }
  QJsonObject content;
  content["lists"_L1] = lists;
  content["items"_L1] = items;
  return content;

}

void SyncPlaylists::Clean(const bool stale) {

  const QString own_device = clock_->device_id();
  const qint64 now = clock_->WallMs();

  // The devices that still have an older state in their files need the deletion.
  QHash<Key, int> others;
  QSet<QString> lists_of_others;
  for (auto device = rows_.begin(); device != rows_.end(); ++device) {
    if (device.key() == own_device) continue;
    QList<Key> expired;
    for (auto it = device->constBegin(); it != device->constEnd(); ++it) {
      if (it->gone_ms == 0) {
        ++others[it.key()];
        lists_of_others << it->reg.list;
      }
      // A deletion stays longer than what it deleted.
      else if (stale || now - it->gone_ms > kKeepDeletionsMs + (it->reg.deleted ? kKeepRemovedMs : 0)) {
        expired << it.key();
      }
    }
    for (const Key &key : std::as_const(expired)) RemoveRow(device.key(), key);
  }

  const QHash<Key, Row> own = rows_.value(own_device);
  QSet<QString> lists_with_items;
  for (auto it = own.constBegin(); it != own.constEnd(); ++it) {
    const Register &reg = it->reg;
    const List list = lists_.value(reg.list);
    const SyncTimestamp newest = reg.is_head() ? list.head.time : list.items.value(reg.item).time;
    if (newest.is_valid() && newest.device() != own_device) {
      RemoveRow(own_device, it.key());
      continue;
    }
    if (reg.is_head()) continue;
    const bool old_list = !IsAlive(reg.list) && list.head.deleted && now - list.head.time.ms() > kKeepDeletionsMs;
    const bool old_item = reg.deleted && now - reg.time.ms() > kKeepDeletionsMs;
    if ((old_list || old_item) && !others.contains(it.key())) RemoveRow(own_device, it.key());
    else lists_with_items << reg.list;
  }
  for (auto it = own.constBegin(); it != own.constEnd(); ++it) {
    const Register &reg = it->reg;
    if (!reg.is_head() || !reg.deleted || now - reg.time.ms() <= kKeepDeletionsMs) continue;
    if (!IsAlive(reg.list) && !lists_of_others.contains(reg.list) && !lists_with_items.contains(reg.list)) RemoveRow(own_device, it.key());
  }
  Rebuild();

}

void SyncPlaylists::ChangeDevice(const QString &old_device_id, const SyncTimestamp &written) {

  const QHash<Key, Row> rows = rows_.value(old_device_id);
  for (auto it = rows.constBegin(); it != rows.constEnd(); ++it) {
    if (!(it->reg.time > written)) continue;
    Register reg = it->reg;
    RemoveRow(old_device_id, it.key());
    // The order of the changes stays, a list that was deleted stays deleted.
    reg.time = SyncTimestamp(reg.time.ms(), reg.time.counter(), clock_->device_id());
    Put(reg);
  }
  Rebuild();

}

QStringList SyncPlaylists::lists() const {

  QStringList result = lists_.keys();
  result.sort();
  return result.mid(0, kMaxLists);

}

bool SyncPlaylists::IsAlive(const QString &list) const {

  const auto it = lists_.constFind(list);
  if (it == lists_.constEnd()) return false;
  if (IsFavorites(list)) return std::any_of(it->items.cbegin(), it->items.cend(), [](const Register &item) { return !item.deleted; });
  return it->head.is_valid() && (!it->head.deleted || it->last_change > it->head.time);

}

QString SyncPlaylists::name(const QString &list) const { return lists_.value(list).head.name; }

QString SyncPlaylists::ReplacedBy(const QString &list) const { return IsAlive(list) ? QString() : lists_.value(list).head.into; }

QString SyncPlaylists::FindByItems(const QStringList &items) const {

  for (auto it = lists_.constBegin(); it != lists_.constEnd(); ++it) {
    if (std::any_of(items.begin(), items.end(), [&it](const QString &item) { return it->items.contains(item); })) return it.key();
  }
  return QString();

}

QList<SyncPlaylists::Register> SyncPlaylists::Order(const QString &list) const {

  QList<Register> order;
  const auto it = lists_.constFind(list);
  if (it == lists_.constEnd()) return order;
  order.reserve(it->items.count());
  for (const Register &item : it->items) {
    if (!item.deleted) order << item;
  }
  std::sort(order.begin(), order.end(), [](const Register &a, const Register &b) { return a.position != b.position ? a.position < b.position : a.item < b.item; });
  return order;

}

QString SyncPlaylists::Identity(const SongRef &song) const {

  const qint64 id = song_finder_(song);
  return id != -1 ? QString::number(id) : song.keys.value(0);

}

QString SyncPlaylists::FindTwin(const QString &name, const QList<SongRef> &songs, const QString &except) const {

  QStringList identities;
  for (const QString &list : lists()) {
    if (list == except || IsFavorites(list) || !IsAlive(list) || this->name(list) != name) continue;
    const QList<Register> order = Order(list);
    if (order.count() != songs.count()) continue;
    if (identities.isEmpty()) {
      for (const SongRef &song : songs) identities << Identity(song);
    }
    if (std::equal(order.begin(), order.end(), identities.begin(), [this](const Register &item, const QString &identity) { return Identity(item.song) == identity; })) return list;
  }
  return QString();

}

QString SyncPlaylists::FindTwin(const QString &list) const {

  const Register head = lists_.value(list).head;
  if (!head.joined || head.time.device() != clock_->device_id() || !IsAlive(list)) return QString();
  const QList<Register> order = Order(list);
  QList<SongRef> songs;
  songs.reserve(order.count());
  for (const Register &item : order) songs << item.song;
  const QString twin = FindTwin(head.name, songs, list);
  if (twin.isEmpty()) return QString();
  // When both are from before the sync, the other device decides the same.
  return !lists_.value(twin).head.joined || twin < list ? twin : QString();

}

QList<SyncPlaylists::TargetItem> SyncPlaylists::Target(const QString &list) const {

  QList<TargetItem> target;
  QSet<QString> identities;
  const QList<Register> order = Order(list);
  for (const Register &item : order) {
    if (target.count() == kMaxItems) break;
    TargetItem target_item;
    target_item.id = item.item;
    target_item.song = item.song;
    target_item.song_id = song_finder_(item.song);
    if (IsFavorites(list)) {
      const QString identity = target_item.song_id != -1 ? QString::number(target_item.song_id) : item.song.keys.value(0);
      if (identities.contains(identity)) continue;
      identities << identity;
    }
    target << target_item;
  }
  return target;

}

QList<SyncPlaylists::Removed> SyncPlaylists::removed() const {

  QList<Removed> result;
  for (const QString &id : lists()) {
    const List &list = *lists_.constFind(id);
    const bool alive = IsAlive(id);
    Removed removed;
    removed.list = id;
    removed.name = list.head.name;
    removed.deleted = !alive;
    if (alive) {
      if (!locals_.value(id).hidden) continue;
    }
    else {
      if (!list.head.is_valid() || !list.head.into.isEmpty() || clock_->WallMs() - list.head.time.ms() > kKeepRemovedMs) continue;
      removed.time_ms = list.head.time.ms();
    }
    removed.count = static_cast<int>(std::count_if(list.items.cbegin(), list.items.cend(), [](const Register &item) { return !item.deleted; }));
    result << removed;
  }
  std::sort(result.begin(), result.end(), [](const Removed &a, const Removed &b) { return a.name != b.name ? a.name < b.name : a.list < b.list; });
  return result;

}

QString SyncPlaylists::ListOf(const QString &playlist) const {

  for (auto it = locals_.constBegin(); it != locals_.constEnd(); ++it) {
    if (it->playlist == playlist) return it.key();
  }
  return QString();

}

void SyncPlaylists::SetLocal(const QString &list, const Local &local) { locals_.insert(list, local); }

void SyncPlaylists::RemoveLocal(const QString &list) {

  if (locals_.remove(list) > 0 && storage_) storage_->RemoveLocal(list);

}

void SyncPlaylists::SaveLocal(const QString &list) {

  if (storage_ && locals_.contains(list)) storage_->SaveLocal(list, locals_.value(list));

}

bool SyncPlaylists::TakeLocal(const QString &list, const QString &name, const QList<Entry> &entries, const QSet<QString> &unavailable, const Joining joining) {

  Local &local = locals_[list];
  const bool favorites = IsFavorites(list);
  SyncTimestamp time;
  const auto now = [this, &time]() {
    if (!time.is_valid()) time = clock_->Now();
    return time;
  };
  const auto remove = [this, &list, &now](const QString &id) {
    Register reg;
    reg.list = list;
    reg.item = id;
    reg.deleted = true;
    reg.time = now();
    Put(reg);
  };
  const auto find = [this, &list](const QString &id) { return lists_.value(list).items.value(id); };
  // Songs that two devices have added to the favorites are only shown once, so they also go together.
  QHash<QString, QStringList> same_songs;
  if (favorites) {
    const QList<Register> order = Order(list);
    for (const Register &item : order) same_songs[Identity(item.song)] << item.item;
  }
  const auto remove_same = [this, &same_songs, &find, &remove](const Register &reg) {
    const QStringList same = same_songs.value(Identity(reg.song));
    for (const QString &id : same) {
      if (id != reg.item && !find(id).deleted) remove(id);
    }
  };

  if (!favorites && (!lists_.value(list).head.is_valid() || (joining == Joining::No && name != local.name))) {
    Register head;
    head.list = list;
    head.name = name.left(SongRef::kMaxTextLength);
    head.joined = joining == Joining::Yes;
    head.time = now();
    Put(head);
  }
  local.name = name;

  QSet<QString> present;
  for (const Entry &entry : entries) present << entry.id;
  for (const QString &id : std::as_const(local.shown)) {
    if (present.contains(id) || unavailable.contains(id)) continue;
    const Register item = find(id);
    if (!item.is_valid() || item.deleted) continue;
    remove(id);
    if (favorites) remove_same(item);
  }

  QHash<QString, int> shown;
  for (const QString &id : std::as_const(local.shown)) shown.insert(id, static_cast<int>(shown.count()));
  const QHash<QString, Register> items = lists_.value(list).items;
  struct Step {
    const Entry *entry;
    bool known;
    bool anchor;
  };
  QList<Step> steps;
  QList<int> indexes;
  QList<qsizetype> indexed_steps;
  QSet<QString> taken;
  for (const Entry &entry : entries) {
    if (taken.contains(entry.id)) continue;
    const Register item = items.value(entry.id);
    const bool known = item.is_valid() && !item.deleted;
    const int index = shown.value(entry.id, -1);
    if (!known) {
      if (!entry.song.is_valid()) continue;
      // Another device has removed it, it's only still there. Without what was there before, it can't be told whether it was added again here.
      if (index != -1 || (item.is_valid() && joining == Joining::Yes)) continue;
    }
    taken << entry.id;
    if (known) {
      // One that wasn't known to be shown is where it is.
      if (index == -1) continue;
      indexes << index;
      indexed_steps << steps.count();
    }
    steps << Step{ &entry, known, false };
  }
  const QList<bool> anchors = LongestAscending(indexes);
  for (int i = 0; i < anchors.count(); ++i) steps[indexed_steps[i]].anchor = anchors[i];

  const bool moved = std::any_of(steps.cbegin(), steps.cend(), [](const Step &step) { return !step.anchor; });
  if (moved) {
    QSet<QString> moving;
    for (const Step &step : std::as_const(steps)) {
      if (!step.anchor) moving << step.entry->id;
    }
    // The items that stay, also the ones that are missing here.
    QStringList order_ids;
    QStringList positions;
    QHash<QString, qsizetype> order_index;
    bool respace = false;
    const QList<Register> order = Order(list);
    for (const Register &item : order) {
      if (moving.contains(item.item)) continue;
      // Two devices have used the same position, nothing fits in between.
      if (!positions.isEmpty() && positions.last() == item.position) respace = true;
      order_index.insert(item.item, order_ids.count());
      order_ids << item.item;
      positions << item.position;
    }
    if (respace) {
      const QStringList new_positions = Positions(QString(), QString(), static_cast<int>(order_ids.count()), random_);
      for (qsizetype i = 0; i < order_ids.count(); ++i) {
        Register reg = items.value(order_ids[i]);
        reg.position = new_positions[i];
        reg.time = now();
        Put(reg);
      }
      positions = new_positions;
    }

    bool too_long = false;
    qsizetype last_anchor = -1;
    for (qsizetype start = 0; start < steps.count();) {
      if (steps[start].anchor) {
        last_anchor = order_index.value(steps[start].entry->id, -1);
        ++start;
        continue;
      }
      qsizetype end = start;
      while (end < steps.count() && !steps[end].anchor) ++end;
      QString before;
      QString after;
      if (end == steps.count()) {
        before = positions.isEmpty() ? QString() : positions.last();
      }
      else if (last_anchor == -1) {
        after = positions.value(0);
      }
      else {
        before = positions[last_anchor];
        after = positions.value(last_anchor + 1);
      }
      const QStringList new_positions = Positions(before, after, static_cast<int>(end - start), random_);
      for (qsizetype i = start; i < end; ++i) {
        const Step &step = steps[i];
        Register reg;
        reg.list = list;
        reg.item = step.entry->id;
        reg.song = step.known ? items.value(reg.item).song : step.entry->song;
        reg.position = new_positions[i - start];
        reg.time = now();
        too_long = too_long || reg.position.length() > kMaxOwnPositionLength;
        Put(reg);
        if (favorites && step.known) remove_same(reg);
      }
      start = end;
    }
    if (too_long) Respace(list, now());
  }

  local.shown.clear();
  taken.clear();
  for (const Entry &entry : entries) {
    const Register item = find(entry.id);
    // What another device has removed stays in it while it's still there, otherwise it would look new the next time.
    if (((!item.is_valid() || item.deleted) && !shown.contains(entry.id)) || taken.contains(entry.id)) continue;
    taken << entry.id;
    local.shown << entry.id;
  }
  return time.is_valid();

}

void SyncPlaylists::Respace(const QString &list, const SyncTimestamp &time) {

  const QList<Register> order = Order(list);
  const QStringList positions = Positions(QString(), QString(), static_cast<int>(order.count()), random_);
  for (qsizetype i = 0; i < order.count(); ++i) {
    Register reg = order[i];
    // The own ones from just now have the same time already.
    reg.position = positions[i];
    reg.time = reg.time < time ? time : clock_->Now();
    Put(reg);
  }

}

void SyncPlaylists::Delete(const QString &list) {

  Register head = lists_.value(list).head;
  if (!head.is_valid()) return;
  head.deleted = true;
  head.joined = false;
  head.into.clear();
  head.time = clock_->Now();
  Put(head);
  RemoveLocal(list);

}

void SyncPlaylists::Replace(const QString &list, const QString &into) {

  Register head = lists_.value(list).head;
  if (!head.is_valid()) return;
  head.deleted = true;
  head.joined = false;
  head.into = into;
  head.time = clock_->Now();
  Put(head);

}

void SyncPlaylists::Restore(const QString &list) {

  if (!IsAlive(list)) {
    Register head = lists_.value(list).head;
    if (!head.is_valid()) return;
    head.deleted = false;
    head.joined = false;
    head.into.clear();
    head.time = clock_->Now();
    Put(head);
  }
  if (!locals_.contains(list)) return;
  Local &local = locals_[list];
  local.hidden = false;
  SaveLocal(list);

}

QStringList SyncPlaylists::Arrange(const QStringList &current, const QSet<QString> &not_synced, const QStringList &target) {

  const QSet<QString> in_target(target.begin(), target.end());
  QHash<QString, QStringList> after;
  QString previous;
  for (const QString &id : current) {
    if (in_target.contains(id)) previous = id;
    else if (not_synced.contains(id)) after[previous] << id;
  }
  QStringList result = after.value(QString());
  for (const QString &id : target) {
    result << id;
    result << after.value(id);
  }
  return result;

}

QStringList SyncPlaylists::Positions(const QString &a, const QString &b, const int count, const Random &random) {

  QStringList result;
  if (count <= 0) return result;
  QString prefix;
  QString low = a;
  QString high = b;
  bool open_start = a.isEmpty() && !b.isEmpty();
  bool open_end = b.isEmpty();
  Q_FOREVER {
    const qint64 x = a.isEmpty() && b.isEmpty() ? kRange / 2 : PositionValue(low);
    const qint64 y = open_end ? kRange : PositionValue(high);
    if (y - x - 1 >= count) {
      const qint64 limit = open_start || open_end ? std::min(y - x, kJump + count * kStep) : y - x;
      const qint64 step = std::clamp(limit / (count * 16LL), 1LL, static_cast<long long>(kStep));
      const qint64 span = (count - 1) * step;
      const qint64 first = (open_start ? y - limit : x) + 1 + random(limit - 1 - span);
      for (int i = 0; i < count; ++i) result << prefix + WithoutTrailingZeros(PositionText(first + i * step));
      return result;
    }
    // Not enough room with these digits: go on behind the lower limit.
    prefix += PositionText(x);
    low = low.mid(kDigitCount);
    if (x == y) {
      high = high.mid(kDigitCount);
    }
    else {
      high.clear();
      open_end = true;
      open_start = false;
    }
  }

}
