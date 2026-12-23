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

#ifndef ANIMATEDCOVERANSWER_H
#define ANIMATEDCOVERANSWER_H

#include "config.h"

#include <QtPlugin>
#include <QApplication>
#include <QObject>
#include <QTimer>
#include <QList>
#include <QString>
#include <QByteArray>
#include <QFile>
#include <QImage>
#include <QMessageBox>
#include <QAbstractButton>

#include "covermanager/albumcoverimageresult.h"

#ifdef HAVE_JXL

// Included once in each test which uses the animated JPEG XL cover.
Q_IMPORT_PLUGIN(StrawberryJxlImagePlugin)

// Answers each question about an animated cover shown while it exists by the role of the button, and counts them.
class AnimatedCoverAnswer {
 public:
  explicit AnimatedCoverAnswer(const QMessageBox::ButtonRole role) : shown_(0) {
    timer_.setInterval(10);
    QObject::connect(&timer_, &QTimer::timeout, &timer_, [this, role]() {
      QMessageBox *message_box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
      if (!message_box || message_box->objectName() != QLatin1String("animated_cover_question")) return;
      const QList<QAbstractButton*> buttons = message_box->buttons();
      for (QAbstractButton *button : buttons) {
        if (message_box->buttonRole(button) != role) continue;
        ++shown_;
        button->click();
        return;
      }
    });
    timer_.start();
  }

  int shown() const { return shown_; }

 private:
  QTimer timer_;
  int shown_;
};

inline QByteArray ReadCoverFile(const QString &filename) {
  QFile file(filename);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

inline AlbumCoverImageResult AnimatedJxlCover() {
  AlbumCoverImageResult result;
  result.image_data = ReadCoverFile(QStringLiteral(":/covers/animated.jxl"));
  result.mime_type = QStringLiteral("image/jxl");
  result.image.loadFromData(result.image_data);
  return result;
}

#endif  // HAVE_JXL

#endif  // ANIMATEDCOVERANSWER_H
