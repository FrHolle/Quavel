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

#include "config.h"

#include <QWidget>
#include <QPointer>
#include <QMessageBox>
#include <QPushButton>
#include <QAbstractButton>

#include "core/song.h"
#include "animatedcoverdialog.h"

using namespace Qt::Literals::StringLiterals;

bool AnimatedCoverDialog::SongLosesAnimation(const Song &song) {
  return Song::is_mp4(song.filetype()) && song.save_embedded_cover_supported();
}

AnimatedCoverDialog::Answer AnimatedCoverDialog::Ask(QWidget *parent) {

  QPointer<QMessageBox> message_box = new QMessageBox(QMessageBox::Question, tr("Animated cover"), tr("M4A files only support GIF and PNG as animated cover. The cover is embedded as still image (JPEG)."), QMessageBox::NoButton, parent);
  message_box->setObjectName(u"animated_cover_question"_s);
  message_box->setTextFormat(Qt::PlainText);
  QPushButton *button_still_image = message_box->addButton(tr("Embed as still image"), QMessageBox::AcceptRole);
  QPushButton *button_file = message_box->addButton(tr("Save as file in the album folder"), QMessageBox::ActionRole);
  button_file->setToolTip(tr("Keeps the animation, the cover is not embedded."));
  QPushButton *button_cancel = message_box->addButton(QMessageBox::Cancel);
  message_box->setDefaultButton(button_cancel);
  message_box->setEscapeButton(button_cancel);
  message_box->exec();

  if (!message_box) return Answer::Cancel;

  const QAbstractButton *clicked_button = message_box->clickedButton();
  Answer answer = Answer::Cancel;
  if (clicked_button == button_still_image) {
    answer = Answer::StillImage;
  }
  else if (clicked_button == button_file) {
    answer = Answer::File;
  }
  delete message_box;

  return answer;

}
