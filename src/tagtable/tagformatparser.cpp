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

#include "tagformatparser.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QRegularExpressionMatch>

#include "core/settings.h"

using namespace Qt::Literals::StringLiterals;

namespace TagFormatParser {

namespace {

const QRegularExpression &PlaceholderRegex() {
  static const QRegularExpression regex(u"%([A-Za-z0-9_]+)%"_s);
  return regex;
}

}  // namespace

QStringList Placeholders(const QString &pattern) {

  QStringList fields;
  QRegularExpressionMatchIterator it = PlaceholderRegex().globalMatch(pattern);
  while (it.hasNext()) {
    fields << it.next().captured(1).toLower();
  }
  return fields;

}

bool IsValidPattern(const QString &pattern, const QStringList &known_fields) {

  const QStringList fields = Placeholders(pattern);
  if (fields.isEmpty()) return false;
  for (const QString &field : fields) {
    if (field != QLatin1String(kDummyField) && !known_fields.contains(field)) return false;
  }
  return true;

}

std::optional<QMap<QString, QString>> ParseFilename(const QString &pattern, const QString &filepath) {

  QString normalized_pattern = pattern;
  normalized_pattern.replace(u'\\', u'/');
  while (normalized_pattern.startsWith(u'/')) normalized_pattern.remove(0, 1);
  if (normalized_pattern.isEmpty()) return std::nullopt;

  // The file name without extension and as many parent directories as the pattern has levels.
  QString path = filepath;
  path.replace(u'\\', u'/');
  const QFileInfo fileinfo(path);
  QString subject = fileinfo.completeBaseName();
  if (!fileinfo.suffix().isEmpty() && fileinfo.fileName().endsWith(u'.' + fileinfo.suffix())) {
    subject = fileinfo.fileName().left(fileinfo.fileName().length() - fileinfo.suffix().length() - 1);
  }
  const qsizetype levels = normalized_pattern.count(u'/');
  if (levels > 0) {
    // QFileInfo::path() returns "." for a file name without directory, it's not a directory of the file, so the directories are taken from the path itself.
    const qsizetype last_slash = path.lastIndexOf(u'/');
    QStringList dirs = last_slash > 0 ? path.left(last_slash).split(u'/', Qt::SkipEmptyParts) : QStringList();
    dirs.removeAll(u"."_s);
    if (dirs.count() < levels) return std::nullopt;
    dirs = dirs.mid(dirs.count() - levels);
    subject = dirs.join(u'/') + u'/' + subject;
  }

  // Build a regular expression from the pattern, the literal text is escaped, and each placeholder matches as little as possible, the last one everything left.
  QString regex_pattern = u"^"_s;
  QStringList group_fields;
  qsizetype pos = 0;
  QRegularExpressionMatchIterator it = PlaceholderRegex().globalMatch(normalized_pattern);
  while (it.hasNext()) {
    const QRegularExpressionMatch match = it.next();
    regex_pattern += QRegularExpression::escape(normalized_pattern.mid(pos, match.capturedStart() - pos));
    const QString field = match.captured(1).toLower();
    // A placeholder doesn't match across directories.
    if (field == QLatin1String(kDummyField)) {
      regex_pattern += u"[^/]*?"_s;
    }
    else {
      regex_pattern += u"(?<g%1>[^/]*?)"_s.arg(group_fields.count());
      group_fields << field;
    }
    pos = match.capturedEnd();
  }
  regex_pattern += QRegularExpression::escape(normalized_pattern.mid(pos));
  regex_pattern += u"$"_s;

  if (group_fields.isEmpty()) return std::nullopt;

  const QRegularExpression regex(regex_pattern, QRegularExpression::UseUnicodePropertiesOption);
  if (!regex.isValid()) return std::nullopt;

  const QRegularExpressionMatch match = regex.match(subject);
  if (!match.hasMatch()) return std::nullopt;

  QMap<QString, QString> values;
  for (int i = 0; i < group_fields.count(); ++i) {
    const QString value = match.captured(u"g%1"_s.arg(i)).trimmed();
    // When a field is in the pattern more than once, the first non-empty value is used.
    if (!values.contains(group_fields[i]) || values.value(group_fields[i]).isEmpty()) {
      values.insert(group_fields[i], value);
    }
  }

  return values;

}

QString Format(const QString &format, const std::function<std::optional<QString>(const QString &field)> &value) {

  QString result;
  result.reserve(format.length());

  qsizetype i = 0;
  while (i < format.length()) {
    const QChar c = format.at(i);
    if (c != u'%') {
      result += c;
      ++i;
      continue;
    }
    // "%%" is a literal percent sign.
    if (i + 1 < format.length() && format.at(i + 1) == u'%') {
      result += u'%';
      i += 2;
      continue;
    }
    const qsizetype end = format.indexOf(u'%', i + 1);
    if (end == -1) {
      result += format.mid(i);
      break;
    }
    const QString field = format.mid(i + 1, end - i - 1);
    static const QRegularExpression field_regex(u"^[A-Za-z0-9_]+$"_s);
    const bool is_placeholder = field_regex.match(field).hasMatch();
    const std::optional<QString> field_value = is_placeholder ? value(field.toLower()) : std::nullopt;
    if (field_value.has_value()) {
      result += field_value.value();
      i = end + 1;
    }
    else if (is_placeholder) {
      // An unknown placeholder is kept as it is, its closing percent sign is not the start of the next placeholder.
      result += format.mid(i, end - i + 1);
      i = end + 1;
    }
    else {
      // Not a placeholder, keep the percent sign and continue after it.
      result += c;
      ++i;
    }
  }

  return result;

}

namespace {

// The narrow look-alike of a character which is not allowed in file names, like "꞉" for ":". There is no good narrow one for "?", so it is the fullwidth "？".
char16_t SimilarCharacter(const char16_t c) {
  switch (c) {
    case '/': return 0x2215;
    case '\\': return 0x2216;
    case '*': return 0x2217;
    case '"': return 0x2033;
    case '<': return 0x2039;
    case '>': return 0x203A;
    case '|': return 0x2223;
    case ':': return 0xA789;
    case '?': return 0xFF1F;
    default: return c;
  }
}

constexpr char kSettingsGroup[] = "TagTableConverter";
constexpr char kFilenameCharacters[] = "filename_characters";

}  // namespace

FilenameCharacters LoadFilenameCharacters() {

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  const QString value = s.value(QLatin1String(kFilenameCharacters)).toString();
  s.endGroup();
  if (value == "ascii"_L1) return FilenameCharacters::Ascii;
  if (value == "underscore"_L1) return FilenameCharacters::Underscore;
  return FilenameCharacters::Similar;

}

void SaveFilenameCharacters(const FilenameCharacters characters) {

  QString value;
  switch (characters) {
    case FilenameCharacters::Similar: value = u"similar"_s; break;
    case FilenameCharacters::Ascii: value = u"ascii"_s; break;
    case FilenameCharacters::Underscore: value = u"underscore"_s; break;
  }
  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  s.setValue(QLatin1String(kFilenameCharacters), value);
  s.endGroup();

}

QString SanitizeFilename(const QString &filename, const FilenameCharacters characters) {

  // The maximum length of a file name on most filesystems, in bytes, the extension is added to it.
  constexpr qsizetype kMaxBaseNameBytes = 240;

  QString result;
  result.reserve(filename.size());
  for (qsizetype i = 0; i < filename.size(); ++i) {
    const QChar c = filename.at(i);
    // Control and format characters, like the right-to-left override U+202E which makes a name look like it had another extension, and line and paragraph separators.
    // The zero width joiner and non-joiner are kept, they are needed in some scripts and emoji.
    const QChar::Category category = c.category();
    const bool format = category == QChar::Other_Format && c != QChar(0x200C) && c != QChar(0x200D);
    if (category == QChar::Other_Control || format || category == QChar::Separator_Line || category == QChar::Separator_Paragraph) {
      result += u'_';
    }
    else if (u"/\\:*?\"<>|"_s.contains(c)) {
      // Path separators and characters which are not allowed on Windows filesystems.
      switch (characters) {
        case FilenameCharacters::Similar:
          result += QChar(SimilarCharacter(c.unicode()));
          break;
        case FilenameCharacters::Ascii:
          if (c == u'/' || c == u'\\') result += u'-';
          else if (c == u'"') result += u'\'';
          // "Title: Subtitle" becomes "Title - Subtitle", but "12:30" becomes "12-30".
          else if (c == u':') result += i > 0 && !filename.at(i - 1).isSpace() && i + 1 < filename.size() && filename.at(i + 1).isSpace() ? u" -"_s : u"-"_s;
          // The other characters are dropped.
          break;
        case FilenameCharacters::Underscore:
          result += u'_';
          break;
      }
    }
    else {
      result += c;
    }
  }
  result = result.trimmed();
  // Trailing dots and spaces are not allowed on Windows filesystems.
  while (result.endsWith(u'.') || result.endsWith(u' ')) result.chop(1);
  if (result.isEmpty()) return result;

  // Names reserved for devices on Windows, also with an extension like "CON.mp3".
  static const QRegularExpression reserved_names(u"^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])(\\..*)?$"_s, QRegularExpression::CaseInsensitiveOption);
  if (reserved_names.match(result).hasMatch()) result.prepend(u'_');

  // Too long names are cut at a character boundary, renaming would fail otherwise.
  while (result.toUtf8().size() > kMaxBaseNameBytes) {
    result.chop(result.size() >= 2 && result.at(result.size() - 1).isLowSurrogate() ? 2 : 1);
  }
  while (result.endsWith(u'.') || result.endsWith(u' ')) result.chop(1);

  return result;

}

}  // namespace TagFormatParser
