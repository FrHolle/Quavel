/*
 * Strawberry Music Player
 * Copyright 2026, Jonas Kvinge <jonas@jkvinge.net>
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

#include <algorithm>

#include <QToolButton>
#include <QEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QPalette>
#include <QRect>
#include <QString>
#include <QStyle>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QTimer>

#include "marqueetoolbutton.h"

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr int kIntervalMsec = 33;
constexpr int kPauseMsec = 2000;
constexpr int kPixelsPerSecond = 40;
constexpr int kMargin = 4;
constexpr char16_t kGap[] = u"   \u2022   ";
}  // namespace

MarqueeToolButton::MarqueeToolButton(QWidget *parent)
    : QToolButton(parent),
      timer_(new QTimer(this)),
      max_width_(0),
      scrolling_(false) {

  timer_->setInterval(kIntervalMsec);
  QObject::connect(timer_, &QTimer::timeout, this, qOverload<>(&MarqueeToolButton::update));

}

void MarqueeToolButton::SetMarqueeText(const QString &text, const int max_width) {

  if (text == text_ && max_width == max_width_) return;

  text_ = text;
  max_width_ = max_width;
  elapsed_timer_.start();
  UpdateText();

}

void MarqueeToolButton::UpdateText() {

  // The size of the button is from the shortened text. Styles can turn animations off, the text is only shortened then.
  QString text = fontMetrics().elidedText(text_, Qt::ElideRight, max_width_);
  scrolling_ = text != text_ && style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, this) > 0;
  text.replace(u'&', "&&"_L1);
  setText(text);
  UpdateTimer();
  update();

}

void MarqueeToolButton::UpdateTimer() {

  if (scrolling_ && isVisible()) {
    if (!timer_->isActive()) {
      elapsed_timer_.start();
      timer_->start();
    }
  }
  else {
    timer_->stop();
  }

}

int MarqueeToolButton::RoundWidth() const {
  return fontMetrics().horizontalAdvance(text_ + QString::fromUtf16(kGap));
}

int MarqueeToolButton::ScrollOffset(const qint64 elapsed_msec, const int round_width) {

  if (elapsed_msec <= 0 || round_width <= 0) return 0;
  const qint64 scroll_msec = std::max(1LL, static_cast<qint64>(round_width) * 1000 / kPixelsPerSecond);
  const qint64 position_msec = elapsed_msec % (kPauseMsec + scroll_msec);
  if (position_msec <= kPauseMsec) return 0;
  return static_cast<int>((position_msec - kPauseMsec) * round_width / scroll_msec);

}

void MarqueeToolButton::paintEvent(QPaintEvent *e) {

  if (!scrolling_) {
    QToolButton::paintEvent(e);
    return;
  }

  // The style draws the button with the icon, without the text.
  QStyleOptionToolButton option;
  initStyleOption(&option);
  option.text.clear();
  QStylePainter painter(this);
  painter.drawComplexControl(QStyle::CC_ToolButton, option);

  // The text is at the end of the button, next to the icon.
  const int text_width = std::min(max_width_, width() - iconSize().width() - 2 * kMargin);
  const QRect text_rect = QStyle::visualRect(layoutDirection(), rect(), QRect(width() - kMargin - text_width, 0, text_width, height()));
  painter.setClipRect(text_rect);
  painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText));
  const int round_width = RoundWidth();
  const int offset = ScrollOffset(elapsed_timer_.elapsed(), round_width);
  const QString text = text_ + QString::fromUtf16(kGap);
  const int y = (height() - fontMetrics().height()) / 2 + fontMetrics().ascent();
  // The text moves to the left, followed by its start again.
  painter.drawText(text_rect.left() - offset, y, text);
  painter.drawText(text_rect.left() - offset + round_width, y, text_);

}

void MarqueeToolButton::showEvent(QShowEvent *e) {

  QToolButton::showEvent(e);
  UpdateTimer();

}

void MarqueeToolButton::hideEvent(QHideEvent *e) {

  QToolButton::hideEvent(e);
  UpdateTimer();

}

void MarqueeToolButton::changeEvent(QEvent *e) {

  QToolButton::changeEvent(e);
  if (e->type() == QEvent::FontChange || e->type() == QEvent::StyleChange) UpdateText();

}
