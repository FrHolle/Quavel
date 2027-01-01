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

#include <QJsonArray>
#include <QJsonValue>
#include <QSet>
#include <QUrl>

#include "constants/timeconstants.h"
#include "core/song.h"
#include "resume/workkey.h"
#include "songref.h"

using namespace Qt::Literals::StringLiterals;

namespace {

void AppendNew(QStringList *list, const QStringList &values) {
  for (const QString &value : values) {
    if (!value.isEmpty() && !list->contains(value)) list->append(value);
  }
}

// An empty list when one of the values isn't a text, or is too long.
QStringList ReadList(const QJsonValue &value, const int max_count) {

  QStringList list;
  const QJsonArray array = value.toArray();
  for (const QJsonValue &entry : array) {
    const QString text = entry.toString();
    if (text.isEmpty() || text.length() > SongRef::kMaxTextLength) return QStringList();
    if (!list.contains(text)) list << text;
    if (list.count() == max_count) break;
  }
  return list;

}

}  // namespace

bool SongRef::IsMetaKey(const QString &key) {
  return key.startsWith("meta:"_L1);
}

bool SongRef::is_valid() const {
  return std::any_of(keys.begin(), keys.end(), IsMetaKey);
}

bool SongRef::operator==(const SongRef &other) const {
  return keys == other.keys && files == other.files && title == other.title && artist == other.artist && length_ms == other.length_ms;
}

void SongRef::AddEarlier(const QStringList &earlier_keys, const QStringList &earlier_files) {
  AppendNew(&keys, earlier_keys);
  AppendNew(&files, earlier_files);
}

QJsonObject SongRef::ToJson() const {

  QStringList written_keys = keys.mid(0, kMaxKeys);
  if (!std::any_of(written_keys.begin(), written_keys.end(), IsMetaKey)) {
    const auto meta = std::find_if(keys.begin(), keys.end(), IsMetaKey);
    if (meta != keys.end()) written_keys.last() = *meta;
  }

  QJsonObject object;
  object["k"_L1] = QJsonArray::fromStringList(written_keys);
  if (!files.isEmpty()) object["f"_L1] = QJsonArray::fromStringList(files.mid(0, kMaxFiles));
  object["title"_L1] = title.left(kMaxTextLength);
  object["artist"_L1] = artist.left(kMaxTextLength);
  object["ms"_L1] = length_ms;
  return object;

}

SongRef SongRef::FromJson(const QJsonObject &object) {

  SongRef ref;
  ref.keys = ReadList(object["k"_L1], kMaxKeys);
  ref.files = ReadList(object["f"_L1], kMaxFiles);
  ref.title = object["title"_L1].toString();
  ref.artist = object["artist"_L1].toString();
  ref.length_ms = std::max(0LL, object["ms"_L1].toInteger());
  if (!ref.is_valid() || ref.title.length() > kMaxTextLength || ref.artist.length() > kMaxTextLength) return SongRef();
  return ref;

}

SongRef SongRef::FromSong(const Song &song) {

  SongRef ref;
  AppendNew(&ref.keys, QStringList() << WorkKey::SongKey(song) << WorkKey::MetaKey(song));
  if (song.url().isLocalFile()) AppendNew(&ref.files, QStringList() << FileEnd(song.url().toLocalFile()));
  ref.title = song.title();
  ref.artist = song.artist();
  ref.length_ms = std::max(0LL, song.length_nanosec() / kNsecPerMsec);
  return ref;

}

QString SongRef::FileEnd(const QString &path) {

  const QStringList parts = path.split(u'/', Qt::SkipEmptyParts);
  QStringList end;
  for (const QString &part : parts.mid(std::max(0LL, static_cast<qlonglong>(parts.count()) - 2))) end << WorkKey::NormalizeKeyPart(part);
  return end.join(u'/');

}

// Without the length, which is rounded and can be different on another device.
QString SongRefIndex::IndexKey(const QString &key) {
  return SongRef::IsMetaKey(key) ? key.left(key.lastIndexOf(u'|')) : key;
}

// Without artist and album, a title like "Track 1" fits too many songs.
bool SongRefIndex::IsWeakKey(const QString &key) {
  return key.startsWith("meta:||"_L1);
}

void SongRefIndex::Clear() {
  songs_.clear();
  by_key_.clear();
}

void SongRefIndex::Set(const qint64 id, const SongRef &ref) {

  Remove(id);
  songs_.insert(id, ref);
  for (const QString &key : ref.keys) {
    const QString index_key = IndexKey(key);
    if (!by_key_.contains(index_key, id)) by_key_.insert(index_key, id);
  }

}

void SongRefIndex::Remove(const qint64 id) {

  const auto it = songs_.constFind(id);
  if (it == songs_.constEnd()) return;
  for (const QString &key : it->keys) by_key_.remove(IndexKey(key), id);
  songs_.erase(it);

}

SongRefIndex::Match SongRefIndex::Find(const SongRef &ref) const {

  const auto same_file = [this, &ref](const qint64 id) {
    const QStringList files = songs_.value(id).files;
    return std::any_of(ref.files.begin(), ref.files.end(), [&files](const QString &file) { return files.contains(file); });
  };

  // The songs of all keys count, also of the earlier ones: when the tags of two songs were swapped on one device, the current key fits the
  // wrong one of the two files here.
  QSet<qint64> certain;
  QSet<qint64> uncertain;
  for (const QString &key : ref.keys) {
    if (SongRef::IsMetaKey(key)) continue;
    const QList<qint64> ids = by_key_.values(IndexKey(key));
    for (const qint64 id : ids) certain.insert(id);
  }
  if (certain.isEmpty()) {
    for (const QString &key : ref.keys) {
      if (!SongRef::IsMetaKey(key)) continue;
      const QList<qint64> ids = by_key_.values(IndexKey(key));
      for (const qint64 id : ids) {
        const qint64 length_ms = songs_.value(id).length_ms;
        const bool length_known = ref.length_ms > 0 && length_ms > 0;
        if (length_known && qAbs(ref.length_ms - length_ms) > kMaxLengthDifferenceMs) continue;
        if (length_known && !IsWeakKey(key)) certain.insert(id);
        else uncertain.insert(id);
      }
    }
  }

  Match match;
  const QSet<qint64> all = certain + uncertain;
  match.candidates = all.values();
  std::sort(match.candidates.begin(), match.candidates.end());
  if (match.candidates.isEmpty()) return match;

  if (all.count() == 1 && certain.count() == 1) {
    match.result = Result::Found;
    match.id = match.candidates.first();
    return match;
  }

  QList<qint64> with_file;
  std::copy_if(match.candidates.begin(), match.candidates.end(), std::back_inserter(with_file), same_file);
  if (with_file.count() == 1) {
    match.result = Result::Found;
    match.id = with_file.first();
  }
  else {
    match.result = Result::Ambiguous;
  }
  return match;

}
