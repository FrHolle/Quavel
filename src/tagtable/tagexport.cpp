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

#include "tagexport.h"

#include <QStringList>
#include <QDateTime>
#include <QLocale>
#include <QFileInfo>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "core/settings.h"
#include "tagformatparser.h"
#include "tagconverterdialog.h"

#include "tagtablemodel.h"

using namespace Qt::Literals::StringLiterals;

namespace TagExport {

namespace {

QString CellValue(const TagTableModel *model, const int row, const int column) {
  return model->data(model->index(row, column), Qt::DisplayRole).toString();
}

QString HeaderValue(const TagTableModel *model, const int column) {
  return model->headerData(column, Qt::Horizontal, Qt::DisplayRole).toString();
}

}  // namespace

QString CsvValue(const QString &value, const QChar separator) {

  // A spreadsheet runs a value starting with =, +, -, @, a tab or a carriage return as a formula, like =HYPERLINK(...) in a tag of a downloaded file.
  // An apostrophe in front makes the spreadsheet show it as text.
  if (!value.isEmpty() && (value.front() == u'=' || value.front() == u'+' || value.front() == u'-' || value.front() == u'@' || value.front() == u'\t' || value.front() == u'\r')) {
    QString quoted = u'\'' + value;
    quoted.replace(u'"', u"\"\""_s);
    return u'"' + quoted + u'"';
  }

  if (value.contains(separator) || value.contains(u'"') || value.contains(u'\n') || value.contains(u'\r')) {
    QString quoted = value;
    quoted.replace(u'"', u"\"\""_s);
    return u'"' + quoted + u'"';
  }
  return value;

}

QString ToCsv(const TagTableModel *model, const QList<int> &rows, const QList<int> &columns, const QChar separator) {

  QString csv;
  QStringList header;
  for (const int column : columns) header << CsvValue(HeaderValue(model, column), separator);
  csv += header.join(separator) + u"\r\n"_s;

  for (const int row : rows) {
    QStringList values;
    for (const int column : columns) values << CsvValue(CellValue(model, row, column), separator);
    csv += values.join(separator) + u"\r\n"_s;
  }

  return csv;

}

QString ToHtml(const TagTableModel *model, const QList<int> &rows, const QList<int> &columns, const QString &title) {

  QString html;
  html += u"<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n"_s;
  html += u"<title>"_s + title.toHtmlEscaped() + u"</title>\n"_s;
  html += u"<style>\n"
          "body { font-family: sans-serif; margin: 2em; color: #222; }\n"
          "h1 { font-size: 1.4em; }\n"
          "p.info { color: #666; }\n"
          "table { border-collapse: collapse; font-size: 0.9em; }\n"
          "th, td { border: 1px solid #ccc; padding: 4px 8px; text-align: left; vertical-align: top; }\n"
          "th { background: #f0f0f0; position: sticky; top: 0; }\n"
          "tr:nth-child(even) td { background: #fafafa; }\n"
          "</style>\n</head>\n<body>\n"_s;
  html += u"<h1>"_s + title.toHtmlEscaped() + u"</h1>\n"_s;
  html += u"<p class=\"info\">"_s + QString::number(rows.count()) + u" &middot; "_s + QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat).toHtmlEscaped() + u"</p>\n"_s;
  html += u"<table>\n<thead>\n<tr>"_s;
  for (const int column : columns) html += u"<th>"_s + HeaderValue(model, column).toHtmlEscaped() + u"</th>"_s;
  html += u"</tr>\n</thead>\n<tbody>\n"_s;
  for (const int row : rows) {
    html += u"<tr>"_s;
    for (const int column : columns) html += u"<td>"_s + CellValue(model, row, column).toHtmlEscaped() + u"</td>"_s;
    html += u"</tr>\n"_s;
  }
  html += u"</tbody>\n</table>\n</body>\n</html>\n"_s;

  return html;

}

QString EscapeValue(const QString &value, const Escape escape) {

  switch (escape) {
    case Escape::None:
      return value;
    case Escape::Html:
      return value.toHtmlEscaped();
    case Escape::Csv:{
      // Quoted for any of the usual separators, so the template can use any of them.
      QString csv_value = CsvValue(value, u',');
      if (!csv_value.startsWith(u'"') && (value.contains(u';') || value.contains(u'\t'))) csv_value = u'"' + csv_value + u'"';
      return csv_value;
    }
    case Escape::Json:{
      QString json;
      json.reserve(value.size());
      for (const QChar c : value) {
        switch (c.unicode()) {
          case '"': json += u"\\\""_s; break;
          case '\\': json += u"\\\\"_s; break;
          case '\n': json += u"\\n"_s; break;
          case '\r': json += u"\\r"_s; break;
          case '\t': json += u"\\t"_s; break;
          default:
            if (c.unicode() < 0x20 || c.unicode() == 0x2028 || c.unicode() == 0x2029) {
              json += u"\\u%1"_s.arg(static_cast<uint>(c.unicode()), 4, 16, QLatin1Char('0'));
            }
            else {
              json += c;
            }
        }
      }
      return json;
    }
  }
  return value;

}

QString ToTemplate(const TagTableModel *model, const QList<int> &rows, const Template &export_template, const QString &title) {

  const QString &text = export_template.text;
  QString header;
  QString row_text = text;
  QString footer;
  const qsizetype loop = text.indexOf("$loop()"_L1, 0, Qt::CaseInsensitive);
  if (loop != -1) {
    header = text.left(loop);
    const qsizetype row_start = loop + 7;
    const qsizetype loopend = text.indexOf("$loopend()"_L1, row_start, Qt::CaseInsensitive);
    if (loopend == -1) {
      row_text = text.mid(row_start);
    }
    else {
      row_text = text.mid(row_start, loopend - row_start);
      footer = text.mid(loopend + 10);
    }
  }

  const QString total = QString::number(rows.count());
  const QString date = QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat);
  const auto common_value = [&](const QString &field) -> std::optional<QString> {
    if (field == "_total"_L1) return total;
    if (field == "_date"_L1) return EscapeValue(date, export_template.escape);
    if (field == "_title"_L1) return EscapeValue(title, export_template.escape);
    return std::nullopt;
  };

  QString result = TagFormatParser::Format(header, common_value);
  for (qsizetype i = 0; i < rows.count(); ++i) {
    const int row = rows.at(i);
    const QString filepath = model->entry(row).current.url().toLocalFile();
    result += TagFormatParser::Format(row_text, [&](const QString &field) -> std::optional<QString> {
      if (field == "_counter"_L1) return QString::number(i + 1);
      std::optional<QString> value;
      if (field == "_path"_L1) value = filepath;
      else if (field == "_directory"_L1) value = QFileInfo(filepath).path();
      else if (field == "_filename"_L1) value = QFileInfo(filepath).fileName();
      else value = TagConverterDialog::FormatValue(model, row, field);
      if (value.has_value()) return EscapeValue(value.value(), export_template.escape);
      return common_value(field);
    });
  }
  result += TagFormatParser::Format(footer, common_value);

  return result;

}

namespace {

constexpr char kTemplatesSettingsGroup[] = "TagTableExport";
constexpr char kTemplatesKey[] = "templates";

QString EscapeName(const Escape escape) {
  switch (escape) {
    case Escape::None: return u"none"_s;
    case Escape::Html: return u"html"_s;
    case Escape::Csv: return u"csv"_s;
    case Escape::Json: return u"json"_s;
  }
  return u"none"_s;
}

Escape EscapeFromName(const QString &name) {
  if (name == "html"_L1) return Escape::Html;
  if (name == "csv"_L1) return Escape::Csv;
  if (name == "json"_L1) return Escape::Json;
  return Escape::None;
}

}  // namespace

QList<Template> DefaultTemplates() {

  QList<Template> templates;
  templates << Template{QCoreApplication::translate("TagExport", "Text list"), u"txt"_s, Escape::None, u"$loop()$num(%track%,2). %artist% - %title% (%length%)\n$loopend()"_s};
  templates << Template{QCoreApplication::translate("TagExport", "HTML list"), u"html"_s, Escape::Html,
                        u"<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n<title>%_title%</title>\n</head>\n<body>\n<h1>%_title%</h1>\n<ol>\n"
                        "$loop()<li>%artist% - %title%$if(%album%, <i>(%album%)</i>)</li>\n$loopend()"
                        "</ol>\n<p>%_total% &middot; %_date%</p>\n</body>\n</html>\n"_s};
  templates << Template{QCoreApplication::translate("TagExport", "JSON"), u"json"_s, Escape::Json,
                        u"[\n$loop()  {\"artist\": \"%artist%\", \"title\": \"%title%\", \"album\": \"%album%\", \"track\": \"%track%\", \"year\": \"%year%\", \"path\": \"%_path%\"}$ifgreater(%_total%,%_counter%,',')\n$loopend()]\n"_s};
  return templates;

}

QList<Template> LoadTemplates() {

  Settings s;
  s.beginGroup(QLatin1String(kTemplatesSettingsGroup));
  const QByteArray json = s.value(QLatin1String(kTemplatesKey)).toByteArray();
  s.endGroup();
  if (json.isEmpty()) return DefaultTemplates();

  QList<Template> templates;
  const QJsonArray array = QJsonDocument::fromJson(json).array();
  for (const QJsonValue &json_value : array) {
    const QJsonObject object = json_value.toObject();
    Template export_template;
    export_template.name = object.value("name"_L1).toString();
    export_template.extension = object.value("extension"_L1).toString();
    export_template.escape = EscapeFromName(object.value("escape"_L1).toString());
    export_template.text = object.value("text"_L1).toString();
    if (export_template.name.isEmpty()) continue;
    templates << export_template;
  }
  return templates;

}

void SaveTemplates(const QList<Template> &templates) {

  QJsonArray array;
  for (const Template &export_template : templates) {
    QJsonObject object;
    object.insert("name"_L1, export_template.name);
    object.insert("extension"_L1, export_template.extension);
    object.insert("escape"_L1, EscapeName(export_template.escape));
    object.insert("text"_L1, export_template.text);
    array.append(object);
  }
  Settings s;
  s.beginGroup(QLatin1String(kTemplatesSettingsGroup));
  s.setValue(QLatin1String(kTemplatesKey), QJsonDocument(array).toJson(QJsonDocument::Compact));
  s.endGroup();

}

}  // namespace TagExport
