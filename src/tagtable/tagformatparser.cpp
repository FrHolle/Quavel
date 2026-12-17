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

#include <algorithm>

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

namespace {

using ValueFunction = std::function<std::optional<QString>(const QString &field)>;

// Deeper nested functions are kept as text, so a long chain of "$if(" can't overflow the stack.
constexpr int kMaxFunctionDepth = 32;

// The largest number of characters of a result of $num, $left and similar functions, so a typo like $num(1,99999999) doesn't fill the memory.
constexpr qsizetype kMaxNumberLength = 64;

const QStringList &FunctionNameList() {

  static const QStringList names = QStringList() << u"if"_s
                                                 << u"if2"_s
                                                 << u"ifgreater"_s
                                                 << u"not"_s
                                                 << u"and"_s
                                                 << u"or"_s
                                                 << u"eql"_s
                                                 << u"upper"_s
                                                 << u"lower"_s
                                                 << u"caps"_s
                                                 << u"caps2"_s
                                                 << u"num"_s
                                                 << u"left"_s
                                                 << u"right"_s
                                                 << u"mid"_s
                                                 << u"len"_s
                                                 << u"trim"_s
                                                 << u"replace"_s
                                                 << u"regexp"_s
                                                 << u"add"_s
                                                 << u"sub"_s;
  return names;

}

// Returns the position after the closing quote of a quoted text starting at start, or -1 when it isn't closed. Two quotes in a quoted text are one quote.
qsizetype QuotedTextEnd(const QString &text, const qsizetype start) {

  qsizetype i = start + 1;
  while (i < text.length()) {
    if (text.at(i) == u'\'') {
      if (i + 1 < text.length() && text.at(i + 1) == u'\'') {
        i += 2;
        continue;
      }
      return i + 1;
    }
    ++i;
  }
  return -1;

}

// Splits the arguments of a function starting after its opening parenthesis at start.
// Commas separate the arguments, parentheses can be nested, and commas and parentheses in quoted text are text.
// Returns the position of the closing parenthesis, or -1 when there is none.
qsizetype SplitArguments(const QString &text, const qsizetype start, QStringList *arguments) {

  int depth = 0;
  qsizetype argument_start = start;
  qsizetype i = start;
  while (i < text.length()) {
    const QChar c = text.at(i);
    if (c == u'\'') {
      const qsizetype end = QuotedTextEnd(text, i);
      if (end == -1) return -1;
      i = end;
      continue;
    }
    if (c == u'(') {
      ++depth;
    }
    else if (c == u')') {
      if (depth == 0) {
        *arguments << text.mid(argument_start, i - argument_start);
        return i;
      }
      --depth;
    }
    else if (c == u',' && depth == 0) {
      *arguments << text.mid(argument_start, i - argument_start);
      argument_start = i + 1;
    }
    ++i;
  }
  return -1;

}

// The integer at the start of a value, like 3 for "3/12" or " 3", or 0.
qint64 ToNumber(const QString &value) {

  static const QRegularExpression number_regex(u"^\\s*([+-]?\\d{1,18})"_s);
  const QRegularExpressionMatch match = number_regex.match(value);
  return match.hasMatch() ? match.captured(1).toLongLong() : 0;

}

// Uppercase first letter of each word, the other letters are lowercase with lower, or kept without.
QString CapitalizeWords(const QString &value, const bool lower) {

  QString result = lower ? value.toLower() : value;
  bool word_start = true;
  for (qsizetype i = 0; i < result.length(); ++i) {
    const QChar c = result.at(i);
    if (c.isLetter()) {
      if (word_start) result[i] = c.toUpper();
      word_start = false;
    }
    else if (c.isDigit()) {
      word_start = false;
    }
    else {
      // An apostrophe within a word, like in "Don't", doesn't start a new word.
      word_start = !(c == u'\'' || c == QChar(0x2019));
    }
  }
  return result;

}

QString Evaluate(const QString &text, const ValueFunction &value, const int depth, const bool argument);

QString CallFunction(const QString &name, const QStringList &arguments, const ValueFunction &value, const int depth) {

  // The arguments are only evaluated when they are needed, like the branch of $if which is not taken.
  const auto arg = [&arguments, &value, depth](const qsizetype n) -> QString {
    return n < arguments.count() ? Evaluate(arguments.at(n), value, depth + 1, true) : QString();
  };
  const auto count_arg = [&arg](const qsizetype n) -> qsizetype {
    return std::clamp<qint64>(ToNumber(arg(n)), 0, kMaxNumberLength);
  };
  static const QString kTrue = u"1"_s;

  if (name == "if"_L1) return arg(0).isEmpty() ? arg(2) : arg(1);
  if (name == "if2"_L1) {
    for (qsizetype i = 0; i < arguments.count(); ++i) {
      const QString result = arg(i);
      if (!result.isEmpty()) return result;
    }
    return QString();
  }
  if (name == "ifgreater"_L1) return ToNumber(arg(0)) > ToNumber(arg(1)) ? arg(2) : arg(3);
  if (name == "not"_L1) return arg(0).isEmpty() ? kTrue : QString();
  if (name == "and"_L1) {
    for (qsizetype i = 0; i < arguments.count(); ++i) {
      if (arg(i).isEmpty()) return QString();
    }
    return kTrue;
  }
  if (name == "or"_L1) {
    for (qsizetype i = 0; i < arguments.count(); ++i) {
      if (!arg(i).isEmpty()) return kTrue;
    }
    return QString();
  }
  if (name == "eql"_L1) return arg(0) == arg(1) ? kTrue : QString();
  if (name == "upper"_L1) return arg(0).toUpper();
  if (name == "lower"_L1) return arg(0).toLower();
  if (name == "caps"_L1) return CapitalizeWords(arg(0), true);
  if (name == "caps2"_L1) return CapitalizeWords(arg(0), false);
  if (name == "num"_L1) {
    const QString number = arg(0);
    if (number.trimmed().isEmpty()) return QString();
    const qint64 n = ToNumber(number);
    const QString digits = QString::number(n < 0 ? -n : n).rightJustified(count_arg(1), u'0');
    return n < 0 ? u'-' + digits : digits;
  }
  if (name == "left"_L1) return arg(0).left(std::max<qint64>(0, ToNumber(arg(1))));
  if (name == "right"_L1) return arg(0).right(std::max<qint64>(0, ToNumber(arg(1))));
  if (name == "mid"_L1) {
    // The position starts at 1 like in Mp3tag, without a length the rest is returned.
    const qint64 position = std::max<qint64>(1, ToNumber(arg(1)));
    const QString subject = arg(0);
    if (arguments.count() < 3) return subject.mid(position - 1);
    return subject.mid(position - 1, std::max<qint64>(0, ToNumber(arg(2))));
  }
  if (name == "len"_L1) return QString::number(arg(0).length());
  if (name == "trim"_L1) return arg(0).trimmed();
  if (name == "replace"_L1) {
    // $replace(text,search,replacement,search2,replacement2,...)
    QString result = arg(0);
    for (qsizetype i = 1; i + 1 < arguments.count(); i += 2) {
      const QString search = arg(i);
      if (!search.isEmpty()) result.replace(search, arg(i + 1));
    }
    return result;
  }
  if (name == "regexp"_L1) {
    // $regexp(text,expression,replacement), $1 and \1 refer to the groups.
    const QString subject = arg(0);
    const QRegularExpression regex(arg(1), QRegularExpression::UseUnicodePropertiesOption);
    if (arg(1).isEmpty() || !regex.isValid()) return subject;
    const QString replacement_text = arg(2);
    QString replacement;
    for (qsizetype i = 0; i < replacement_text.length(); ++i) {
      const QChar c = replacement_text.at(i);
      if (c == u'$' && i + 1 < replacement_text.length() && replacement_text.at(i + 1).isDigit()) replacement += u'\\';
      else replacement += c;
    }
    QString result = subject;
    result.replace(regex, replacement);
    return result;
  }
  if (name == "add"_L1) return QString::number(ToNumber(arg(0)) + ToNumber(arg(1)));
  if (name == "sub"_L1) return QString::number(ToNumber(arg(0)) - ToNumber(arg(1)));

  return QString();

}

QString Evaluate(const QString &text, const ValueFunction &value, const int depth, const bool argument) {

  static const QRegularExpression field_regex(u"^[A-Za-z0-9_]+$"_s);
  static const QRegularExpression function_regex(u"\\G\\$([A-Za-z0-9_]+)\\("_s);

  QString result;
  result.reserve(text.length());

  qsizetype i = 0;
  while (i < text.length()) {
    const QChar c = text.at(i);

    // In an argument of a function, text in single quotes is taken as it is, so it can have commas, parentheses, "$" and "%".
    if (argument && c == u'\'') {
      const qsizetype end = QuotedTextEnd(text, i);
      if (end == -1) {
        result += text.mid(i);
        break;
      }
      result += text.mid(i + 1, end - i - 2).replace(u"''"_s, u"'"_s);
      i = end;
      continue;
    }

    if (c == u'$') {
      // "$$" is a literal dollar sign.
      if (i + 1 < text.length() && text.at(i + 1) == u'$') {
        result += u'$';
        i += 2;
        continue;
      }
      const QRegularExpressionMatch match = function_regex.match(text, i);
      if (match.hasMatch() && depth < kMaxFunctionDepth) {
        const QString name = match.captured(1).toLower();
        QStringList arguments;
        const qsizetype end = FunctionNameList().contains(name) ? SplitArguments(text, match.capturedEnd(), &arguments) : -1;
        if (end != -1) {
          result += CallFunction(name, arguments, value, depth);
          i = end + 1;
          continue;
        }
      }
      // An unknown function or one without closing parenthesis is kept as text, like a "$" in a title.
      result += c;
      ++i;
      continue;
    }

    if (c != u'%') {
      result += c;
      ++i;
      continue;
    }
    // "%%" is a literal percent sign.
    if (i + 1 < text.length() && text.at(i + 1) == u'%') {
      result += u'%';
      i += 2;
      continue;
    }
    const qsizetype end = text.indexOf(u'%', i + 1);
    if (end == -1) {
      result += text.mid(i);
      break;
    }
    const QString field = text.mid(i + 1, end - i - 1);
    const bool is_placeholder = field_regex.match(field).hasMatch();
    const std::optional<QString> field_value = is_placeholder ? value(field.toLower()) : std::nullopt;
    if (field_value.has_value()) {
      result += field_value.value();
      i = end + 1;
    }
    else if (is_placeholder) {
      // An unknown placeholder is kept as it is, so a typo can be seen in the preview, its closing percent sign is not the start of the next placeholder.
      // In a function it is empty, so a condition like $if(%unknown%,...) is false.
      if (!argument) result += text.mid(i, end - i + 1);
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

}  // namespace

QStringList FunctionNames() {
  return FunctionNameList();
}

QString Format(const QString &format, const std::function<std::optional<QString>(const QString &field)> &value) {
  return Evaluate(format, value, 0, false);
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
