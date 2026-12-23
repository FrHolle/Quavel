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

#include "spokenworks.h"

#include <algorithm>

#include <QCollator>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QRegularExpressionMatch>

#include "constants/timeconstants.h"
#include "workkey.h"

using namespace Qt::Literals::StringLiterals;

void SpokenWork::SetRecord(const QList<ResumeRecord> &records, const qint64 now_ms) {

  record = ResumeRecord();
  current = -1;
  position_ms = 0;
  for (const ResumeRecord &candidate : records) {
    if (candidate.IsSameWork(info.work, info.work_alt) && (!record.is_valid() || ResumeRecord::CompareClock(candidate.t, record.t) > 0)) record = candidate;
  }
  in_progress = record.is_valid() && !record.IsExpired(now_ms);
  finished = record.is_valid() && record.state == QLatin1String(ResumeRecord::kStateFinished);
  if (!in_progress) return;

  current = IndexOf(record);
  for (int i = 0; i < current; ++i) {
    position_ms += std::max(0LL, songs[i].length_nanosec() / kNsecPerMsec);
  }
  if (current >= 0) position_ms += record.pos_ms;

}

int SpokenWork::IndexOf(const ResumeRecord &song_record) const {

  for (int i = 0; i < songs.count(); ++i) {
    if (song_record.IsTrack(WorkKey::SongKey(songs[i]), WorkKey::MetaKey(songs[i]))) return i;
  }
  return -1;

}

QList<SpokenWork> SpokenWork::FromSongs(const SongList &songs, WorkResolver resolver) {

  resolver.Clear();
  QHash<QString, SongList> albums;
  for (const Song &song : songs) {
    if (!song.unavailable()) albums[WorkKey::AlbumKey(song)] << song;
  }

  QHash<QString, SpokenWork> works;
  for (auto it = albums.constBegin(); it != albums.constEnd(); ++it) {
    if (!it.key().isEmpty()) resolver.AddAlbum(it.key(), it.value());
    for (const Song &song : it.value()) {
      const WorkInfo info = resolver.Resolve(song);
      if (!info.is_valid()) continue;
      SpokenWork &work = works[info.work];
      if (work.songs.isEmpty()) {
        work.info = info;
        if (info.single) work.title = song.PrettyTitle();
        else if (song.album().isEmpty()) work.title = QFileInfo(song.url().toLocalFile()).dir().dirName();
        else work.title = song.album();
        work.artist = song.effective_albumartist();
      }
      work.songs << song;
      work.length_ms += std::max(0LL, song.length_nanosec() / kNsecPerMsec);
    }
  }

  QCollator collator;
  collator.setNumericMode(true);
  collator.setCaseSensitivity(Qt::CaseInsensitive);

  QList<SpokenWork> list = works.values();
  for (SpokenWork &work : list) {
    std::sort(work.songs.begin(), work.songs.end(), [&collator](const Song &a, const Song &b) {
      if (std::max(0, a.disc()) != std::max(0, b.disc())) return a.disc() < b.disc();
      if (std::max(0, a.track()) != std::max(0, b.track())) return a.track() < b.track();
      return collator.compare(a.url().path(), b.url().path()) < 0;
    });
  }
  std::sort(list.begin(), list.end(), [&collator](const SpokenWork &a, const SpokenWork &b) {
    const int compare = collator.compare(a.title, b.title);
    return compare == 0 ? a.info.work < b.info.work : compare < 0;
  });
  return list;

}

QSet<QString> MissingWork::KeysOf(const SongList &songs) {

  QSet<QString> keys;
  for (const Song &song : songs) {
    if (song.unavailable()) continue;
    keys << WorkKey::AlbumKey(song) << WorkKey::SongKey(song) << WorkKey::MetaKey(song);
  }
  keys.remove(QString());
  return keys;

}

MissingWork MissingWork::FromRecord(const ResumeRecord &record) {

  // "meta:artist|album|disc|track|title|length"
  static const QRegularExpression regex_meta(u"^meta:([^|]*)\\|(.*)\\|(\\d+)\\|(\\d+)\\|(.*)\\|(\\d+)$"_s);

  MissingWork work;
  work.record = record;

  QRegularExpressionMatch track = regex_meta.match(record.track);
  if (!track.hasMatch()) track = regex_meta.match(record.track_alt);
  // With more than one disc the number is only the one on the disc.
  const int chapter = track.hasMatch() && track.captured(3).toInt() <= 1 ? track.captured(4).toInt() : 0;

  const QStringList keys = QStringList() << record.work << record.work_alt;
  for (const QString &key : keys) {
    if (key.startsWith("album:"_L1)) {
      work.artist = key.section(u'|', 0, 0).mid(6);
      work.title = key.section(u'|', 1);
      work.chapter = chapter;
    }
    else if (key.startsWith("dir:"_L1)) {
      work.title = QDir(key.mid(4)).dirName();
      work.chapter = chapter;
    }
    else if (const QRegularExpressionMatch match = regex_meta.match(key); match.hasMatch()) {
      // One file is the whole work, its number isn't a chapter.
      work.artist = match.captured(1);
      work.title = match.captured(5).isEmpty() ? match.captured(2) : match.captured(5);
    }
    if (!work.title.isEmpty()) return work;
  }

  // Only a MusicBrainz ID, the tags of the chapter have the album.
  if (track.hasMatch()) {
    work.artist = track.captured(1);
    work.title = track.captured(2);
    work.chapter = chapter;
  }
  return work;

}

QList<MissingWork> MissingWork::FromRecords(const QList<ResumeRecord> &records, const QList<SpokenWork> &works, const QSet<QString> &keys, const QList<SpokenWork> &unavailable, const qint64 now_ms) {

  QList<MissingWork> list;
  for (const ResumeRecord &record : records) {
    if (!record.is_valid() || record.IsExpired(now_ms) || keys.contains(record.work) || keys.contains(record.work_alt)) continue;
    const auto same_work = [&record](const SpokenWork &work) { return record.IsSameWork(work.info.work, work.info.work_alt); };
    if (std::any_of(works.begin(), works.end(), same_work)) continue;

    MissingWork missing = FromRecord(record);
    const auto known = std::find_if(unavailable.begin(), unavailable.end(), same_work);
    if (known != unavailable.end()) {
      missing.title = known->title;
      missing.artist = known->artist;
      missing.song = known->songs.first();
    }
    else if (!missing.title.isEmpty()) {
      missing.title[0] = missing.title[0].toUpper();
      for (int i = 0; i < missing.artist.length(); ++i) {
        if (i == 0 || missing.artist[i - 1].isSpace()) missing.artist[i] = missing.artist[i].toUpper();
      }
    }
    if (!missing.title.isEmpty()) list << missing;
  }
  std::sort(list.begin(), list.end(), [](const MissingWork &a, const MissingWork &b) { return ResumeRecord::CompareClock(a.record.t, b.record.t) > 0; });
  return list;

}
