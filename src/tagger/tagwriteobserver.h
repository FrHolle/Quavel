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

#ifndef TAGWRITEOBSERVER_H
#define TAGWRITEOBSERVER_H

#include <QMap>
#include <QString>
#include <QStringList>

#include "core/song.h"

// Gets to know every change of the tags of a file by the tagger, whatever part of the program makes it. The functions are called in the thread that
// writes, while the file is locked. The play count and the rating alone are not reported.
class TagWriteObserver {
 public:
  TagWriteObserver() = default;
  virtual ~TagWriteObserver() = default;

  enum class Cover { Unchanged, Set, Removed };

  // While it's not active the files are not read.
  virtual bool active() const = 0;
  // Before writing, with the song and the text tags of the file. Returns a name for Finished().
  virtual QString Started(const QString &filename, const Song &song, const QMap<QString, QStringList> &properties) = 0;
  // After writing, also when it failed, with what is in the file now. song is invalid when it couldn't be read.
  virtual void Finished(const QString &name, const QString &filename, const Song &song, const QMap<QString, QStringList> &properties, const Cover cover) = 0;

 private:
  Q_DISABLE_COPY(TagWriteObserver)
};

#endif  // TAGWRITEOBSERVER_H
