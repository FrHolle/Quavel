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

#include "workkey.h"

#include <algorithm>

#include <QtGlobal>
#include <QFileInfo>
#include <QUrl>

#include "constants/timeconstants.h"
#include "core/song.h"
#include "resumerecord.h"

using namespace Qt::Literals::StringLiterals;

namespace WorkKey {

QStringList DefaultGenres() {
  return QStringList() << u"hörbuch"_s << u"hoerbuch"_s << u"audiobook"_s << u"audio book"_s << u"hörspiel"_s << u"hoerspiel"_s << u"radio play"_s << u"radio drama"_s << u"podcast"_s << u"spoken word"_s << u"speech"_s << u"lesung"_s;
}

QString NormalizeKeyPart(const QString &text) {
  return text.normalized(QString::NormalizationForm_KC).toLower().simplified();
}

QString DetectKind(const Song &song, const QStringList &genres) {

  const QString genre = NormalizeKeyPart(song.genre());

  if (genre.contains("podcast"_L1)) return QLatin1String(ResumeRecord::kKindPodcast);
  if (genre.contains(u"hörspiel"_s) || genre.contains("hoerspiel"_L1) || genre.contains("radio play"_L1) || genre.contains("radio drama"_L1)) {
    return QLatin1String(ResumeRecord::kKindDrama);
  }

  if (IsSingleFile(song)) {
    return QLatin1String(ResumeRecord::kKindAudiobook);
  }

  if (!genre.isEmpty()) {
    for (const QString &candidate : genres) {
      const QString normalized = NormalizeKeyPart(candidate);
      if (!normalized.isEmpty() && genre.contains(normalized)) return QLatin1String(ResumeRecord::kKindAudiobook);
    }
  }

  return QString();

}

bool IsSingleFile(const Song &song) {
  return song.url().isLocalFile() && song.url().path().endsWith(".m4b"_L1, Qt::CaseInsensitive);
}

QString AlbumKey(const Song &song) {

  if (!song.album().isEmpty()) {
    return "album:"_L1 + NormalizeKeyPart(song.effective_albumartist()) + u'|' + NormalizeKeyPart(song.album());
  }
  if (song.url().isLocalFile()) {
    // Local folder for now, the sync replaces it with the library root id and the relative folder.
    return "dir:"_L1 + QFileInfo(song.url().toLocalFile()).absolutePath();
  }
  return QString();

}

QString MetaKey(const Song &song) {

  // Length rounded to 2 seconds, so different decoders reporting a slightly different length still match.
  const qint64 length_sec = song.length_nanosec() > 0 ? song.length_nanosec() / kNsecPerSec : 0;
  const qint64 length_rounded = qRound64(static_cast<double>(length_sec) / 2.0) * 2;
  return "meta:"_L1 + NormalizeKeyPart(song.effective_albumartist()) + u'|' + NormalizeKeyPart(song.album()) + u'|' + QString::number(std::max(0, song.disc())) + u'|' + QString::number(std::max(0, song.track())) + u'|' + NormalizeKeyPart(song.title()) + u'|' + QString::number(length_rounded);

}

QString SongKey(const Song &song) {

  if (!song.musicbrainz_track_id().isEmpty()) {
    return "mb:"_L1 + song.musicbrainz_track_id();
  }
  if (!song.musicbrainz_recording_id().isEmpty() && !song.musicbrainz_album_id().isEmpty()) {
    return "mbr:"_L1 + song.musicbrainz_recording_id() + u'|' + song.musicbrainz_album_id();
  }

  return MetaKey(song);

}

QString ForSong(const Song &song, const QString &kind) {

  if (kind == QLatin1String(ResumeRecord::kKindPodcast) || IsSingleFile(song)) {
    return SongKey(song);
  }

  if (!song.musicbrainz_album_id().isEmpty()) {
    return "mbalbum:"_L1 + song.musicbrainz_album_id();
  }

  const QString album_key = AlbumKey(song);
  return album_key.isEmpty() ? SongKey(song) : album_key;

}

}  // namespace WorkKey
