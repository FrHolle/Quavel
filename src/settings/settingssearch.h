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

#ifndef SETTINGSSEARCH_H
#define SETTINGSSEARCH_H

#include <QFocusFrame>
#include <QList>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QWidget>

class QPaintEvent;

// Finds the widgets of a settings page by their texts.
namespace SettingsSearch {

// A widget with the texts it can be found by.
struct Entry {
  QPointer<QWidget> widget;
  QStringList texts;
};

// The text as it is shown: without the & of the mnemonic and without HTML tags.
QString PlainText(const QString &text);

// Returns whether the text has all words of the query, in any order and case. An empty query matches nothing.
bool Matches(const QString &text, const QString &query);

// Returns whether one of the texts matches the query.
bool MatchesAny(const QStringList &texts, const QString &query);

// The search words of a page from a text where they are separated by commas.
QStringList Keywords(const QString &text);

// The labels, buttons, groups, tabs, tooltips and the entries of the selection lists of a page.
// Must be called before the settings are loaded, so names, addresses and other values of the user are never part of it. The text of input fields is not read at all.
QList<Entry> Index(QWidget *page);

// The matching widgets which can be reached on the page, a widget in another tab is reachable, a hidden one is not.
QList<QWidget*> Find(const QList<Entry> &entries, const QWidget *page, const QString &query);

// Selects the tabs the widget is in.
void ShowTabs(QWidget *widget, const QWidget *page);

}  // namespace SettingsSearch

// Marks the found widget with a light frame which follows the widget.
class SettingsSearchHighlight : public QFocusFrame {
  Q_OBJECT

 public:
  explicit SettingsSearchHighlight(QWidget *parent = nullptr);

 protected:
  void paintEvent(QPaintEvent *e) override;
};

#endif  // SETTINGSSEARCH_H
