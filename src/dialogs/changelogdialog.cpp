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

#include "changelogdialog.h"

#include <QDialogButtonBox>
#include <QFile>
#include <QKeySequence>
#include <QPushButton>
#include <QStringList>
#include <QTextBrowser>
#include <QVBoxLayout>

#include "core/logging.h"

using namespace Qt::Literals::StringLiterals;

ChangelogDialog::ChangelogDialog(QWidget *parent) : QDialog(parent) {

  setWindowTitle(tr("Changelog"));
  resize(760, 640);

  QTextBrowser *text = new QTextBrowser(this);
  text->setAccessibleName(tr("Changelog"));
  // There are no links, and nothing is loaded.
  text->setOpenLinks(false);

  QFile file(u":/Changelog"_s);
  if (file.open(QIODevice::ReadOnly)) {
    text->setHtml(ToHtml(QString::fromUtf8(file.readAll())));
  }
  else {
    qLog(Error) << "Could not open the changelog:" << file.errorString();
  }

  QDialogButtonBox *button_box = new QDialogButtonBox(QDialogButtonBox::Close, this);
  button_box->button(QDialogButtonBox::Close)->setShortcut(QKeySequence::Close);
  QObject::connect(button_box, &QDialogButtonBox::rejected, this, &ChangelogDialog::reject);

  QVBoxLayout *layout = new QVBoxLayout(this);
  layout->addWidget(text, 1);
  layout->addWidget(button_box);

}

QString ChangelogDialog::ToHtml(const QString &changelog) {

  QString html;
  QString change;
  bool in_list = false;

  const auto finish_change = [&html, &change]() {
    if (!change.isEmpty()) html += "<li>"_L1 + change.toHtmlEscaped() + "</li>"_L1;
    change.clear();
  };
  const auto finish_list = [&html, &in_list, &finish_change]() {
    finish_change();
    if (in_list) html += "</ul>"_L1;
    in_list = false;
  };

  const QStringList lines = changelog.split(u'\n');
  // The first lines are the title of the file.
  bool in_versions = false;
  // Old versions have no colon after the date.
  const auto is_version = [](const QString &line) {
    const QString text = line.trimmed();
    return !line.startsWith(u' ') && !line.startsWith(u'\t') && (text.endsWith(u':') || text.endsWith(u')'));
  };

  for (qsizetype i = 0; i < lines.count(); ++i) {
    const QString &line = lines[i];
    const QString text = line.trimmed();
    const bool indented = line.startsWith(u' ') || line.startsWith(u'\t');
    const bool version = is_version(line);
    // A line right above a version is its headline.
    if (!indented && !version && !text.isEmpty() && i + 1 < lines.count() && is_version(lines[i + 1])) {
      finish_list();
      html += "<h2>"_L1 + text.toHtmlEscaped() + "</h2>"_L1;
      continue;
    }
    if (version) in_versions = true;
    if (!in_versions || text.isEmpty()) continue;

    if (version) {
      finish_list();
      html += "<h3>"_L1 + (text.endsWith(u':') ? text.chopped(1) : text).toHtmlEscaped() + "</h3>"_L1;
    }
    else if (text.startsWith("* "_L1)) {
      finish_change();
      if (!in_list) html += "<ul>"_L1;
      in_list = true;
      change = text.mid(2).trimmed();
    }
    else if (!change.isEmpty() && line.startsWith("     "_L1)) {
      // The change continues in this line.
      change += u' ' + text;
    }
    else {
      finish_list();
      const bool heading = indented && text.endsWith(u':');
      html += heading ? "<p><b>"_L1 + text.chopped(1).toHtmlEscaped() + "</b></p>"_L1 : "<p>"_L1 + text.toHtmlEscaped() + "</p>"_L1;
    }
  }
  finish_list();

  return html;

}
