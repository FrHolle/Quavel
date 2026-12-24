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

#ifndef TAGCOVER_H
#define TAGCOVER_H

#include <QByteArray>
#include <QString>

#include "covermanager/confirmedcoverfiles.h"

// A change of the cover in the tag table which is not saved yet.
struct TagCover {
  enum class Action {
    None,
    // Embed the image and/or save it as cover file in the album folder.
    Set,
    // Remove the embedded cover, cover files are kept.
    RemoveEmbedded,
    // Show no cover for the song in the collection, the file is not changed.
    Unset,
    // Forget the chosen or unset cover in the collection, the file is not changed.
    Reset,
    // Remove the embedded cover and delete the cover files of the song.
    Delete
  };
  Action action = Action::None;
  // The image in the format it's saved in.
  QByteArray data;
  QString mimetype;
  bool embed = false;
  bool cover_file = false;
  // The cover files the user confirmed deleting.
  ConfirmedCoverFiles confirmed_files;
};

#endif  // TAGCOVER_H
