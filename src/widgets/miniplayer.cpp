/*
 * Strawberry Music Player
 * Copyright 2026, Strawberrytag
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

#include <utility>

#include <QWidget>
#include <QWindow>
#include <QApplication>
#include <QString>
#include <QImage>
#include <QPixmap>
#include <QIcon>
#include <QSize>
#include <QPoint>
#include <QLabel>
#include <QMenu>
#include <QAction>
#include <QActionGroup>
#include <QToolButton>
#include <QSizeGrip>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QPainter>
#include <QFont>
#include <QFontMetrics>
#include <QPalette>
#include <QColor>
#include <QList>
#include <QEnterEvent>
#include <QEvent>
#include <QTimer>
#include <QGraphicsEffect>
#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QWheelEvent>
#include <QHideEvent>
#include <QCloseEvent>
#include <QPainterPath>
#include <QPen>

#include "core/settings.h"
#include "core/iconloader.h"
#include "engine/enginebase.h"
#include "analyzer/analyzercontainer.h"
#include "miniplayerlyrics.h"
#include "constants/miniplayersettings.h"
#include "utilities/strutils.h"
#include "miniplayer.h"

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr int kMargin = 6;
constexpr int kDefaultWidth = 460;
constexpr int kDefaultHeight = 84;
constexpr int kOpacities[] = { 100, 90, 75, 60, 40 };
constexpr int kBackgroundOpacityHalf = 50;
constexpr int kLyricsUpdateMsec = 200;
constexpr int kSpinIntervalMsec = 40;
constexpr double kSpinSecondsPerTurn = 6.0;

// A label which shortens its text with an ellipsis to its current width, the whole text is in the tooltip then.
class ElidedLabel : public QLabel {
 public:
  explicit ElidedLabel(QWidget *parent) : QLabel(parent) {}
  void SetFullText(const QString &text) {
    full_text_ = text;
    Elide();
  }

 protected:
  void resizeEvent(QResizeEvent *e) override {
    QLabel::resizeEvent(e);
    Elide();
  }

 private:
  void Elide() {
    const QString text = fontMetrics().elidedText(full_text_, Qt::ElideRight, width());
    setText(text);
    setToolTip(text == full_text_ ? QString() : Utilities::PlainTextForRichWidget(full_text_));
  }
  QString full_text_;
};

// Draws an outline in the opposite brightness around the text, so it stays readable on any desktop.
class TextOutlineEffect : public QGraphicsEffect {
 public:
  explicit TextOutlineEffect(QWidget *widget) : QGraphicsEffect(widget), widget_(widget) {}

  QRectF boundingRectFor(const QRectF &rect) const override { return rect.adjusted(-2, -2, 2, 2); }

 protected:
  void draw(QPainter *painter) override {
    QPoint offset;
    const QPixmap source = sourcePixmap(Qt::LogicalCoordinates, &offset, QGraphicsEffect::PadToEffectiveBoundingRect);
    if (source.isNull()) return;
    QPixmap outline = source;
    {
      QPainter p(&outline);
      p.setCompositionMode(QPainter::CompositionMode_SourceIn);
      p.fillRect(QRectF(QPointF(0, 0), outline.deviceIndependentSize()), widget_->palette().color(QPalette::WindowText).lightness() < 128 ? Qt::white : Qt::black);
    }
    for (int x = -1; x <= 1; ++x) {
      for (int y = -1; y <= 1; ++y) {
        if (x != 0 || y != 0) painter->drawPixmap(offset + QPoint(x, y), outline);
      }
    }
    painter->drawPixmap(offset, source);
  }

 private:
  QWidget *widget_;
};

}  // namespace

MiniPlayer::MiniPlayer(QWidget *parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint),
      main_layout_(new QVBoxLayout(this)),
      top_layout_(new QBoxLayout(QBoxLayout::LeftToRight)),
      text_layout_(nullptr),
      text_widget_(new QWidget(this)),
      cover_label_(new QLabel(this)),
      lyrics_widget_(new MiniPlayerLyrics(this)),
      show_lyrics_action_(nullptr),
      lyrics_timer_(new QTimer(this)),
      click_timer_(new QTimer(this)),
      title_label_(new ElidedLabel(text_widget_)),
      artist_label_(new ElidedLabel(text_widget_)),
      album_label_(new ElidedLabel(text_widget_)),
      buttons_widget_(new QWidget(this)),
      previous_button_(new QToolButton(buttons_widget_)),
      play_pause_button_(new QToolButton(buttons_widget_)),
      next_button_(new QToolButton(buttons_widget_)),
      analyzer_(new AnalyzerContainer(this, QString::fromLatin1(MiniPlayerSettings::kAnalyzerSettingsGroup))),
      size_grip_(new QSizeGrip(this)),
      menu_(new QMenu(tr("Mini player"), this)),
      show_cover_(MiniPlayerSettings::kDefaultShowCover),
      show_title_(MiniPlayerSettings::kDefaultShowTitle),
      show_artist_(MiniPlayerSettings::kDefaultShowArtist),
      show_album_(MiniPlayerSettings::kDefaultShowAlbum),
      show_buttons_(MiniPlayerSettings::kDefaultShowButtons),
      show_analyzer_(MiniPlayerSettings::kDefaultShowAnalyzer),
      stay_on_top_(MiniPlayerSettings::kDefaultStayOnTop),
      show_when_minimized_(MiniPlayerSettings::kDefaultShowWhenMinimized),
      opacity_(MiniPlayerSettings::kDefaultOpacity),
      analyzer_below_(MiniPlayerSettings::kDefaultAnalyzerBelow),
      background_opacity_(MiniPlayerSettings::kDefaultBackgroundOpacity),
      hovered_(false),
      show_lyrics_(MiniPlayerSettings::kDefaultShowLyrics),
      portrait_(false),
      round_cover_(MiniPlayerSettings::kDefaultRoundCover),
      spin_angle_(0.0),
      spin_timer_(new QTimer(this)),
      pressed_(false) {

  // Needed for the see-through background, it has to be set before the window is created.
  // The window always has an alpha channel, the background is painted with the chosen opacity.
  setAttribute(Qt::WA_TranslucentBackground);
  setWindowTitle(tr("Mini player"));
  setMinimumSize(120, 40);

  Load();

  // Cover or lyrics with the text and the buttons right below them as one block, the analyzer beside it or below it.
  // When the mini player is higher than wide, the analyzer is below the block, see UpdateLayout().
  main_layout_->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
  main_layout_->setSpacing(kMargin);
  top_layout_->setContentsMargins(0, 0, 0, 0);
  top_layout_->setSpacing(kMargin);
  main_layout_->addLayout(top_layout_, 1);
  cover_layout_ = new QVBoxLayout;
  cover_layout_->setContentsMargins(0, 0, 0, 0);
  cover_layout_->setSpacing(kMargin);
  block_width_ = 0;
  top_layout_->addLayout(cover_layout_, 0);

  // The lyrics take the place of the cover, a click on either switches between them.
  cover_label_->setAlignment(Qt::AlignCenter);
  cover_label_->setToolTip(tr("Click to show the lyrics"));
  cover_layout_->addWidget(cover_label_, 0, Qt::AlignHCenter);
  lyrics_widget_->setToolTip(tr("Click to show the cover"));
  cover_layout_->addWidget(lyrics_widget_, 0, Qt::AlignHCenter);

  lyrics_timer_->setInterval(kLyricsUpdateMsec);
  QObject::connect(lyrics_timer_, &QTimer::timeout, this, &MiniPlayer::UpdateLyricsPosition);
  spin_timer_->setInterval(kSpinIntervalMsec);
  QObject::connect(spin_timer_, &QTimer::timeout, this, &MiniPlayer::SpinCover);
  click_timer_->setSingleShot(true);
  click_timer_->setInterval(QApplication::doubleClickInterval());
  QObject::connect(click_timer_, &QTimer::timeout, this, [this]() { SetShowLyrics(!show_lyrics_); });

  // The labels must not widen the window, the text is elided instead.
  text_layout_ = new QVBoxLayout(text_widget_);
  text_layout_->setContentsMargins(0, 0, 0, 0);
  text_layout_->setSpacing(0);
  QFont title_font = title_label_->font();
  title_font.setBold(true);
  title_label_->setFont(title_font);
  for (QLabel *label : { title_label_, artist_label_, album_label_ }) {
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    label->setTextFormat(Qt::PlainText);
    text_layout_->addWidget(label);
  }
  text_widget_->setMinimumWidth(40);
  text_widget_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Maximum);
  cover_layout_->addWidget(text_widget_, 0, Qt::AlignHCenter);

  // The buttons belong to the text, right below the title, artist and album.
  QHBoxLayout *buttons_layout = new QHBoxLayout(buttons_widget_);
  buttons_layout->setContentsMargins(0, 0, 0, 0);
  buttons_layout->setSpacing(0);
  for (QToolButton *button : { previous_button_, play_pause_button_, next_button_ }) {
    button->setAutoRaise(true);
    button->setToolButtonStyle(Qt::ToolButtonIconOnly);
    button->setIconSize(QSize(22, 22));
    buttons_layout->addWidget(button);
  }
  buttons_widget_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  text_layout_->addSpacing(2);
  text_layout_->addWidget(buttons_widget_);
  text_layout_->addStretch();

  analyzer_->setMinimumSize(60, 20);
  top_layout_->addWidget(analyzer_, 1);
  QObject::connect(analyzer_, &AnalyzerContainer::WheelEvent, this, &MiniPlayer::WheelEvent);

  size_grip_->resize(size_grip_->sizeHint());

  // Context menu, also at the top of the analyzer's own menu.
  menu_->addAction(IconLoader::Load(u"strawberry"_s), tr("Show main window"), this, &MiniPlayer::ShowMainWindowRequested);
  menu_->addSeparator();
  AddToggle(tr("Show cover"), &show_cover_);
  show_lyrics_action_ = menu_->addAction(tr("Show lyrics instead of the cover"));
  show_lyrics_action_->setCheckable(true);
  show_lyrics_action_->setChecked(show_lyrics_);
  QObject::connect(show_lyrics_action_, &QAction::toggled, this, &MiniPlayer::SetShowLyrics);
  QAction *round_cover_action = menu_->addAction(tr("Round cover spinning like a CD"));
  round_cover_action->setCheckable(true);
  round_cover_action->setChecked(round_cover_);
  QObject::connect(round_cover_action, &QAction::toggled, this, [this](const bool checked) {
    round_cover_ = checked;
    spin_angle_ = 0.0;
    UpdateLayout();
    Save();
  });
  AddToggle(tr("Show title"), &show_title_);
  AddToggle(tr("Show artist"), &show_artist_);
  AddToggle(tr("Show album"), &show_album_);
  AddToggle(tr("Show playback buttons"), &show_buttons_);
  AddToggle(tr("Show analyzer"), &show_analyzer_);
  menu_->addSeparator();
  QAction *stay_on_top_action = menu_->addAction(tr("Always on top"));
  stay_on_top_action->setCheckable(true);
  QAction *show_when_minimized_action = menu_->addAction(tr("Show when the main window is minimized"));
  show_when_minimized_action->setCheckable(true);
  QActionGroup *position_group = AddChoices(menu_->addMenu(tr("Analyzer position")), { { tr("Beside the other elements"), 0 }, { tr("Below the other elements"), 1 } }, analyzer_below_ ? 1 : 0);
  QActionGroup *background_group = AddChoices(menu_->addMenu(tr("Background")), { { tr("Opaque"), 100 }, { tr("Semi-transparent"), kBackgroundOpacityHalf }, { tr("Transparent"), 0 } }, background_opacity_);
  QList<std::pair<QString, int>> opacities;
  for (const int opacity : kOpacities) opacities << std::make_pair(tr("%1 %").arg(opacity), opacity);
  QActionGroup *opacity_group = AddChoices(menu_->addMenu(tr("Opacity")), opacities, opacity_);
  menu_->addSeparator();
  menu_->addAction(tr("Close mini player"), this, &MiniPlayer::hide);
  analyzer_->AddMenu(menu_);

  stay_on_top_action->setChecked(stay_on_top_);
  show_when_minimized_action->setChecked(show_when_minimized_);
  QObject::connect(stay_on_top_action, &QAction::toggled, this, [this](const bool checked) {
    SetStayOnTop(checked);
    Save();
  });
  QObject::connect(show_when_minimized_action, &QAction::toggled, this, [this](const bool checked) {
    show_when_minimized_ = checked;
    Save();
  });
  QObject::connect(opacity_group, &QActionGroup::triggered, this, [this](QAction *action) {
    opacity_ = action->data().toInt();
    setWindowOpacity(opacity_ / 100.0);
    Save();
  });
  QObject::connect(position_group, &QActionGroup::triggered, this, [this](QAction *action) {
    SetAnalyzerBelow(action->data().toInt() == 1);
    Save();
  });
  QObject::connect(background_group, &QActionGroup::triggered, this, [this](QAction *action) {
    SetBackgroundOpacity(action->data().toInt());
    Save();
  });

  SetAnalyzerBelow(analyzer_below_);
  SetBackgroundOpacity(background_opacity_);
  SetStayOnTop(stay_on_top_);
  setWindowOpacity(opacity_ / 100.0);
  ApplyVisibility();
  Stopped();

}

MiniPlayer::~MiniPlayer() = default;

void MiniPlayer::Load() {

  Settings s;
  s.beginGroup(MiniPlayerSettings::kSettingsGroup);
  show_cover_ = s.value(MiniPlayerSettings::kShowCover, MiniPlayerSettings::kDefaultShowCover).toBool();
  show_title_ = s.value(MiniPlayerSettings::kShowTitle, MiniPlayerSettings::kDefaultShowTitle).toBool();
  show_artist_ = s.value(MiniPlayerSettings::kShowArtist, MiniPlayerSettings::kDefaultShowArtist).toBool();
  show_album_ = s.value(MiniPlayerSettings::kShowAlbum, MiniPlayerSettings::kDefaultShowAlbum).toBool();
  show_buttons_ = s.value(MiniPlayerSettings::kShowButtons, MiniPlayerSettings::kDefaultShowButtons).toBool();
  show_analyzer_ = s.value(MiniPlayerSettings::kShowAnalyzer, MiniPlayerSettings::kDefaultShowAnalyzer).toBool();
  stay_on_top_ = s.value(MiniPlayerSettings::kStayOnTop, MiniPlayerSettings::kDefaultStayOnTop).toBool();
  show_when_minimized_ = s.value(MiniPlayerSettings::kShowWhenMinimized, MiniPlayerSettings::kDefaultShowWhenMinimized).toBool();
  opacity_ = qBound(20, s.value(MiniPlayerSettings::kOpacity, MiniPlayerSettings::kDefaultOpacity).toInt(), 100);
  analyzer_below_ = s.value(MiniPlayerSettings::kAnalyzerBelow, MiniPlayerSettings::kDefaultAnalyzerBelow).toBool();
  background_opacity_ = qBound(0, s.value(MiniPlayerSettings::kBackgroundOpacity, MiniPlayerSettings::kDefaultBackgroundOpacity).toInt(), 100);
  show_lyrics_ = s.value(MiniPlayerSettings::kShowLyrics, MiniPlayerSettings::kDefaultShowLyrics).toBool();
  round_cover_ = s.value(MiniPlayerSettings::kRoundCover, MiniPlayerSettings::kDefaultRoundCover).toBool();
  const QByteArray geometry = s.value(MiniPlayerSettings::kGeometry).toByteArray();
  s.endGroup();

  if (geometry.isEmpty() || !restoreGeometry(geometry)) {
    resize(kDefaultWidth, kDefaultHeight);
  }

}

void MiniPlayer::Save() {

  Settings s;
  s.beginGroup(MiniPlayerSettings::kSettingsGroup);
  s.setValue(MiniPlayerSettings::kShowCover, show_cover_);
  s.setValue(MiniPlayerSettings::kShowTitle, show_title_);
  s.setValue(MiniPlayerSettings::kShowArtist, show_artist_);
  s.setValue(MiniPlayerSettings::kShowAlbum, show_album_);
  s.setValue(MiniPlayerSettings::kShowButtons, show_buttons_);
  s.setValue(MiniPlayerSettings::kShowAnalyzer, show_analyzer_);
  s.setValue(MiniPlayerSettings::kStayOnTop, stay_on_top_);
  s.setValue(MiniPlayerSettings::kShowWhenMinimized, show_when_minimized_);
  s.setValue(MiniPlayerSettings::kOpacity, opacity_);
  s.setValue(MiniPlayerSettings::kAnalyzerBelow, analyzer_below_);
  s.setValue(MiniPlayerSettings::kBackgroundOpacity, background_opacity_);
  s.setValue(MiniPlayerSettings::kShowLyrics, show_lyrics_);
  s.setValue(MiniPlayerSettings::kRoundCover, round_cover_);
  if (isVisible()) s.setValue(MiniPlayerSettings::kGeometry, saveGeometry());
  s.endGroup();

}

QAction *MiniPlayer::AddToggle(const QString &text, bool *value) {

  QAction *action = menu_->addAction(text);
  action->setCheckable(true);
  action->setChecked(*value);
  QObject::connect(action, &QAction::toggled, this, [this, value](const bool checked) {
    *value = checked;
    ApplyVisibility();
    Save();
  });

  return action;

}

void MiniPlayer::ApplyVisibility() {

  cover_label_->setVisible(show_cover_ && !show_lyrics_);
  lyrics_widget_->setVisible(show_cover_ && show_lyrics_);
  if (lyrics_widget_->isVisibleTo(this)) {
    lyrics_timer_->start();
    UpdateLyricsPosition();
  }
  else {
    lyrics_timer_->stop();
  }
  title_label_->setVisible(show_title_);
  artist_label_->setVisible(show_artist_);
  album_label_->setVisible(show_album_);
  const bool show_buttons = show_buttons_ && play_pause_button_->defaultAction();
  buttons_widget_->setVisible(show_buttons);
  text_widget_->setVisible(show_title_ || show_artist_ || show_album_ || show_buttons);
  analyzer_->setVisible(show_analyzer_);
  UpdateLabels();
  UpdateLayout();

}

void MiniPlayer::SetStayOnTop(const bool stay_on_top) {

  stay_on_top_ = stay_on_top;
  const bool visible = isVisible();
  setWindowFlag(Qt::WindowStaysOnTopHint, stay_on_top_);
  // Changing the window flags hides the window.
  if (visible) show();

}

QActionGroup *MiniPlayer::AddChoices(QMenu *menu, const QList<std::pair<QString, int>> &choices, const int current) {

  QActionGroup *group = new QActionGroup(this);
  for (const std::pair<QString, int> &choice : choices) {
    QAction *action = menu->addAction(choice.first);
    action->setCheckable(true);
    action->setData(choice.second);
    action->setChecked(choice.second == current);
    group->addAction(action);
  }

  return group;

}

void MiniPlayer::SetAnalyzerBelow(const bool below) {

  analyzer_below_ = below;

  if (below) {
    top_layout_->removeWidget(analyzer_);
    main_layout_->addWidget(analyzer_, 1);
  }
  else {
    main_layout_->removeWidget(analyzer_);
    top_layout_->addWidget(analyzer_, 1);
  }

  UpdateLayout();

}

void MiniPlayer::UpdateLayout() {

  portrait_ = height() > width();

  top_layout_->setDirection(portrait_ ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
  main_layout_->setStretchFactor(top_layout_, analyzer_below_ ? 0 : 1);

  // Beside the analyzer the block starts at the left edge, otherwise it's centered.
  const bool analyzer_beside = !portrait_ && !analyzer_below_ && show_analyzer_;
  top_layout_->setAlignment(cover_layout_, analyzer_beside ? (Qt::AlignLeft | Qt::AlignVCenter) : (Qt::AlignHCenter | (show_analyzer_ ? Qt::AlignTop : Qt::AlignVCenter)));

  // The text is flush with a square cover and centered below a round one, without a cover it's centered unless the analyzer is beside it.
  const bool cover_shown = show_cover_ && !show_lyrics_;
  const bool centered = cover_shown ? round_cover_ : !analyzer_beside;
  const Qt::Alignment horizontal = centered ? Qt::AlignHCenter : Qt::AlignLeft;
  for (QLabel *label : { title_label_, artist_label_, album_label_ }) {
    label->setAlignment(horizontal | Qt::AlignVCenter);
  }
  text_layout_->setAlignment(buttons_widget_, horizontal);

  UpdateTextWidth();
  UpdateCover();

}

void MiniPlayer::UpdateTextWidth() {

  // Below the cover or the lyrics the text is as wide as they are, longer texts are shortened.
  int text_width = 0;
  if (show_cover_) {
    text_width = block_width_;
  }
  else if (portrait_ || analyzer_below_ || !show_analyzer_) {
    text_width = width() - 2 * kMargin;
  }
  else {
    // Beside the analyzer the widest of the full texts and the buttons, but at most 40 % of the mini player.
    text_width = buttons_widget_->isVisibleTo(this) ? buttons_widget_->sizeHint().width() : 0;
    const QList<std::pair<QLabel*, QString>> labels = { { title_label_, title_ }, { artist_label_, artist_ }, { album_label_, album_ } };
    for (const std::pair<QLabel*, QString> &label : labels) {
      if (label.first->isVisibleTo(this)) text_width = qMax(text_width, label.first->fontMetrics().horizontalAdvance(label.second) + 2);
    }
    text_width = qMin(text_width, width() * 2 / 5);
  }
  text_widget_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Maximum);
  text_widget_->setFixedWidth(qMax(40, text_width));

}

void MiniPlayer::SetBackgroundOpacity(const int opacity) {

  background_opacity_ = opacity;

  // The analyzers paint their background with the window color, so they become see-through too.
  QPalette p = palette();
  for (const QPalette::ColorGroup group : { QPalette::Active, QPalette::Inactive, QPalette::Disabled }) {
    QColor color = p.color(group, QPalette::Window);
    color.setAlpha(qBound(0, opacity * 255 / 100, 255));
    p.setColor(group, QPalette::Window, color);
  }
  setPalette(p);
  lyrics_widget_->SetBackgroundOpacity(opacity);

  // Without a background the theme's text color can't be relied on, a light theme would put black text onto a dark desktop.
  QPalette text_palette;
  if (opacity <= 0) {
    text_palette.setColor(QPalette::WindowText, Qt::white);
  }
  text_widget_->setPalette(text_palette);

  // On a see-through background an outline keeps the title, artist and album readable on any desktop.
  if (opacity < 100) {
    text_widget_->setGraphicsEffect(new TextOutlineEffect(text_widget_));
  }
  else {
    text_widget_->setGraphicsEffect(nullptr);
  }
  update();

}

void MiniPlayer::Popup() {

  setWindowState(windowState() & ~Qt::WindowMinimized);
  show();
  raise();

}

void MiniPlayer::SetEngine(SharedPtr<EngineBase> engine) {
  engine_ = engine;
  analyzer_->SetEngine(engine);
}

void MiniPlayer::SetShowLyrics(const bool show_lyrics) {

  if (show_lyrics == show_lyrics_) return;
  show_lyrics_ = show_lyrics;
  if (show_lyrics_action_ && show_lyrics_action_->isChecked() != show_lyrics_) show_lyrics_action_->setChecked(show_lyrics_);
  ApplyVisibility();
  Save();

}

void MiniPlayer::SetLyrics(const QString &lyrics, const Utilities::LRCLines &synced_lyrics_lines, const qint64 offset_msec) {

  lyrics_widget_->SetLyrics(lyrics, synced_lyrics_lines, offset_msec);
  UpdateLyricsPosition();

}

void MiniPlayer::UpdateLyricsPosition() {

  if (!engine_ || !lyrics_widget_->isVisible()) return;

  const bool active = engine_->state() == EngineBase::State::Playing || engine_->state() == EngineBase::State::Paused;
  lyrics_widget_->SetPosition(active ? engine_->position_nanosec() / 1000000 : 0, active ? engine_->length_nanosec() / 1000000 : 0);

}

void MiniPlayer::SetPlaybackActions(QAction *previous, QAction *play_pause, QAction *next) {

  previous_button_->setDefaultAction(previous);
  play_pause_button_->setDefaultAction(play_pause);
  next_button_->setDefaultAction(next);
  ApplyVisibility();

}

void MiniPlayer::SongChanged(const Song &song) {

  // The cover of the new song is sent separately.
  if (song.artist() != artist_ || song.album() != album_) cover_ = QImage();
  title_ = song.PrettyTitle();
  artist_ = song.artist();
  album_ = song.album();
  UpdateLabels();
  UpdateCover();

}

void MiniPlayer::AlbumCoverLoaded(const Song &song, const QImage &image) {

  Q_UNUSED(song)
  cover_ = image;
  UpdateCover();

}

void MiniPlayer::AlbumCoverFrame(const QImage &image) {

  // The round cover spins and stays still for now, only the square cover is animated.
  if (round_cover_ || !show_cover_ || cover_.isNull() || image.isNull()) return;

  cover_ = image;
  UpdateCover();

}

void MiniPlayer::Stopped() {

  spin_angle_ = 0.0;
  title_ = tr("Not playing");
  artist_.clear();
  album_.clear();
  cover_ = QImage();
  lyrics_widget_->SetLyrics(QString(), Utilities::LRCLines(), 0);
  UpdateLabels();
  UpdateCover();

}

void MiniPlayer::UpdateLabels() {

  static_cast<ElidedLabel*>(title_label_)->SetFullText(title_);
  static_cast<ElidedLabel*>(artist_label_)->SetFullText(artist_);
  static_cast<ElidedLabel*>(album_label_)->SetFullText(album_);
  UpdateTextWidth();

}

void MiniPlayer::UpdateCover() {

  if (!show_cover_) return;

  // The cover and the text below it share the height, so they never overlap.
  // Beside the analyzer the block takes at most half of the width, below each other the analyzer gets half of the height left after the text.
  const int text_height = text_widget_->isVisibleTo(this) ? text_widget_->sizeHint().height() + kMargin : 0;
  const bool stacked = portrait_ || analyzer_below_;
  int width_left = width() - 2 * kMargin;
  int height_left = height() - 2 * kMargin - text_height;
  if (show_analyzer_) {
    if (stacked) height_left = (height_left - kMargin) / 2;
    else width_left = (width_left - kMargin) / 2;
  }
  height_left = qMax(16, height_left);
  const int size = qMax(16, qMin(width_left, height_left));
  // The lyrics are a bit wider than the cover would be, to stay readable.
  const int lyrics_width = qMax(16, stacked ? width() - 2 * kMargin : qMin(width_left, size * 3 / 2));
  cover_label_->setFixedSize(size, size);
  lyrics_widget_->setFixedSize(lyrics_width, height_left);
  block_width_ = show_lyrics_ ? lyrics_width : size;
  UpdateTextWidth();

  QPixmap pixmap;
  if (round_cover_ && !cover_.isNull()) {
    // Like on Android: the cover fills the disc, a non-square cover is cropped to its centered square and the corners are cut off by the circle.
    // It spins while playing.
    const int pixels = static_cast<int>(size * devicePixelRatio());
    const int side = qMin(cover_.width(), cover_.height());
    const QImage square = cover_.copy((cover_.width() - side) / 2, (cover_.height() - side) / 2, side, side).scaled(pixels, pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    cover_round_ = QPixmap(pixels, pixels);
    cover_round_.fill(Qt::transparent);
    QPainter p(&cover_round_);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath circle;
    circle.addEllipse(QRectF(0, 0, pixels, pixels));
    p.setClipPath(circle);
    p.drawImage(0, 0, square);
    p.end();
    DrawRoundCover();
    spin_timer_->start();
    return;
  }

  spin_timer_->stop();
  cover_round_ = QPixmap();
  if (cover_.isNull()) {
    pixmap = IconLoader::Load(u"strawberry"_s).pixmap(size, size);
  }
  else {
    pixmap = QPixmap::fromImage(cover_.scaled(size * devicePixelRatio(), size * devicePixelRatio(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    pixmap.setDevicePixelRatio(devicePixelRatio());
  }
  cover_label_->setPixmap(pixmap);

}

void MiniPlayer::contextMenuEvent(QContextMenuEvent *e) {

  // On the analyzer its own menu opens with the release of the button, with the analyzers, the framerate and this menu at the top.
  // The event comes here because the analyzer doesn't handle it, opening this menu as well would leave the analyzer's menu unreachable.
  QWidget *child = childAt(e->pos());
  if (child && (child == analyzer_ || analyzer_->isAncestorOf(child))) {
    e->ignore();
    return;
  }

  menu_->popup(e->globalPos());
  e->accept();

}

void MiniPlayer::mousePressEvent(QMouseEvent *e) {

  if (e->button() == Qt::LeftButton) {
    pressed_ = true;
    press_pos_ = e->globalPosition().toPoint();
    e->accept();
    return;
  }

  QWidget::mousePressEvent(e);

}

void MiniPlayer::mouseMoveEvent(QMouseEvent *e) {

  // Moving through the window manager also works where windows can't place themselves, for example under Wayland.
  if (pressed_ && (e->buttons() & Qt::LeftButton) && (e->globalPosition().toPoint() - press_pos_).manhattanLength() >= QApplication::startDragDistance()) {
    pressed_ = false;
    if (windowHandle()) windowHandle()->startSystemMove();
    e->accept();
    return;
  }

  QWidget::mouseMoveEvent(e);

}

void MiniPlayer::mouseReleaseEvent(QMouseEvent *e) {

  // A click on the cover or the lyrics switches between them, after the time for a double click, which shows the main window instead.
  if (pressed_ && e->button() == Qt::LeftButton) {
    QWidget *child = childAt(e->position().toPoint());
    if (child && (child == cover_label_ || child == lyrics_widget_)) click_timer_->start();
  }

  pressed_ = false;
  QWidget::mouseReleaseEvent(e);
  Save();

}

void MiniPlayer::mouseDoubleClickEvent(QMouseEvent *e) {

  if (e->button() == Qt::LeftButton) {
    pressed_ = false;
    click_timer_->stop();
    Q_EMIT ShowMainWindowRequested();
    e->accept();
    return;
  }

  QWidget::mouseDoubleClickEvent(e);

}

void MiniPlayer::wheelEvent(QWheelEvent *e) {

  Q_EMIT WheelEvent(e->angleDelta().y());
  e->accept();

}

void MiniPlayer::enterEvent(QEnterEvent *e) {

  hovered_ = true;
  if (background_opacity_ == 0) update();
  QWidget::enterEvent(e);

}

void MiniPlayer::leaveEvent(QEvent *e) {

  hovered_ = false;
  if (background_opacity_ == 0) update();
  QWidget::leaveEvent(e);

}

void MiniPlayer::paintEvent(QPaintEvent *e) {

  Q_UNUSED(e)

  QPainter p(this);
  p.setCompositionMode(QPainter::CompositionMode_Source);
  p.fillRect(rect(), palette().color(QPalette::Window));
  p.setCompositionMode(QPainter::CompositionMode_SourceOver);

  // Without a background the border only shows while the mouse is over the mini player, so it can be found and moved.
  if (background_opacity_ > 0 || hovered_) {
    p.setPen(palette().color(QPalette::Mid));
    p.drawRect(rect().adjusted(0, 0, -1, -1));
  }

}

void MiniPlayer::resizeEvent(QResizeEvent *e) {

  QWidget::resizeEvent(e);

  size_grip_->move(width() - size_grip_->width(), height() - size_grip_->height());
  size_grip_->raise();
  if ((height() > width()) != portrait_) {
    UpdateLayout();
  }
  else {
    UpdateTextWidth();
    UpdateCover();
  }

}

void MiniPlayer::hideEvent(QHideEvent *e) {

  Settings s;
  s.beginGroup(MiniPlayerSettings::kSettingsGroup);
  s.setValue(MiniPlayerSettings::kGeometry, saveGeometry());
  s.endGroup();

  QWidget::hideEvent(e);

}

void MiniPlayer::closeEvent(QCloseEvent *e) {

  // Closing only hides the mini player, it must never end the application.
  e->ignore();
  hide();

}

void MiniPlayer::SpinCover() {

  // Only while playing and visible, a paused song keeps the cover where it is.
  if (!round_cover_ || cover_round_.isNull() || !isVisible() || !cover_label_->isVisible() || !engine_ || engine_->state() != EngineBase::State::Playing) return;

  spin_angle_ += 360.0 * kSpinIntervalMsec / (kSpinSecondsPerTurn * 1000.0);
  if (spin_angle_ >= 360.0) spin_angle_ -= 360.0;
  DrawRoundCover();

}

void MiniPlayer::DrawRoundCover() {

  if (cover_round_.isNull()) return;

  const QSize pixels = cover_round_.size();
  QPixmap pixmap(pixels);
  pixmap.fill(Qt::transparent);
  QPainter p(&pixmap);
  p.setRenderHint(QPainter::Antialiasing);
  p.setRenderHint(QPainter::SmoothPixmapTransform);
  const QPointF center(pixels.width() / 2.0, pixels.height() / 2.0);
  p.translate(center);
  p.rotate(spin_angle_);
  p.translate(-center);
  p.drawPixmap(0, 0, cover_round_);
  p.resetTransform();

  // Like a CD: a hole that lets the background through, with a light ring around it and a thin edge.
  const double radius = pixels.width() / 2.0;
  p.setCompositionMode(QPainter::CompositionMode_Clear);
  p.setPen(Qt::NoPen);
  p.setBrush(Qt::black);
  p.drawEllipse(center, radius * 0.07, radius * 0.07);
  p.setCompositionMode(QPainter::CompositionMode_SourceOver);
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(QColor(255, 255, 255, 110), qMax(1.0, radius * 0.02)));
  p.drawEllipse(center, radius * 0.16, radius * 0.16);
  p.setPen(QPen(QColor(0, 0, 0, 90), qMax(1.0, radius * 0.015)));
  p.drawEllipse(center, radius * 0.075, radius * 0.075);
  p.setPen(QPen(QColor(255, 255, 255, 60), 1.0));
  p.drawEllipse(center, radius - 0.5, radius - 0.5);
  p.end();

  pixmap.setDevicePixelRatio(devicePixelRatio());
  cover_label_->setPixmap(pixmap);

}
