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

#include <QFile>
#include <QRegularExpression>
#include <QString>
#include <QTextBrowser>

#include "dialogs/changelogdialog.h"

using namespace Qt::Literals::StringLiterals;

namespace {

TEST(ChangelogDialogTest, ToHtml) {

  const QString changelog = u"Strawberry Music Player\n=======\nChangelog\n\nQuavel 2.0.0 (unreleased):\n\n  Bugfixes:\n    * First <b>change</b>\n      continued & more\n    * Second change\n\nVersion 1.0.0:\n\n  Some text.\n\nVersion 0.9.0 (2021.01.01)\n\n    * Old change\n"_s;
  EXPECT_EQ(u"<h3>Quavel 2.0.0 (unreleased)</h3><p><b>Bugfixes</b></p><ul><li>First &lt;b&gt;change&lt;/b&gt; continued &amp; more</li><li>Second change</li></ul><h3>Version 1.0.0</h3><p>Some text.</p><h3>Version 0.9.0 (2021.01.01)</h3><ul><li>Old change</li></ul>"_s, ChangelogDialog::ToHtml(changelog));
  EXPECT_TRUE(ChangelogDialog::ToHtml(QString()).isEmpty());

  const QString headlines = u"Changelog\n\nFirst headline\nQuavel 2.0.0 (unreleased):\n\n  Added:\n    * New\n\nSecond headline\nQuavel 1.0.0:\n\n    * Old\n"_s;
  EXPECT_EQ(u"<h2>First headline</h2><h3>Quavel 2.0.0 (unreleased)</h3><p><b>Added</b></p><ul><li>New</li></ul><h2>Second headline</h2><h3>Quavel 1.0.0</h3><ul><li>Old</li></ul>"_s, ChangelogDialog::ToHtml(headlines));

}

// The file is part of the program, and every change in it is shown.
TEST(ChangelogDialogTest, ShowsChangelog) {

  QFile file(u":/Changelog"_s);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  const QString changelog = QString::fromUtf8(file.readAll());
  static const QRegularExpression regex_change(u"^ *\\* "_s, QRegularExpression::MultilineOption);
  EXPECT_EQ(changelog.count(regex_change), ChangelogDialog::ToHtml(changelog).count(u"<li>"_s));

  ChangelogDialog dialog;
  const QTextBrowser *text = dialog.findChild<QTextBrowser*>();
  ASSERT_TRUE(text);
  EXPECT_TRUE(text->toPlainText().contains("Quavel "_L1));
  EXPECT_TRUE(text->isReadOnly());

}

}  // namespace
