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

#include "resumepromptbar.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>

#include "constants/timeconstants.h"
#include "utilities/timeutils.h"
#include "resumemanager.h"

using namespace Qt::Literals::StringLiterals;

ResumePromptBar::ResumePromptBar(ResumeManager *resume_manager, QWidget *parent)
    : QFrame(parent),
      label_(new QLabel(this)),
      button_continue_(new QPushButton(this)),
      button_restart_(new QPushButton(tr("From the start"), this)),
      countdown_timer_(new QTimer(this)),
      seconds_left_(0) {

  setObjectName(u"resume_prompt_bar"_s);
  setFrameShape(QFrame::StyledPanel);
  setAutoFillBackground(true);
  setBackgroundRole(QPalette::AlternateBase);

  label_->setTextFormat(Qt::PlainText);
  label_->setWordWrap(true);
  button_continue_->setFocusPolicy(Qt::TabFocus);
  button_restart_->setFocusPolicy(Qt::TabFocus);

  QHBoxLayout *layout = new QHBoxLayout(this);
  layout->addWidget(label_, 1);
  layout->addWidget(button_continue_);
  layout->addWidget(button_restart_);

  countdown_timer_->setInterval(1000);
  QObject::connect(countdown_timer_, &QTimer::timeout, this, &ResumePromptBar::UpdateCountdown);
  QObject::connect(button_continue_, &QPushButton::clicked, resume_manager, &ResumeManager::ContinuePrompt);
  QObject::connect(button_restart_, &QPushButton::clicked, resume_manager, &ResumeManager::RestartPrompt);
  QObject::connect(resume_manager, &ResumeManager::PromptStarted, this, &ResumePromptBar::Start);
  QObject::connect(resume_manager, &ResumeManager::PromptFinished, this, [this]() {
    countdown_timer_->stop();
    hide();
  });

  hide();

}

QString ResumePromptBar::Question(const QString &work_title, const QString &track_title, const qint64 position_ms) {

  const QString position = Utilities::PrettyTimeNanosec(position_ms * kNsecPerMsec);
  QString title = work_title;
  if (title.isEmpty()) title = track_title;
  else if (!track_title.isEmpty() && track_title.compare(work_title, Qt::CaseInsensitive) != 0) title += u" \u2013 "_s + track_title;
  return title.isEmpty() ? tr("Continue at %1?").arg(position) : tr("%1: Continue at %2?").arg(title, position);

}

void ResumePromptBar::Start(const QString &work_title, const QString &track_title, const qint64 position_ms) {

  label_->setText(Question(work_title, track_title, position_ms));
  seconds_left_ = ResumeManager::kPromptMsec / 1000 + 1;
  UpdateCountdown();
  countdown_timer_->start();
  show();

}

void ResumePromptBar::UpdateCountdown() {

  if (seconds_left_ > 0) --seconds_left_;
  button_continue_->setText(tr("Continue (%1)").arg(seconds_left_));

}
