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

#ifndef SERVERQUEUEBAR_H
#define SERVERQUEUEBAR_H

#include <functional>

#include <QFrame>
#include <QString>

#include "serversyncapi.h"

class QLabel;

// Offers the queue another device left on the server, above the playlist. It's never taken over by itself.
class ServerQueueBar : public QFrame {
  Q_OBJECT

 public:
  explicit ServerQueueBar(QWidget *parent = nullptr);

  static QString Question(const ServerSyncApi::Queue &queue);
  void Offer(const ServerSyncApi::Queue &queue, const std::function<void(const bool accepted)> &answer);

 private:
  void Answer(const bool accepted);

 private:
  QLabel *label_;
  std::function<void(const bool accepted)> answer_;
};

#endif  // SERVERQUEUEBAR_H
