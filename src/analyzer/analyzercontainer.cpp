/*
   Strawberry Music Player
   This file was part of Clementine.
   Copyright 2010, David Sansome <me@davidsansome.com>

   Strawberry is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   Strawberry is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with Strawberry.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "config.h"

#include <chrono>

#include <QObject>
#include <QWidget>
#include <QVariant>
#include <QString>
#include <QTimer>
#include <QBoxLayout>
#include <QLayout>
#include <QMenu>
#include <QAction>
#include <QActionGroup>
#include <QSettings>
#include <QtEvents>

#include "analyzercontainer.h"

#include "analyzerbase.h"
#include "blockanalyzer.h"
#include "boomanalyzer.h"
#include "turbineanalyzer.h"
#include "sonogramanalyzer.h"
#include "waverubberanalyzer.h"
#include "rainbowanalyzer.h"

#include "includes/shared_ptr.h"
#include "core/logging.h"
#include "core/settings.h"
#include "constants/moodbarsettings.h"
#ifdef HAVE_MOODBAR
#  include "moodbar/moodbarrenderer.h"
#endif
#include "engine/enginebase.h"

using namespace std::chrono_literals;
using namespace Qt::Literals::StringLiterals;

namespace {
constexpr char kSettingsGroup[] = "Analyzer";
constexpr char kSettingsType[] = "type";
constexpr char kSettingsFramerate[] = "framerate";
constexpr int kLowFramerate = 20;
constexpr int kMediumFramerate = 25;
constexpr int kHighFramerate = 30;
constexpr int kSuperHighFramerate = 60;
}  // namespace

AnalyzerContainer::AnalyzerContainer(QWidget *parent, const QString &settings_group)
    : QWidget(parent),
      settings_group_(settings_group.isEmpty() ? QString::fromLatin1(kSettingsGroup) : settings_group),
      current_framerate_(kMediumFramerate),
      context_menu_(new QMenu(this)),
      context_menu_framerate_(new QMenu(tr("Framerate"), this)),
      group_(new QActionGroup(this)),
      group_framerate_(new QActionGroup(this)),
      mood_action_(nullptr),
      mood_enabled_(false),
      double_click_timer_(new QTimer(this)),
      ignore_next_click_(false),
      current_analyzer_(nullptr),
      engine_(nullptr) {

  QHBoxLayout *layout = new QHBoxLayout(this);
  setLayout(layout);
  layout->setContentsMargins(0, 0, 0, 0);

  // Init framerate sub-menu
  AddFramerate(tr("Low (%1 fps)").arg(kLowFramerate), kLowFramerate);
  AddFramerate(tr("Medium (%1 fps)").arg(kMediumFramerate), kMediumFramerate);
  AddFramerate(tr("High (%1 fps)").arg(kHighFramerate), kHighFramerate);
  AddFramerate(tr("Super high (%1 fps)").arg(kSuperHighFramerate), kSuperHighFramerate);

  context_menu_->addMenu(context_menu_framerate_);
  context_menu_->addSeparator();

  AddAnalyzerType<BlockAnalyzer>();
  AddAnalyzerType<BoomAnalyzer>();
  AddAnalyzerType<TurbineAnalyzer>();
  AddAnalyzerType<SonogramAnalyzer>();
  AddAnalyzerType<WaveRubberAnalyzer>();
  AddAnalyzerType<RainbowDashAnalyzer>();
  AddAnalyzerType<NyanCatAnalyzer>();

  disable_action_ = context_menu_->addAction(tr("No analyzer"), this, [this]() {
    DisableAnalyzer();
    Save();
  });
  disable_action_->setCheckable(true);
  group_->addAction(disable_action_);

  context_menu_->addSeparator();

#ifdef HAVE_MOODBAR
  mood_action_ = context_menu_->addAction(tr("Colors from moodbar"));
  mood_action_->setCheckable(true);
  QObject::connect(mood_action_, &QAction::toggled, this, [this](const bool checked) {
    mood_enabled_ = checked;
    Settings s;
    s.beginGroup(MoodbarSettings::kAnalyzerSettingsGroup);
    s.setValue(MoodbarSettings::kAnalyzerColors, checked);
    s.endGroup();
    PushMoodColors();
    Q_EMIT MoodbarColorsToggled(checked);
  });
  context_menu_->addSeparator();
#endif

  double_click_timer_->setSingleShot(true);
  double_click_timer_->setInterval(250ms);
  QObject::connect(double_click_timer_, &QTimer::timeout, this, &AnalyzerContainer::ShowPopupMenu);

  Load();

}

void AnalyzerContainer::mouseReleaseEvent(QMouseEvent *e) {

  if (e->button() == Qt::RightButton) {
    context_menu_->popup(e->globalPosition().toPoint());
  }

}

void AnalyzerContainer::ShowPopupMenu() {
  context_menu_->popup(last_click_pos_);
}

void AnalyzerContainer::wheelEvent(QWheelEvent *e) {
  Q_EMIT WheelEvent(e->angleDelta().y());
}

void AnalyzerContainer::SetEngine(SharedPtr<EngineBase> engine) {

  if (current_analyzer_) current_analyzer_->set_engine(engine);
  engine_ = engine;

}

void AnalyzerContainer::PushMoodColors() {

  if (current_analyzer_) current_analyzer_->SetMoodColors(mood_colors_, mood_enabled_);

}

void AnalyzerContainer::SetMoodbarData(const QByteArray &moodbar_data) {

#ifdef HAVE_MOODBAR
  if (moodbar_data.isEmpty()) {
    mood_colors_.clear();
  }
  else {
    Settings s;
    s.beginGroup(MoodbarSettings::kSettingsGroup);
    const MoodbarSettings::Style style = static_cast<MoodbarSettings::Style>(s.value(MoodbarSettings::kStyle, static_cast<int>(MoodbarSettings::kDefaultStyle)).toInt());
    s.endGroup();
    mood_colors_ = MoodbarRenderer::Colors(moodbar_data, style, palette());
  }
  PushMoodColors();
#else
  Q_UNUSED(moodbar_data)
#endif

}

void AnalyzerContainer::SetMoodColorsEnabled(const bool enabled) {

  if (mood_action_ && mood_action_->isChecked() != enabled) mood_action_->setChecked(enabled);

}

void AnalyzerContainer::AddMenu(QMenu *menu) {

  QAction *first = context_menu_->actions().value(0);
  context_menu_->insertMenu(first, menu);
  context_menu_->insertSeparator(first);

}

void AnalyzerContainer::DisableAnalyzer() {

  delete current_analyzer_;
  current_analyzer_ = nullptr;

}

bool AnalyzerContainer::ChangeAnalyzer(const int id) {

  QObject *instance = analyzer_types_.at(id)->newInstance(Q_ARG(QWidget*, this));

  if (!instance) {
    qLog(Warning) << "Couldn't initialize a new" << analyzer_types_[id]->className();
    return false;
  }

  delete current_analyzer_;
  current_analyzer_ = qobject_cast<AnalyzerBase*>(instance);
  current_analyzer_->set_engine(engine_);
  current_analyzer_->SetMoodColors(mood_colors_, mood_enabled_);
  // Even if it is not supposed to happen, I don't want to get a dbz error
  current_framerate_ = current_framerate_ == 0 ? kMediumFramerate : current_framerate_;
  current_analyzer_->ChangeTimeout(1000 / current_framerate_);

  layout()->addWidget(current_analyzer_);

  return true;

}

void AnalyzerContainer::ChangeFramerate(int new_framerate) {

  if (current_analyzer_) {
    // Even if it is not supposed to happen, I don't want to get a dbz error
    new_framerate = new_framerate == 0 ? kMediumFramerate : new_framerate;
    current_analyzer_->ChangeTimeout(1000 / new_framerate);

    // notify the current analyzer that the framerate has changed
    current_analyzer_->framerateChanged();
  }
  // For now, framerate is common for all analyzers. Maybe each analyzer should have its own framerate?
  current_framerate_ = new_framerate;

}

void AnalyzerContainer::Load() {

  Settings s;
  s.beginGroup(settings_group_);
  QString type = s.value(kSettingsType, u"BlockAnalyzer"_s).toString();
  current_framerate_ = s.value(kSettingsFramerate, kMediumFramerate).toInt();
  s.endGroup();

  s.beginGroup(MoodbarSettings::kAnalyzerSettingsGroup);
  mood_enabled_ = s.value(MoodbarSettings::kAnalyzerColors, MoodbarSettings::kDefaultAnalyzerColors).toBool();
  s.endGroup();
  if (mood_action_) mood_action_->setChecked(mood_enabled_);
  // A framerate which isn't in the menu, like from an edited or damaged settings file, gives a timer interval of 0 or below, so the analyzer was drawn all the time or never, and no framerate was checked in the menu.
  if (!framerate_list_.contains(current_framerate_)) {
    current_framerate_ = kMediumFramerate;
  }

  // Analyzer
  if (type.isEmpty()) {
    DisableAnalyzer();
    disable_action_->setChecked(true);
  }
  else {
    for (int i = 0; i < analyzer_types_.count(); ++i) {
      if (type == QString::fromLatin1(analyzer_types_[i]->className())) {
        ChangeAnalyzer(i);
        QAction *action = actions_.value(i);
        action->setChecked(true);
        break;
      }
    }
    if (!current_analyzer_) {
      ChangeAnalyzer(0);
      QAction *action = actions_.value(0);
      action->setChecked(true);
    }
  }

  // Framerate
  const QList<QAction*> actions = group_framerate_->actions();
  for (int i = 0; i < framerate_list_.count(); ++i) {
    if (current_framerate_ == framerate_list_.value(i)) {
      ChangeFramerate(current_framerate_);
      QAction *action = actions[i];
      action->setChecked(true);
      break;
    }
  }

}

void AnalyzerContainer::SaveFramerate() {

  Settings s;
  s.beginGroup(settings_group_);
  s.setValue(kSettingsFramerate, current_framerate_);
  s.endGroup();

}

void AnalyzerContainer::Save() {

  Settings s;
  s.beginGroup(settings_group_);
  s.setValue(kSettingsType, current_analyzer_ ? QString::fromLatin1(current_analyzer_->metaObject()->className()) : QVariant());
  s.endGroup();

}

void AnalyzerContainer::AddFramerate(const QString &name, const int framerate) {

  QAction *action = context_menu_framerate_->addAction(name);
  group_framerate_->addAction(action);
  framerate_list_ << framerate;
  action->setCheckable(true);
  QObject::connect(action, &QAction::triggered, this, [this, framerate]() {
    ChangeFramerate(framerate);
    SaveFramerate();
  });

}
