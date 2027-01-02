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

#include "settingssearch.h"

#include <QAbstractButton>
#include <QColor>
#include <QComboBox>
#include <QFontComboBox>
#include <QGroupBox>
#include <QLabel>
#include <QPainter>
#include <QPaintEvent>
#include <QPalette>
#include <QRegularExpression>
#include <QTabWidget>
#include <QTextDocument>
#include <QTextDocumentFragment>

using namespace Qt::Literals::StringLiterals;

namespace {

// Returns the tab widget when the widget is the page of a tab.
QTabWidget *TabWidgetOfPage(const QWidget *widget) {

  // The pages are in a stacked widget inside of the tab widget.
  QWidget *stack = widget->parentWidget();
  QTabWidget *tab_widget = stack ? qobject_cast<QTabWidget*>(stack->parentWidget()) : nullptr;
  return tab_widget && tab_widget->indexOf(widget) != -1 ? tab_widget : nullptr;

}

bool IsReachable(const QWidget *widget, const QWidget *page) {

  for (const QWidget *w = widget; w && w != page; w = w->parentWidget()) {
    if (const QTabWidget *tab_widget = TabWidgetOfPage(w)) {
      const int index = tab_widget->indexOf(w);
      if (!tab_widget->isTabVisible(index) || !tab_widget->isTabEnabled(index)) return false;
    }
    // Widgets are also hidden until they are shown for the first time, here only the ones which stay hidden count.
    else if (w->isHidden() && w->testAttribute(Qt::WA_WState_ExplicitShowHide)) {
      return false;
    }
  }
  return true;

}

// Returns whether the widget is part of a dialog or menu which only belongs to the page.
bool IsInOtherWindow(const QWidget *widget, const QWidget *page) {

  for (const QWidget *w = widget; w && w != page; w = w->parentWidget()) {
    if (w->isWindow()) return true;
  }
  return false;

}

}  // namespace

namespace SettingsSearch {

QString PlainText(const QString &text) {

  QString plain_text = Qt::mightBeRichText(text) ? QTextDocumentFragment::fromHtml(text).toPlainText() : text;
  // "&Save" is shown as "Save", "&&" as "&", the & in "A & B" is kept.
  static const QRegularExpression regex_mnemonic(u"&(&|(?=\\S))"_s);
  plain_text.replace(regex_mnemonic, u"\\1"_s);
  return plain_text.simplified();

}

bool Matches(const QString &text, const QString &query) {

  const QStringList words = query.simplified().split(u' ', Qt::SkipEmptyParts);
  if (words.isEmpty()) return false;
  for (const QString &word : words) {
    if (!text.contains(word, Qt::CaseInsensitive)) return false;
  }
  return true;

}

bool MatchesAny(const QStringList &texts, const QString &query) {

  for (const QString &text : texts) {
    if (Matches(text, query)) return true;
  }
  return false;

}

QStringList Keywords(const QString &text) {

  QStringList keywords;
  const QStringList parts = text.split(u',', Qt::SkipEmptyParts);
  for (const QString &part : parts) {
    const QString keyword = part.simplified();
    if (!keyword.isEmpty()) keywords << keyword;
  }
  return keywords;

}

QList<Entry> Index(QWidget *page) {

  QList<Entry> entries;
  const QList<QWidget*> widgets = page->findChildren<QWidget*>();
  for (QWidget *widget : widgets) {
    if (IsInOtherWindow(widget, page)) continue;

    QStringList texts;
    if (const QLabel *label = qobject_cast<QLabel*>(widget)) {
      texts << label->text();
    }
    else if (const QAbstractButton *button = qobject_cast<QAbstractButton*>(widget)) {
      texts << button->text();
    }
    else if (const QGroupBox *groupbox = qobject_cast<QGroupBox*>(widget)) {
      texts << groupbox->title();
    }
    else if (const QComboBox *combobox = qobject_cast<QComboBox*>(widget)) {
      // The fonts are the ones of the system, not a setting to look for.
      if (!qobject_cast<QFontComboBox*>(widget)) {
        for (int i = 0; i < combobox->count(); ++i) texts << combobox->itemText(i);
      }
    }
    if (const QTabWidget *tab_widget = TabWidgetOfPage(widget)) {
      texts << tab_widget->tabText(tab_widget->indexOf(widget));
    }
    texts << widget->toolTip();

    Entry entry;
    entry.widget = widget;
    for (const QString &text : std::as_const(texts)) {
      const QString plain_text = PlainText(text);
      if (!plain_text.isEmpty()) entry.texts << plain_text;
    }
    if (!entry.texts.isEmpty()) entries << entry;
  }
  return entries;

}

QList<QWidget*> Find(const QList<Entry> &entries, const QWidget *page, const QString &query) {

  QList<QWidget*> widgets;
  for (const Entry &entry : entries) {
    if (!entry.widget || !IsReachable(entry.widget, page)) continue;
    if (MatchesAny(entry.texts, query)) widgets << entry.widget;
  }
  return widgets;

}

void ShowTabs(QWidget *widget, const QWidget *page) {

  for (QWidget *w = widget; w && w != page; w = w->parentWidget()) {
    if (QTabWidget *tab_widget = TabWidgetOfPage(w)) tab_widget->setCurrentWidget(w);
  }

}

}  // namespace SettingsSearch

SettingsSearchHighlight::SettingsSearchHighlight(QWidget *parent) : QFocusFrame(parent) {
  // Otherwise it's shown with the dialog, before there is a widget to highlight.
  hide();
}

void SettingsSearchHighlight::paintEvent(QPaintEvent *e) {

  Q_UNUSED(e)

  QColor color = palette().color(QPalette::Highlight);
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  color.setAlpha(180);
  p.setPen(color);
  color.setAlpha(45);
  p.setBrush(color);
  p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);

}
