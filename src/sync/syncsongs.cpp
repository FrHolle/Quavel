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

#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

#include "core/logging.h"
#include "syncsongs.h"

using namespace Qt::Literals::StringLiterals;

namespace {

QString NotNull(const QString &text) {
  return text.isNull() ? u""_s : text;
}

// One per line. Keys and file names made from normalized texts have no line breaks, a MusicBrainz ID with one is damaged anyway.
QString ListToText(const QStringList &list) {
  QStringList lines;
  for (const QString &entry : list) {
    if (!entry.contains(u'\n')) lines << entry;
  }
  return NotNull(lines.join(u'\n'));
}

QStringList TextToList(const QString &text) {
  return text.split(u'\n', Qt::SkipEmptyParts);
}

}  // namespace

SyncSongs::SyncSongs(SyncState *state) : state_(state) {}

bool SyncSongs::Load(QString *error) {

  entries_.clear();
  by_location_.clear();
  by_collection_id_.clear();
  present_.Clear();
  missing_.Clear();

  // AUTOINCREMENT: the id of a deleted row is never used again.
  if (!state_->EnsureSchema(u"songs"_s, {{
        u"CREATE TABLE sync_songs (id INTEGER PRIMARY KEY AUTOINCREMENT, uid TEXT NOT NULL UNIQUE, keys TEXT NOT NULL, files TEXT NOT NULL, title TEXT NOT NULL, artist TEXT NOT NULL, length_ms INTEGER NOT NULL, collection_id INTEGER NOT NULL, location TEXT NOT NULL)"_s
      }}, error)) {
    return false;
  }

  QSqlQuery q(state_->db());
  q.setForwardOnly(true);
  if (!q.exec(u"SELECT id, uid, keys, files, title, artist, length_ms, collection_id, location FROM sync_songs"_s)) {
    if (error) *error = q.lastError().text();
    return false;
  }
  while (q.next()) {
    Entry entry;
    entry.id = q.value(0).toLongLong();
    entry.uid = q.value(1).toString();
    entry.ref.keys = TextToList(q.value(2).toString());
    entry.ref.files = TextToList(q.value(3).toString());
    entry.ref.title = q.value(4).toString();
    entry.ref.artist = q.value(5).toString();
    entry.ref.length_ms = q.value(6).toLongLong();
    entry.collection_id = q.value(7).toInt();
    entry.location = q.value(8).toString();
    Put(entry);
  }
  return true;

}

QString SyncSongs::LocationOf(const Song &song) {

  const QString url = QString::fromUtf8(song.url().toEncoded());
  return song.has_cue() ? url + u'#' + QString::number(song.beginning_nanosec()) : url;

}

void SyncSongs::Put(const Entry &entry) {

  const Entry previous = entries_.value(entry.id);
  if (previous.is_valid()) {
    if (by_location_.value(previous.location, -1) == entry.id) by_location_.remove(previous.location);
    if (previous.is_present() && by_collection_id_.value(previous.collection_id, -1) == entry.id) by_collection_id_.remove(previous.collection_id);
  }
  entries_.insert(entry.id, entry);
  if (!entry.location.isEmpty()) by_location_.insert(entry.location, entry.id);
  if (entry.is_present()) {
    by_collection_id_.insert(entry.collection_id, entry.id);
    missing_.Remove(entry.id);
    present_.Set(entry.id, entry.ref);
  }
  else {
    present_.Remove(entry.id);
    missing_.Set(entry.id, entry.ref);
  }

}

bool SyncSongs::Save(const Entry &entry) {

  QSqlQuery &q = state_->Prepared(u"UPDATE sync_songs SET keys = ?, files = ?, title = ?, artist = ?, length_ms = ?, collection_id = ?, location = ? WHERE id = ?"_s);
  q.addBindValue(ListToText(entry.ref.keys));
  q.addBindValue(ListToText(entry.ref.files));
  q.addBindValue(NotNull(entry.ref.title));
  q.addBindValue(NotNull(entry.ref.artist));
  q.addBindValue(entry.ref.length_ms);
  q.addBindValue(entry.collection_id);
  q.addBindValue(NotNull(entry.location));
  q.addBindValue(entry.id);
  if (!q.exec()) {
    qLog(Error) << "Sync songs:" << q.lastError().text();
    return false;
  }
  return true;

}

// Whether the file can still be the song of the entry: one of its keys is known, or it's only the length that says so.
bool SyncSongs::IsSameSong(const Entry &entry, const SongRef &ref) {

  if (std::any_of(ref.keys.begin(), ref.keys.end(), [&entry](const QString &key) { return entry.ref.keys.contains(key); })) return true;
  if (ref.length_ms <= 0 || entry.ref.length_ms <= 0) return true;
  return qAbs(ref.length_ms - entry.ref.length_ms) <= SongRefIndex::kMaxLengthDifferenceMs;

}

qint64 SyncSongs::FindEntry(const Song &song, const SongRef &ref, const bool same_id) const {

  // The same file, also with other tags. A file replaced by another song with the same name has another length.
  const qint64 same_location = by_location_.value(LocationOf(song), -1);
  if (same_location != -1 && IsSameSong(entries_.value(same_location), ref)) return same_location;

  // Renamed or moved by the collection, which keeps its id. SQLite uses the id of a deleted song again, so a key has to fit.
  const qint64 same_collection_id = by_collection_id_.value(song.id(), -1);
  if (same_collection_id != -1) {
    // The title and the file name can be changed at once, then no key fits.
    if (same_id && IsSameSong(entries_.value(same_collection_id), ref)) return same_collection_id;
    const SongRef known = entries_.value(same_collection_id).ref;
    const auto known_key = [&known](const QString &key) { return known.keys.contains(key); };
    if (std::any_of(ref.keys.begin(), ref.keys.end(), known_key)) return same_collection_id;
  }

  // A song that was missing is back, or the file was moved outside.
  const SongRefIndex::Match match = missing_.Find(ref);
  return match.result == SongRefIndex::Result::Found ? match.id : -1;

}

qint64 SyncSongs::IdOfFile(const QUrl &url) const {

  const qint64 id = by_location_.value(QString::fromUtf8(url.toEncoded()), -1);
  return id != -1 && entries_.value(id).is_present() ? id : -1;

}

qint64 SyncSongs::IdOf(const Song &song) const {

  const qint64 id = by_collection_id_.value(song.id(), -1);
  return id != -1 && entries_.value(id).location == LocationOf(song) ? id : -1;

}

qint64 SyncSongs::Observe(const Song &song, bool *changed, const bool same_id) {

  if (changed) *changed = false;
  if (song.id() == -1) return -1;

  const SongRef ref = SongRef::FromSong(song);
  const QString location = LocationOf(song);
  qint64 id = FindEntry(song, ref, same_id);

  // Another entry that had this file or this collection id before.
  const qint64 old_location = by_location_.value(location, -1);
  if (old_location != -1 && old_location != id) SetMissing(old_location, true);
  const qint64 old_collection_id = by_collection_id_.value(song.id(), -1);
  if (old_collection_id != -1 && old_collection_id != id) SetMissing(old_collection_id, false);

  if (id == -1) {
    Entry entry;
    entry.uid = QUuid::createUuid().toString(QUuid::Id128);
    entry.ref = ref;
    entry.collection_id = song.id();
    entry.location = location;
    QSqlQuery &q = state_->Prepared(u"INSERT INTO sync_songs (uid, keys, files, title, artist, length_ms, collection_id, location) VALUES (?, ?, ?, ?, ?, ?, ?, ?)"_s);
    q.addBindValue(entry.uid);
    q.addBindValue(ListToText(ref.keys));
    q.addBindValue(ListToText(ref.files));
    q.addBindValue(NotNull(ref.title));
    q.addBindValue(NotNull(ref.artist));
    q.addBindValue(ref.length_ms);
    q.addBindValue(entry.collection_id);
    q.addBindValue(NotNull(location));
    if (!q.exec()) {
      qLog(Error) << "Sync songs:" << q.lastError().text();
      return -1;
    }
    entry.id = q.lastInsertId().toLongLong();
    Put(entry);
    if (changed) *changed = true;
    return entry.id;
  }

  Entry entry = entries_.value(id);
  const SongRef previous = entry.ref;
  entry.ref = ref;
  entry.ref.AddEarlier(previous.keys, previous.files);
  entry.ref.keys = entry.ref.keys.mid(0, kMaxEarlier);
  entry.ref.files = entry.ref.files.mid(0, kMaxEarlier);
  const bool ref_changed = entry.ref != previous;
  if (ref_changed || entry.collection_id != song.id() || entry.location != location) {
    entry.collection_id = song.id();
    entry.location = location;
    if (!Save(entry)) return -1;
    Put(entry);
  }
  if (changed) *changed = ref_changed;
  return id;

}

void SyncSongs::SetMissing(const qint64 id, const bool forget_location) {

  Entry entry = entries_.value(id);
  if (!entry.is_valid() || (!entry.is_present() && !forget_location)) return;
  entry.collection_id = -1;
  if (forget_location) entry.location.clear();
  if (Save(entry)) Put(entry);

}

void SyncSongs::Remove(const Song &song) {
  const qint64 id = by_collection_id_.value(song.id(), -1);
  // The location is kept: the file is often back at the same place, for example on a drive that was unplugged.
  if (id != -1) SetMissing(id, false);
}

void SyncSongs::RemoveAllExcept(const SongList &songs) {

  QSet<QString> locations;
  QSet<int> collection_ids;
  for (const Song &song : songs) {
    locations.insert(LocationOf(song));
    collection_ids.insert(song.id());
  }
  const QList<qint64> all = entries_.keys();
  for (const qint64 id : all) {
    const Entry entry = entries_.value(id);
    if (entry.is_present() && !locations.contains(entry.location) && !collection_ids.contains(entry.collection_id)) SetMissing(id, false);
  }

}
