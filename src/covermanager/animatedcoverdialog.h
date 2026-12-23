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

#ifndef ANIMATEDCOVERDIALOG_H
#define ANIMATEDCOVERDIALOG_H

#include <QCoreApplication>
#include <QByteArray>

#include "core/song.h"

class QWidget;

// Asks what to do with an animated cover which would lose its animation when it's embedded in MP4 files.
class AnimatedCoverDialog {
  Q_DECLARE_TR_FUNCTIONS(AnimatedCoverDialog)

 public:
  enum class Answer {
    StillImage,  // Embed the first frame.
    File,        // Save the animated cover as file in the album folder instead of embedding it.
    Cancel       // Don't change the cover.
  };

  // Whether the cover can be embedded in the song, but only as still image.
  static bool SongLosesAnimation(const Song &song);

  // Asks the user, the parent can be deleted while asking, like when quitting, then the answer is to cancel.
  static Answer Ask(QWidget *parent);
};

#endif  // ANIMATEDCOVERDIALOG_H
