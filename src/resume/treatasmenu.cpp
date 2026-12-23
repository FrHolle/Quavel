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

#include "treatasmenu.h"

#include <QAction>
#include <QActionGroup>

#include "resumemanager.h"
#include "resumerecord.h"
#include "workresolver.h"

TreatAsMenu::TreatAsMenu(const SharedPtr<ResumeManager> resume_manager, const SelectedSongs &selected_songs, QWidget *parent)
    : QMenu(tr("Treat album as"), parent),
      resume_manager_(resume_manager),
      selected_songs_(selected_songs),
      group_(new QActionGroup(this)) {

  AddMark(tr("Automatic, by genre"), QString());
  addSeparator();
  AddMark(tr("Audiobook"), QLatin1String(ResumeRecord::kKindAudiobook));
  AddMark(tr("Radio play"), QLatin1String(ResumeRecord::kKindDrama));
  AddMark(tr("Podcast"), QLatin1String(ResumeRecord::kKindPodcast));
  AddMark(tr("Music"), QLatin1String(WorkMarks::kMusic));

  QObject::connect(this, &QMenu::aboutToShow, this, &TreatAsMenu::UpdateChecked);

}

void TreatAsMenu::AddMark(const QString &text, const QString &mark) {

  QAction *action = addAction(text);
  action->setCheckable(true);
  action->setData(mark);
  group_->addAction(action);
  QObject::connect(action, &QAction::triggered, this, [this, mark]() { resume_manager_->MarkAlbums(selected_songs_(), mark); });

}

void TreatAsMenu::UpdateChecked() {

  const QString mark = resume_manager_->MarkOfAlbums(selected_songs_());
  const QList<QAction*> actions = group_->actions();
  for (QAction *action : actions) {
    action->setChecked(action->data().toString() == mark);
  }

}
