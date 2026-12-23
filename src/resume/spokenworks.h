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

#ifndef SPOKENWORKS_H
#define SPOKENWORKS_H

#include <QtGlobal>
#include <QList>
#include <QString>

#include "core/song.h"
#include "resumerecord.h"
#include "workresolver.h"

// A spoken word work of the collection with its songs and resume position.
struct SpokenWork {
  WorkInfo info;
  QString title;
  QString artist;
  SongList songs;

  // The resume position, invalid if there's none.
  ResumeRecord record;
  // Index of the song to continue at, -1 when the work isn't in progress, or its chapter isn't in the collection.
  int current = -1;
  bool in_progress = false;
  bool finished = false;
  // Position and length of the whole work.
  qint64 position_ms = 0;
  qint64 length_ms = 0;

  double progress() const { return length_ms > 0 ? qBound(0.0, static_cast<double>(position_ms) / static_cast<double>(length_ms), 1.0) : 0.0; }

  // Finds the record of the work in records, the newest first.
  void SetRecord(const QList<ResumeRecord> &records, const qint64 now_ms);
  // Index of the song of the record, -1 if it's not there.
  int IndexOf(const ResumeRecord &song_record) const;

  // All works of the songs with the chapters in order, sorted by title.
  static QList<SpokenWork> FromSongs(const SongList &songs, WorkResolver resolver);
};

#endif  // SPOKENWORKS_H
