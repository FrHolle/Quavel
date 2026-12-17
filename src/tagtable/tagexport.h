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

#ifndef TAGEXPORT_H
#define TAGEXPORT_H

#include <QList>
#include <QString>
#include <QChar>

class TagTableModel;

// Exports the rows of the tag table with the given columns as CSV or HTML, like the export of Mp3tag.
namespace TagExport {

// Quotes a CSV value when it contains the separator, a quote or a line break.
QString CsvValue(const QString &value, const QChar separator);
QString ToCsv(const TagTableModel *model, const QList<int> &rows, const QList<int> &columns, const QChar separator);
QString ToHtml(const TagTableModel *model, const QList<int> &rows, const QList<int> &columns, const QString &title);

// How the values of the tags are written in a template, the text of the template itself is never changed.
enum class Escape {
  None,
  // For HTML and XML, like "&amp;" for "&".
  Html,
  // A CSV field, quoted when it has a comma, semicolon, tab, quote or line break, and protected against formulas.
  Csv,
  // The text of a JSON string without the quotes around it, like "\"" for a quote.
  Json,
};

// An export template like in Mp3tag: the text before $loop() is written once at the start, the text between $loop() and $loopend() once for each file,
// the text after $loopend() once at the end. Without $loop() the whole text is written for each file.
// The text has the placeholders and functions of the converters, and %_counter% (1, 2, ...), %_path% (the full path), %_directory%, %_filename% (with extension),
// in the whole template %_total% (the number of files), %_date% and %_title%.
struct Template {
  QString name;
  // The extension of the file, without dot, like "txt".
  QString extension;
  Escape escape = Escape::None;
  QString text;
};

QString EscapeValue(const QString &value, const Escape escape);
QString ToTemplate(const TagTableModel *model, const QList<int> &rows, const Template &export_template, const QString &title);

// The templates which are offered when none were saved yet.
QList<Template> DefaultTemplates();
QList<Template> LoadTemplates();
void SaveTemplates(const QList<Template> &templates);

}  // namespace TagExport

#endif  // TAGEXPORT_H
