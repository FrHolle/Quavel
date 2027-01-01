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

#ifndef LOCALPLAYLISTS_H
#define LOCALPLAYLISTS_H

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include "core/song.h"

// The playlists of this computer as the sync needs them, implemented by PlaylistSync with the playlist manager. Only playlists with a star,
// without the dynamic ones.
class LocalPlaylists : public QObject {
  Q_OBJECT

 public:
  explicit LocalPlaylists(QObject *parent = nullptr) : QObject(parent) {}

  struct Entry {
    QString id;  // UUID of the playlist item in lower case.
    Song song;
  };
  struct List {
    QString name;
    QList<Entry> entries;
  };
  // What an item should be: existing is the one to take for it, with another id, empty for a new one.
  struct Target {
    Target() : collection_id(-1) {}
    QString id;
    QString existing;
    int collection_id;
  };

  enum class Access {
    Ready,
    Busy,  // Being loaded or saved, try it again a bit later.
    Gone,
  };

  virtual QStringList playlists() const = 0;
  // Whether a local file is there, for telling a removed item from one whose file is missing.
  virtual bool IsFileThere(const QString &filename) const = 0;
  // Whether it's there, with or without a star.
  virtual bool Exists(const QString &playlist) const = 0;
  virtual Access CheckAccess(const QString &playlist) const = 0;
  virtual List Read(const QString &playlist) = 0;
  // Returns the new playlist, empty on error.
  virtual QString Create(const QString &name) = 0;
  virtual void Rename(const QString &playlist, const QString &name) = 0;
  // The playlist then has these items in this order. New items whose song isn't found are left out. Returns the ids it has.
  virtual QStringList Apply(const QString &playlist, const QList<Target> &items) = 0;
  // Takes away the star. A playlist that isn't open is deleted.
  virtual void Remove(const QString &playlist) = 0;
  virtual void AddStar(const QString &playlist) = 0;
  // Saves changes that wait, and emits Saved() afterwards.
  virtual void Save(const QString &playlist) = 0;
  // For showing how many songs of it are missing here.
  virtual void SetMissing(const QString &playlist, const int count) = 0;

 Q_SIGNALS:
  // Items or the name were changed, or it got a star.
  void Changed(const QString &playlist);
  // It has no star anymore, or was deleted. everywhere is what the user has chosen.
  void Removed(const QString &playlist, const bool everywhere);
  void Saved(const QString &playlist);
};

#endif  // LOCALPLAYLISTS_H
