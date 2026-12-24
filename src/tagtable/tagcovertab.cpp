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

#include "tagcovertab.h"

#include <algorithm>

#include <QAction>
#include <QCheckBox>
#include <QEvent>
#include <QGridLayout>
#include <QLabel>
#include <QPixmap>
#include <QResizeEvent>
#include <QSizePolicy>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr int kMinCoverSize = 160;
constexpr int kMaxCoverSize = 500;
}  // namespace

TagCoverTab::TagCoverTab(const QList<QAction*> &actions, QWidget *parent)
    : QWidget(parent),
      label_cover_(new QLabel(this)),
      label_info_(new QLabel(this)),
      checkbox_embed_(new QCheckBox(tr("Embed in the files"), this)),
      checkbox_file_(new QCheckBox(tr("Save as cover file in the album folder"), this)) {

  QVBoxLayout *layout = new QVBoxLayout(this);

  label_cover_->setObjectName(u"label_cover_large"_s);
  label_cover_->setTextFormat(Qt::PlainText);
  label_cover_->setAlignment(Qt::AlignCenter);
  label_cover_->setFrameShape(QFrame::StyledPanel);
  label_cover_->setWordWrap(true);
  label_cover_->setMinimumSize(kMinCoverSize, kMinCoverSize);
  label_cover_->setAccessibleName(tr("Cover"));
  layout->addWidget(label_cover_, 0, Qt::AlignHCenter);

  label_info_->setObjectName(u"label_cover_details"_s);
  label_info_->setTextFormat(Qt::PlainText);
  label_info_->setWordWrap(true);
  label_info_->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
  label_info_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(label_info_);

  QLabel *label_targets = new QLabel(tr("A new cover is saved here:"), this);
  layout->addWidget(label_targets);
  checkbox_embed_->setObjectName(u"checkbox_cover_embed"_s);
  checkbox_file_->setObjectName(u"checkbox_cover_file"_s);
  checkbox_embed_->setChecked(true);
  layout->addWidget(checkbox_embed_);
  layout->addWidget(checkbox_file_);
  // A new cover is always saved somewhere.
  QObject::connect(checkbox_embed_, &QCheckBox::toggled, this, [this](const bool checked) { if (!checked) checkbox_file_->setChecked(true); });
  QObject::connect(checkbox_file_, &QCheckBox::toggled, this, [this](const bool checked) { if (!checked) checkbox_embed_->setChecked(true); });

  QGridLayout *buttons = new QGridLayout;
  int row = 0;
  int column = 0;
  for (QAction *action : actions) {
    if (!action) {
      if (column > 0) ++row;
      column = 0;
      buttons->setRowMinimumHeight(row++, 6);
      continue;
    }
    QToolButton *button = new QToolButton(this);
    button->setDefaultAction(action);
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    button->setFocusPolicy(Qt::StrongFocus);
    buttons->addWidget(button, row, column);
    if (++column == 2) {
      column = 0;
      ++row;
    }
  }
  layout->addLayout(buttons);
  layout->addStretch();

}

bool TagCoverTab::embed() const { return checkbox_embed_->isChecked(); }

bool TagCoverTab::cover_file() const { return checkbox_file_->isChecked(); }

void TagCoverTab::SetTargets(const bool embed, const bool cover_file) {

  checkbox_file_->setChecked(cover_file);
  checkbox_embed_->setChecked(embed || !cover_file);

}

void TagCoverTab::SetCover(const QImage &image, const QString &text, const QString &info) {

  image_ = image;
  label_info_->setText(info);
  // The cover can't be seen by a screen reader.
  label_cover_->setAccessibleDescription(text + u' ' + info);
  if (image_.isNull()) {
    label_cover_->setText(text);
    label_cover_->setFixedSize(kMinCoverSize, kMinCoverSize);
  }
  else {
    ScaleCover();
  }

}

void TagCoverTab::ScaleCover() {

  if (image_.isNull()) return;
  int size = width() - 40;
  if (parentWidget()) {
    // The buttons below the cover stay visible without scrolling when there is enough space.
    const int height = layout()->hasHeightForWidth() ? layout()->minimumHeightForWidth(width()) : layout()->minimumSize().height();
    size = std::min(size, parentWidget()->height() - (height - label_cover_->minimumHeight()));
  }
  size = std::clamp(size, kMinCoverSize, kMaxCoverSize);
  if (label_cover_->width() == size && label_cover_->height() == size && label_cover_->pixmap().cacheKey() != 0 && !label_cover_->pixmap().isNull() && label_cover_->property("image").toLongLong() == image_.cacheKey()) return;
  label_cover_->setFixedSize(size, size);
  label_cover_->setPixmap(QPixmap::fromImage(image_.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
  label_cover_->setProperty("image", image_.cacheKey());

}

bool TagCoverTab::event(QEvent *e) {

  // The visible part of the scroll area, its height can change without changing the size of the tab.
  if (e->type() == QEvent::ParentChange && parentWidget()) parentWidget()->installEventFilter(this);
  return QWidget::event(e);

}

bool TagCoverTab::eventFilter(QObject *o, QEvent *e) {

  if (o == parentWidget() && e->type() == QEvent::Resize) ScaleCover();
  return QWidget::eventFilter(o, e);

}

void TagCoverTab::resizeEvent(QResizeEvent *e) {

  QWidget::resizeEvent(e);
  ScaleCover();

}
