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

#include "tagactions.h"

#include <QCoreApplication>
#include <QHash>
#include <QRegularExpression>
#include <QJsonDocument>

#include "core/settings.h"
#include "tagformatparser.h"
#include "tagconverterdialog.h"

using namespace Qt::Literals::StringLiterals;

namespace TagActions {

namespace {

constexpr char kSettingsGroup[] = "TagTableActions";

bool IsWordSeparator(const QChar c) {
  return c.isSpace() || c == u'-' || c == u'(' || c == u'[' || c == u'{' || c == u'/' || c == u'.' || c == u'"' || c == u'_' || c == u'&' || c == u'+';
}

}  // namespace

QStringList TextFields() {

  return QStringList() << u"title"_s << u"artist"_s << u"album"_s << u"albumartist"_s << u"genre"_s << u"composer"_s << u"performer"_s << u"grouping"_s << u"comment"_s;

}

QString TypeName(const Type type) {

  switch (type) {
    case Type::Replace: return QCoreApplication::translate("TagActions", "Replace");
    case Type::ReplaceRegex: return QCoreApplication::translate("TagActions", "Replace with regular expression");
    case Type::Case: return QCoreApplication::translate("TagActions", "Case conversion");
    case Type::Format: return QCoreApplication::translate("TagActions", "Format value");
    case Type::Clear: return QCoreApplication::translate("TagActions", "Remove field");
    case Type::Whitespace: return QCoreApplication::translate("TagActions", "Remove extra whitespace");
  }
  return QString();

}

QString CaseModeName(const CaseMode mode) {

  switch (mode) {
    case CaseMode::Lower: return QCoreApplication::translate("TagActions", "lower case");
    case CaseMode::Upper: return QCoreApplication::translate("TagActions", "UPPER CASE");
    case CaseMode::FirstLetter: return QCoreApplication::translate("TagActions", "First letter upper case");
    case CaseMode::Sentence: return QCoreApplication::translate("TagActions", "Sentence case");
    case CaseMode::Title: return QCoreApplication::translate("TagActions", "Title Case (Each Word)");
  }
  return QString();

}

QJsonObject Action::ToJson() const {

  QJsonObject object;
  object.insert("type"_L1, static_cast<int>(type));
  object.insert("field"_L1, field);
  object.insert("search"_L1, search);
  object.insert("replace"_L1, replace);
  object.insert("case_sensitive"_L1, case_sensitive);
  object.insert("case_mode"_L1, static_cast<int>(case_mode));
  object.insert("format"_L1, format);
  return object;

}

Action Action::FromJson(const QJsonObject &object) {

  Action action;
  action.type = static_cast<Type>(std::clamp(object.value("type"_L1).toInt(), 0, static_cast<int>(Type::Whitespace)));
  action.field = object.value("field"_L1).toString();
  action.search = object.value("search"_L1).toString();
  action.replace = object.value("replace"_L1).toString();
  action.case_sensitive = object.value("case_sensitive"_L1).toBool();
  action.case_mode = static_cast<CaseMode>(std::clamp(object.value("case_mode"_L1).toInt(static_cast<int>(CaseMode::Title)), 0, static_cast<int>(CaseMode::Title)));
  action.format = object.value("format"_L1).toString();
  return action;

}

QString Action::Description() const {

  const QString field_name = field.isEmpty() ? QCoreApplication::translate("TagActions", "all fields") : TagTableModel::FieldTitle(field);
  switch (type) {
    case Type::Replace:
      return QCoreApplication::translate("TagActions", "Replace \"%1\" with \"%2\" in %3").arg(search, replace, field_name);
    case Type::ReplaceRegex:
      return QCoreApplication::translate("TagActions", "Replace regular expression \"%1\" with \"%2\" in %3").arg(search, replace, field_name);
    case Type::Case:
      return QCoreApplication::translate("TagActions", "%1: %2").arg(field_name, CaseModeName(case_mode));
    case Type::Format:
      return QCoreApplication::translate("TagActions", "Format %1 as \"%2\"").arg(field_name, format);
    case Type::Clear:
      return QCoreApplication::translate("TagActions", "Remove %1").arg(field_name);
    case Type::Whitespace:
      return QCoreApplication::translate("TagActions", "Remove extra whitespace in %1").arg(field_name);
  }
  return QString();

}

QJsonObject Group::ToJson() const {

  QJsonArray array;
  for (const Action &action : actions) array.append(action.ToJson());
  QJsonObject object;
  object.insert("name"_L1, name);
  object.insert("actions"_L1, array);
  return object;

}

Group Group::FromJson(const QJsonObject &object) {

  Group group;
  group.name = object.value("name"_L1).toString();
  const QJsonArray array = object.value("actions"_L1).toArray();
  for (const QJsonValue &value : array) group.actions << Action::FromJson(value.toObject());
  return group;

}

QString ChangeCase(const QString &value, const CaseMode mode) {

  switch (mode) {
    case CaseMode::Lower:
      return value.toLower();
    case CaseMode::Upper:
      return value.toUpper();
    case CaseMode::FirstLetter:{
      QString result = value;
      for (qsizetype i = 0; i < result.length(); ++i) {
        if (result.at(i).isLetter()) {
          result[i] = result.at(i).toUpper();
          break;
        }
      }
      return result;
    }
    case CaseMode::Sentence:
      return ChangeCase(value.toLower(), CaseMode::FirstLetter);
    case CaseMode::Title:{
      QString result = value.toLower();
      bool word_start = true;
      for (qsizetype i = 0; i < result.length(); ++i) {
        const QChar c = result.at(i);
        // An apostrophe inside a word doesn't start a new word, like "don't".
        if (word_start && c.isLetter()) {
          result[i] = c.toUpper();
          word_start = false;
        }
        else if (IsWordSeparator(c)) {
          word_start = true;
        }
        else if (c.isLetterOrNumber()) {
          word_start = false;
        }
      }
      return result;
    }
  }
  return value;

}

QString CleanWhitespace(const QString &value) {
  return value.simplified();
}

QList<TagTableModel::Change> Apply(const QList<Action> &actions, const TagTableModel *model, const QList<int> &rows) {

  QList<TagTableModel::Change> changes;

  for (const int row : rows) {
    // The current values of the row with the changes of the actions so far.
    QHash<QString, QString> values;
    const auto value = [&values, model, row](const QString &field) -> QString {
      return values.contains(field) ? values.value(field) : model->Value(row, field);
    };

    for (const Action &action : actions) {
      const QStringList fields = action.field.isEmpty() ? TextFields() : QStringList() << action.field;
      for (const QString &field : fields) {
        if (!TagTableModel::EditableFields().contains(field)) continue;
        const QString old_value = value(field);
        QString new_value = old_value;
        switch (action.type) {
          case Type::Replace:
            if (action.search.isEmpty()) break;
            new_value.replace(action.search, action.replace, action.case_sensitive ? Qt::CaseSensitive : Qt::CaseInsensitive);
            break;
          case Type::ReplaceRegex:{
            if (action.search.isEmpty()) break;
            const QRegularExpression regex(action.search, action.case_sensitive ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption);
            if (!regex.isValid()) break;
            // $1 like in Mp3tag is the same as \1 for QString::replace(), which has no escape for the backslash, so it's converted by hand.
            QString replacement;
            for (qsizetype i = 0; i < action.replace.length(); ++i) {
              const QChar c = action.replace.at(i);
              if (c == u'$' && i + 1 < action.replace.length() && action.replace.at(i + 1).isDigit()) {
                replacement += u'\\';
              }
              else {
                replacement += c;
              }
            }
            new_value.replace(regex, replacement);
            break;
          }
          case Type::Case:
            new_value = ChangeCase(old_value, action.case_mode);
            break;
          case Type::Format:
            if (action.field.isEmpty()) break;
            new_value = TagFormatParser::Format(action.format, [model, row, &value](const QString &format_field) -> std::optional<QString> {
              if (TagTableModel::EditableFields().contains(format_field)) return value(format_field);
              return TagConverterDialog::FormatValue(model, row, format_field);
            });
            break;
          case Type::Clear:
            if (action.field.isEmpty()) break;
            new_value.clear();
            break;
          case Type::Whitespace:
            new_value = CleanWhitespace(old_value);
            break;
        }
        // A file name can't be empty.
        if (field == "filename"_L1 && new_value.trimmed().isEmpty()) continue;
        if (field == "filename"_L1) new_value = TagFormatParser::SanitizeFilename(new_value, TagFormatParser::LoadFilenameCharacters());
        values.insert(field, new_value);
      }
    }

    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
      if (it.value() != model->Value(row, it.key())) {
        changes << TagTableModel::Change{row, it.key(), it.value()};
      }
    }
  }

  return changes;

}

QList<Group> DefaultGroups() {

  QList<Group> groups;

  Group feat;
  feat.name = QCoreApplication::translate("TagActions", "Artist: \"feat.\" for featuring");
  Action action;
  action.type = Type::ReplaceRegex;
  action.field = u"artist"_s;
  action.search = u"\\s+(featuring|feat|ft)\\.?\\s+"_s;
  action.replace = u" feat. "_s;
  feat.actions << action;
  action.field = u"title"_s;
  feat.actions << action;
  groups << feat;

  Group clean;
  clean.name = QCoreApplication::translate("TagActions", "Clean up: whitespace and title case");
  Action whitespace;
  whitespace.type = Type::Whitespace;
  clean.actions << whitespace;
  Action title_case;
  title_case.type = Type::Case;
  title_case.case_mode = CaseMode::Title;
  title_case.field = u"title"_s;
  clean.actions << title_case;
  title_case.field = u"album"_s;
  clean.actions << title_case;
  groups << clean;

  Group underscores;
  underscores.name = QCoreApplication::translate("TagActions", "Underscores to spaces");
  Action replace;
  replace.type = Type::Replace;
  replace.search = u"_"_s;
  replace.replace = u" "_s;
  underscores.actions << replace;
  groups << underscores;

  return groups;

}

QList<Group> LoadGroups() {

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  const bool initialized = s.contains("groups");
  const QByteArray data = s.value("groups").toByteArray();
  s.endGroup();

  if (!initialized) return DefaultGroups();

  QList<Group> groups;
  const QJsonArray array = QJsonDocument::fromJson(data).array();
  for (const QJsonValue &value : array) groups << Group::FromJson(value.toObject());
  return groups;

}

void SaveGroups(const QList<Group> &groups) {

  QJsonArray array;
  for (const Group &group : groups) array.append(group.ToJson());
  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  s.setValue("groups", QJsonDocument(array).toJson(QJsonDocument::Compact));
  s.endGroup();

}

}  // namespace TagActions
