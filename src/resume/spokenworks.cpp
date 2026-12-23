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
