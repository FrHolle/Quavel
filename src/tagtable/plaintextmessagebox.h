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

#ifndef PLAINTEXTMESSAGEBOX_H
#define PLAINTEXTMESSAGEBOX_H

#include <QString>
#include <QWidget>
#include <QMessageBox>

// Message boxes which show their text as plain text.
// The static QMessageBox functions interpret a text with something like a tag as rich text, so file names, tags and texts from online sources could change the text, or load local files like /dev/zero or a named pipe as images, which never ends.
namespace PlainTextMessageBox {

inline QMessageBox::StandardButton Show(QWidget *parent, const QMessageBox::Icon icon, const QString &title, const QString &text, const QMessageBox::StandardButtons buttons, const QMessageBox::StandardButton default_button) {

  QMessageBox box(icon, title, text, buttons, parent);
  box.setTextFormat(Qt::PlainText);
  if (default_button != QMessageBox::NoButton) box.setDefaultButton(default_button);
  return static_cast<QMessageBox::StandardButton>(box.exec());

}

inline void Information(QWidget *parent, const QString &title, const QString &text) {
  Show(parent, QMessageBox::Information, title, text, QMessageBox::Ok, QMessageBox::Ok);
}

inline void Warning(QWidget *parent, const QString &title, const QString &text) {
  Show(parent, QMessageBox::Warning, title, text, QMessageBox::Ok, QMessageBox::Ok);
}

inline void Critical(QWidget *parent, const QString &title, const QString &text) {
  Show(parent, QMessageBox::Critical, title, text, QMessageBox::Ok, QMessageBox::Ok);
}

inline QMessageBox::StandardButton Question(QWidget *parent, const QString &title, const QString &text, const QMessageBox::StandardButtons buttons, const QMessageBox::StandardButton default_button) {
  return Show(parent, QMessageBox::Question, title, text, buttons, default_button);
}

}  // namespace PlainTextMessageBox

#endif  // PLAINTEXTMESSAGEBOX_H
