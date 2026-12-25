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

#include "gtest_include.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QPushButton>
#include <QString>
#include <QStringList>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWidget>

#include "settings/settingssearch.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=returning-void-expression

namespace {

TEST(SettingsSearchTest, PlainText) {

  EXPECT_EQ(SettingsSearch::PlainText(u"&Show tray icon"_s), u"Show tray icon"_s);
  EXPECT_EQ(SettingsSearch::PlainText(u"Fade&out"_s), u"Fadeout"_s);
  EXPECT_EQ(SettingsSearch::PlainText(u"Rock && Pop"_s), u"Rock & Pop"_s);
  EXPECT_EQ(SettingsSearch::PlainText(u"Rock & Pop"_s), u"Rock & Pop"_s);
  EXPECT_EQ(SettingsSearch::PlainText(u"<html><head/><body><p>Use <b>gapless</b> playback</p></body></html>"_s), u"Use gapless playback"_s);
  EXPECT_EQ(SettingsSearch::PlainText(u"Two\nlines"_s), u"Two lines"_s);

}

TEST(SettingsSearchTest, Matches) {

  EXPECT_TRUE(SettingsSearch::Matches(u"Show tray icon"_s, u"TRAY"_s));
  EXPECT_TRUE(SettingsSearch::Matches(u"Show tray icon"_s, u" icon  show "_s));
  EXPECT_FALSE(SettingsSearch::Matches(u"Show tray icon"_s, u"tray volume"_s));
  EXPECT_TRUE(SettingsSearch::Matches(u"Überblenden"_s, u"überbl"_s));
  EXPECT_FALSE(SettingsSearch::Matches(u"Show tray icon"_s, QString()));
  EXPECT_FALSE(SettingsSearch::Matches(u"Show tray icon"_s, u"  "_s));

}

TEST(SettingsSearchTest, Keywords) {

  const QStringList keywords = SettingsSearch::Keywords(u"album art,  cover  art, , artwork"_s);
  EXPECT_EQ(keywords, QStringList() << u"album art"_s << u"cover art"_s << u"artwork"_s);
  EXPECT_TRUE(SettingsSearch::Keywords(QString()).isEmpty());

  EXPECT_TRUE(SettingsSearch::MatchesAny(keywords, u"COVER"_s));
  EXPECT_TRUE(SettingsSearch::MatchesAny(keywords, u"art album"_s));
  // The words of the query have to be in the same search word.
  EXPECT_FALSE(SettingsSearch::MatchesAny(keywords, u"album cover"_s));
  EXPECT_FALSE(SettingsSearch::MatchesAny(keywords, u"lyrics"_s));
  EXPECT_FALSE(SettingsSearch::MatchesAny(keywords, QString()));

}

TEST(SettingsSearchTest, FindsTheTextsOfThePage) {

  QWidget page;
  QVBoxLayout *layout = new QVBoxLayout(&page);
  QGroupBox *groupbox = new QGroupBox(u"Playback group"_s, &page);
  layout->addWidget(groupbox);
  QVBoxLayout *groupbox_layout = new QVBoxLayout(groupbox);
  QLabel *label = new QLabel(u"Buffer &duration"_s, groupbox);
  QCheckBox *checkbox = new QCheckBox(u"&Fade out"_s, groupbox);
  checkbox->setToolTip(u"Lowers the volume slowly"_s);
  QPushButton *button = new QPushButton(u"De&faults"_s, groupbox);
  QComboBox *combobox = new QComboBox(groupbox);
  combobox->addItems(QStringList() << u"Lossless"_s << u"Compressed"_s);
  groupbox_layout->addWidget(label);
  groupbox_layout->addWidget(checkbox);
  groupbox_layout->addWidget(button);
  groupbox_layout->addWidget(combobox);

  const QList<SettingsSearch::Entry> entries = SettingsSearch::Index(&page);
  EXPECT_EQ(SettingsSearch::Find(entries, &page, u"playback"_s), QList<QWidget*>() << groupbox);
  EXPECT_EQ(SettingsSearch::Find(entries, &page, u"buffer duration"_s), QList<QWidget*>() << label);
  EXPECT_EQ(SettingsSearch::Find(entries, &page, u"FADE"_s), QList<QWidget*>() << checkbox);
  EXPECT_EQ(SettingsSearch::Find(entries, &page, u"slowly"_s), QList<QWidget*>() << checkbox);
  EXPECT_EQ(SettingsSearch::Find(entries, &page, u"defaults"_s), QList<QWidget*>() << button);
  EXPECT_EQ(SettingsSearch::Find(entries, &page, u"compressed"_s), QList<QWidget*>() << combobox);
  EXPECT_TRUE(SettingsSearch::Find(entries, &page, u"missing"_s).isEmpty());
  EXPECT_TRUE(SettingsSearch::Find(entries, &page, QString()).isEmpty());

  // Hidden settings and settings in a hidden group can't be reached.
  checkbox->hide();
  EXPECT_TRUE(SettingsSearch::Find(entries, &page, u"fade"_s).isEmpty());
  checkbox->show();
  groupbox->hide();
  EXPECT_TRUE(SettingsSearch::Find(entries, &page, u"fade"_s).isEmpty());

  // A widget which was deleted is not found anymore.
  groupbox->show();
  delete button;
  EXPECT_TRUE(SettingsSearch::Find(entries, &page, u"defaults"_s).isEmpty());

}

TEST(SettingsSearchTest, ValuesAreNotSearched) {

  QWidget page;
  QLineEdit *password = new QLineEdit(u"secret1"_s, &page);
  password->setEchoMode(QLineEdit::Password);
  QComboBox *servers = new QComboBox(&page);
  servers->setEditable(true);
  QLabel *account = new QLabel(&page);
  QDialog *dialog = new QDialog(&page);
  new QLabel(u"secret5"_s, dialog);

  const QList<SettingsSearch::Entry> entries = SettingsSearch::Index(&page);

  // Loading the settings sets the values after the texts were collected.
  password->setText(u"secret2"_s);
  servers->addItem(u"secret3"_s);
  servers->setEditText(u"secret4"_s);
  account->setText(u"Signed in as secret6"_s);

  EXPECT_TRUE(SettingsSearch::Find(entries, &page, u"secret"_s).isEmpty());
  // Also when it was collected with a value, the text of input fields is not read.
  EXPECT_TRUE(SettingsSearch::Find(SettingsSearch::Index(&page), &page, u"secret2"_s).isEmpty());
  EXPECT_TRUE(SettingsSearch::Find(SettingsSearch::Index(&page), &page, u"secret4"_s).isEmpty());

}

TEST(SettingsSearchTest, OtherTabsAreReachable) {

  QWidget page;
  QVBoxLayout *layout = new QVBoxLayout(&page);
  QTabWidget *tab_widget = new QTabWidget(&page);
  layout->addWidget(tab_widget);
  QWidget *tab1 = new QWidget;
  QWidget *tab2 = new QWidget;
  new QLabel(u"First setting"_s, tab1);
  QLabel *label2 = new QLabel(u"Second setting"_s, tab2);
  tab_widget->addTab(tab1, u"FLAC"_s);
  tab_widget->addTab(tab2, u"&Opus"_s);
  page.show();

  const QList<SettingsSearch::Entry> entries = SettingsSearch::Index(&page);
  EXPECT_EQ(SettingsSearch::Find(entries, &page, u"second"_s), QList<QWidget*>() << label2);
  EXPECT_EQ(SettingsSearch::Find(entries, &page, u"opus"_s), QList<QWidget*>() << tab2);

  EXPECT_FALSE(label2->isVisible());
  SettingsSearch::ShowTabs(label2, &page);
  EXPECT_EQ(tab_widget->currentWidget(), tab2);
  EXPECT_TRUE(label2->isVisible());

  tab_widget->setTabVisible(1, false);
  EXPECT_TRUE(SettingsSearch::Find(entries, &page, u"second"_s).isEmpty());

}

}  // namespace
