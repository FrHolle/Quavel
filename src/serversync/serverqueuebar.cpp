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

#include <functional>

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPalette>
#include <QPushButton>
#include <QString>

#include "constants/timeconstants.h"
#include "core/song.h"
#include "utilities/timeutils.h"
#include "serverqueuebar.h"
#include "serversyncapi.h"

using namespace Qt::Literals::StringLiterals;

ServerQueueBar::ServerQueueBar(QWidget *parent) : QFrame(parent), label_(new QLabel(this)) {

  setObjectName(u"server_queue_bar"_s);
  setFrameShape(QFrame::StyledPanel);
  setAutoFillBackground(true);
  setBackgroundRole(QPalette::AlternateBase);

  label_->setTextFormat(Qt::PlainText);
  label_->setWordWrap(true);
  QPushButton *button_continue = new QPushButton(tr("Continue there"), this);
  QPushButton *button_reject = new QPushButton(tr("No"), this);
  button_continue->setFocusPolicy(Qt::TabFocus);
  button_reject->setFocusPolicy(Qt::TabFocus);

  QHBoxLayout *layout = new QHBoxLayout(this);
  layout->addWidget(label_, 1);
  layout->addWidget(button_continue);
  layout->addWidget(button_reject);

  QObject::connect(button_continue, &QPushButton::clicked, this, [this]() { Answer(true); });
  QObject::connect(button_reject, &QPushButton::clicked, this, [this]() { Answer(false); });

  hide();

}

QString ServerQueueBar::Question(const ServerSyncApi::Queue &queue) {

  const Song song = queue.songs.value(queue.index);
  const QString position = Utilities::PrettyTimeNanosec(queue.position_ms * kNsecPerMsec);
  const QString time = queue.changed_ms > 0 ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(queue.changed_ms), QLocale::ShortFormat) : tr("unknown time");
  return tr("Another device played \"%1\" up to %2 (%3, %n song(s) in the queue).", nullptr, static_cast<int>(queue.songs.count())).arg(song.PrettyTitleWithArtist(), position, time);

}

void ServerQueueBar::Offer(const ServerSyncApi::Queue &queue, const std::function<void(const bool accepted)> &answer) {
  label_->setText(Question(queue));
  answer_ = answer;
  show();
}

void ServerQueueBar::Answer(const bool accepted) {

  hide();
  const std::function<void(const bool accepted)> answer = answer_;
  answer_ = nullptr;
  if (answer) answer(accepted);

}
