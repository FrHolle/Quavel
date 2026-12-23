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

#include "speedbutton.h"

#include <cmath>

#include <QAction>
#include <QActionGroup>
#include <QInputDialog>
#include <QList>
#include <QLocale>
#include <QMenu>

#include "resumemanager.h"
#include "resumerecord.h"

SpeedButton::SpeedButton(const SharedPtr<ResumeManager> resume_manager, QWidget *parent)
    : QToolButton(parent),
      resume_manager_(resume_manager),
      group_(new QActionGroup(this)) {

  setAutoRaise(true);
  setPopupMode(QToolButton::InstantPopup);
  setToolButtonStyle(Qt::ToolButtonTextOnly);
  setToolTip(tr("Playback speed of this audiobook"));
  setAccessibleName(tr("Playback speed"));

  QMenu *menu = new QMenu(this);
  const QList<double> speeds = { 0.75, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0 };
  for (const double speed : speeds) {
    QAction *action = menu->addAction(SpeedText(speed));
    action->setCheckable(true);
    action->setData(speed);
    group_->addAction(action);
    QObject::connect(action, &QAction::triggered, this, [this, speed]() { resume_manager_->SetSpeed(speed); });
  }
  menu->addSeparator();
  menu->addAction(tr("Other speed..."), this, &SpeedButton::ChooseSpeed);
  setMenu(menu);

  QObject::connect(&*resume_manager_, &ResumeManager::SpeedChanged, this, &SpeedButton::SpeedChanged);
  hide();

}

QString SpeedButton::SpeedText(const double speed) {

  QLocale locale;
  locale.setNumberOptions(QLocale::OmitGroupSeparator);
  // Rounded first, so the shortest text doesn't have more than two decimals.
  return locale.toString(std::round(speed * 100.0) / 100.0, 'g', QLocale::FloatingPointShortest) + QChar(0x00D7);

}

void SpeedButton::SpeedChanged(const double speed) {

  setVisible(speed > 0.0 && resume_manager_->supports_speed());
  // A song in an audiobook is played at normal speed.
  setEnabled(resume_manager_->can_change_speed());
  setText(SpeedText(speed));

  const QList<QAction*> actions = group_->actions();
  group_->setExclusionPolicy(QActionGroup::ExclusionPolicy::None);
  for (QAction *action : actions) {
    action->setChecked(std::abs(action->data().toDouble() - speed) < 0.001);
  }
  group_->setExclusionPolicy(QActionGroup::ExclusionPolicy::Exclusive);

}

void SpeedButton::ChooseSpeed() {

  bool ok = false;
  const double speed = QInputDialog::getDouble(this, tr("Playback speed"), tr("Playback speed of this audiobook:"), resume_manager_->speed(), ResumeRecord::kMinSpeed, ResumeRecord::kMaxSpeed, 2, &ok, Qt::WindowFlags(), 0.05);
  if (ok) resume_manager_->SetSpeed(speed);

}
