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

#ifndef TAGFORMATPARSER_H
#define TAGFORMATPARSER_H

#include <functional>
#include <optional>

#include <QString>
#include <QStringList>
#include <QMap>

// Mp3tag-like format strings with placeholders like %artist%, used by the converters of the tag table.
namespace TagFormatParser {

// The placeholder which matches any text without assigning it to a field, like in Mp3tag.
inline constexpr char kDummyField[] = "dummy";

// Returns the field names of the placeholders in the pattern, in order, like {"track", "artist", "title"} for "%track% - %artist% - %title%".
QStringList Placeholders(const QString &pattern);

// Returns whether the pattern has at least one placeholder and only known fields (or %dummy%).
bool IsValidPattern(const QString &pattern, const QStringList &known_fields);

// Parses the values of the fields from a file path with a pattern like "%track% - %artist% - %title%", which is matched against the file name without extension.
// A pattern with "/" (or "\") is matched against as many directory levels as it has, like "%artist%/%album%/%track% %title%".
// Returns the values by field, without the %dummy% placeholders and trimmed, or nothing when the path doesn't match the pattern.
std::optional<QMap<QString, QString>> ParseFilename(const QString &pattern, const QString &filepath);

// Formats a string by replacing the placeholders like %artist% with the values given by the value function.
// "%%" is a literal "%", unknown or unclosed placeholders are kept as they are.
// Functions like in Mp3tag can be used, like "$if(%disc%,%disc%-)%track%" or "$num(%track%,2)", see FunctionNames().
// In a function an empty value is false, the boolean functions return "1" for true, and text in single quotes is taken as it is, '' is a quote.
// Unknown functions, functions without closing parenthesis and "$" which is not followed by a function name are kept as text, "$$" is a literal "$".
// Unknown placeholders in a function are empty.
QString Format(const QString &format, const std::function<std::optional<QString>(const QString &field)> &value);

// The names of the functions which can be used in Format(), without "$":
// $if(condition,then,else), $if2(a,b,...) the first which is not empty, $ifgreater(number1,number2,then,else),
// $not(x), $and(x,y,...), $or(x,y,...), $eql(x,y),
// $upper(x), $lower(x), $caps(x) each word capitalized, $caps2(x) the same but other letters are kept,
// $num(number,digits) with leading zeros, $left(x,n), $right(x,n), $mid(x,position,n) with the first position 1, $len(x), $trim(x),
// $replace(x,search,replacement,...) for one or more pairs, $regexp(x,expression,replacement), $add(x,y), $sub(x,y).
QStringList FunctionNames();

// How the characters / \ : * ? " < > | which are not allowed on Windows filesystems are replaced in file names.
enum class FilenameCharacters {
  // Look-alike characters like "꞉" and "？", the name keeps its look, like "AC∕DC꞉ Back？" for "AC/DC: Back?".
  Similar,
  // Plain ASCII, like "AC-DC - Back" for "AC/DC: Back?", for old devices and car radios which can't display the similar characters.
  Ascii,
  // An underscore for each character.
  Underscore,
};

// The replacement which is selected in the converter, it is used for all file names of the tag table.
FilenameCharacters LoadFilenameCharacters();
void SaveFilenameCharacters(const FilenameCharacters characters);

// Replaces the characters which are not allowed in file names on common filesystems.
QString SanitizeFilename(const QString &filename, const FilenameCharacters characters = FilenameCharacters::Similar);

}  // namespace TagFormatParser

#endif  // TAGFORMATPARSER_H
