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
#include <QFont>
#include <QInputDialog>
#include <QList>
#include <QLocale>
#include <QMenu>

#include "resumemanager.h"
#include "resumerecord.h"

using namespace Qt::Literals::StringLiterals;

SpeedButton::SpeedButton(const SharedPtr<ResumeManager> resume_manager, QMenu *menu, QWidget *parent)
    : QToolButton(parent),
      resume_manager_(resume_manager),
      menu_(menu),
      group_(new QActionGroup(this)),
      action_other_(new QAction(tr("Other speed..."), this)),
      work_(false) {

  setObjectName(u"speed_button"_s);
  setAutoRaise(true);
  setToolButtonStyle(Qt::ToolButtonTextOnly);
  setAccessibleName(tr("Playback speed"));

  if (!menu_->isEmpty()) menu_->addSeparator();
  AddSpeeds(false);
  // Only for works, music has fixed steps.
  menu_->addAction(action_other_);
  setMenu(menu_);

  QObject::connect(action_other_, &QAction::triggered, this, &SpeedButton::ChooseSpeed);
  // Only emitted when the click doesn't open the menu.
  QObject::connect(this, &QToolButton::clicked, &*resume_manager_, &ResumeManager::ResetSpeed);
  QObject::connect(&*resume_manager_, &ResumeManager::SpeedChanged, this, &SpeedButton::SpeedChanged);
  SpeedChanged(resume_manager_->speed());

}

void SpeedButton::AddSpeeds(const bool work) {

  work_ = work;
  qDeleteAll(group_->actions());
  const QList<double> speeds = ResumeManager::SpeedSteps(work);
  for (const double speed : speeds) {
    QAction *action = new QAction(SpeedText(speed), group_);
    action->setCheckable(true);
    action->setData(speed);
    menu_->insertAction(menu_->actions().contains(action_other_) ? action_other_ : nullptr, action);
    QObject::connect(action, &QAction::triggered, this, [this, speed]() { resume_manager_->SetSpeed(speed); });
  }
  action_other_->setVisible(work);

}

QString SpeedButton::SpeedText(const double speed) {

  QLocale locale;
  locale.setNumberOptions(QLocale::OmitGroupSeparator);
  // Rounded first, so the shortest text doesn't have more than two decimals.
  return locale.toString(std::round(speed * 100.0) / 100.0, 'g', QLocale::FloatingPointShortest) + QChar(0x00D7);

}

QString SpeedButton::ToolTipText(const ResumeManager::SpeedLimit limit, const bool work, const double speed) {

  switch (limit) {
    case ResumeManager::SpeedLimit::Unsupported:
      return tr("The speed can't be changed, the GStreamer element scaletempo is missing");
    case ResumeManager::SpeedLimit::Radio:
      return tr("The speed can't be changed for radio, it's a live stream");
    case ResumeManager::SpeedLimit::SongInWork:
      return tr("Songs in audiobooks are played at normal speed, this can be changed in the settings");
    case ResumeManager::SpeedLimit::None:
      break;
  }
  if (work) return tr("Playback speed of this audiobook");
  if (speed != 1.0) return tr("Music is played at %1, click to go back to normal speed").arg(SpeedText(speed));
  return tr("Plays music slower or faster at the same pitch, for example to practise or to write down notes and lyrics");

}

void SpeedButton::SpeedChanged(const double speed) {

  const ResumeManager::SpeedLimit limit = resume_manager_->speed_limit();
  const bool work = resume_manager_->is_work_speed();
  const bool can_reset = !work && speed != 1.0 && limit == ResumeManager::SpeedLimit::None;

  // Not while one of its actions is triggered, the actions only change with the track.
  if (work != work_) AddSpeeds(work);

  const QString tooltip = ToolTipText(limit, work, speed);
  setText(SpeedText(speed));
  setToolTip(tooltip);
  setEnabled(limit == ResumeManager::SpeedLimit::None);
  menu_->menuAction()->setEnabled(limit == ResumeManager::SpeedLimit::None);
  menu_->menuAction()->setToolTip(tooltip);
  // The shortcuts of the actions also work when the menu is disabled, the manager ignores them then.
  setPopupMode(can_reset ? QToolButton::MenuButtonPopup : QToolButton::InstantPopup);
  QFont speed_font = font();
  speed_font.setBold(speed != 1.0);
  setFont(speed_font);
  setCheckable(can_reset);
  setChecked(can_reset);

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
  // Music can have started while the dialog was open.
  if (ok && resume_manager_->is_work_speed()) resume_manager_->SetSpeed(speed);

}
