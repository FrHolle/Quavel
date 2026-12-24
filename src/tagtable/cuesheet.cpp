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

#include "cuesheet.h"

#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringConverter>

#include "playlistparsers/cueparser.h"
#include "utilities/textencodingutils.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr qint64 kMaxFileSize = 10 * 1024 * 1024;
constexpr char kByteOrderMark[] = "\xEF\xBB\xBF";

bool IsKeyword(const QStringList &parts, const char *keyword) {
  return parts.count() >= 2 && parts.first().compare(QLatin1String(keyword), Qt::CaseInsensitive) == 0;
}

QString Error(const char *text) {
  return QCoreApplication::translate("CueSheet", text);
}

}  // namespace

QString CueSheet::Load(const QString &filename) {

  QFile file(filename);
  if (!file.open(QIODevice::ReadOnly)) {
    return Error(QT_TRANSLATE_NOOP("CueSheet", "Could not open CUE sheet %1: %2")).arg(filename, file.errorString());
  }
  if (file.size() > kMaxFileSize) {
    return Error(QT_TRANSLATE_NOOP("CueSheet", "The CUE sheet %1 is too large.")).arg(filename);
  }

  filename_ = filename;
  SetData(file.readAll());
  if (track_count() == 0) {
    return Error(QT_TRANSLATE_NOOP("CueSheet", "The CUE sheet %1 has no tracks.")).arg(filename);
  }

  return QString();

}

QString CueSheet::Save() {

  {
    QFile file(filename_);
    if (!file.open(QIODevice::ReadOnly)) {
      return Error(QT_TRANSLATE_NOOP("CueSheet", "Could not open CUE sheet %1: %2")).arg(filename_, file.errorString());
    }
    if (file.read(kMaxFileSize + 1) != data_) {
      return Error(QT_TRANSLATE_NOOP("CueSheet", "The CUE sheet %1 was changed by something else since it was opened, it was not saved.")).arg(filename_);
    }
  }

  const QByteArray data = Data();
  QSaveFile file(filename_);
  if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
    return Error(QT_TRANSLATE_NOOP("CueSheet", "Could not save CUE sheet %1: %2")).arg(filename_, file.errorString());
  }
  SetData(data);

  return QString();

}

void CueSheet::SetData(const QByteArray &data) {

  data_ = data;
  byte_order_mark_ = data.startsWith(kByteOrderMark);
  QStringDecoder decoder(QStringConverter::Encoding::Utf8);
  const QString utf8_text = decoder.decode(data);
  // Valid UTF-8 text without null characters, otherwise it's UTF-16 or an older encoding, see Utilities::TextFromData().
  converted_ = !byte_order_mark_ && (decoder.hasError() || data.contains('\0'));
  QString text = converted_ ? Utilities::TextFromData(data) : utf8_text;
  if (text.startsWith(QChar(QChar::ByteOrderMark))) text.remove(0, 1);

  lines_.clear();
  qsizetype begin = 0;
  while (begin < text.size()) {
    const qsizetype end = text.indexOf(u'\n', begin);
    lines_ << (end == -1 ? text.mid(begin) : text.mid(begin, end - begin + 1));
    if (end == -1) break;
    begin = end + 1;
  }
  line_ending_ = text.contains("\r\n"_L1) ? u"\r\n"_s : u"\n"_s;

}

QByteArray CueSheet::Data() const {

  const QByteArray data = lines_.join(QString()).toUtf8();
  return byte_order_mark_ || converted_ ? QByteArray(kByteOrderMark) + data : data;

}

QList<qsizetype> CueSheet::TrackLines() const {

  QList<qsizetype> track_lines;
  for (qsizetype i = 0; i < lines_.count(); ++i) {
    if (IsKeyword(CueParser::SplitCueLine(lines_.at(i)), "track")) track_lines << i;
  }
  return track_lines;

}

int CueSheet::track_count() const {
  return static_cast<int>(TrackLines().count());
}

QString CueSheet::TrackNumber(const int track) const {
  return CueParser::SplitCueLine(lines_.at(TrackLines().at(track))).at(1);
}

CueSheet::Section CueSheet::SectionOf(const int track) const {

  const QList<qsizetype> track_lines = TrackLines();
  Section section;
  if (track == kAlbum) {
    section.end = track_lines.isEmpty() ? lines_.count() : track_lines.first();
    return section;
  }

  section.begin = track_lines.at(track) + 1;
  section.end = track + 1 < track_lines.count() ? track_lines.at(track + 1) : lines_.count();
  // The FILE line after the first index is for the next track, like in CueParser.
  bool index_01 = false;
  for (qsizetype i = section.begin; i < section.end; ++i) {
    const QStringList parts = CueParser::SplitCueLine(lines_.at(i));
    if (IsKeyword(parts, "index") && parts.at(1) == "01"_L1) {
      index_01 = true;
    }
    else if (index_01 && IsKeyword(parts, "file")) {
      section.end = i;
      break;
    }
  }

  return section;

}

bool CueSheet::IsField(const QStringList &parts, const Field field, const bool album) {

  const auto is_comment = [&parts](const char *name) {
    return IsKeyword(parts, "rem") && parts.count() >= 3 && parts.at(1).compare(QLatin1String(name), Qt::CaseInsensitive) == 0;
  };

  switch (field) {
    case Field::Title:     return IsKeyword(parts, "title");
    case Field::Performer: return IsKeyword(parts, "performer");
    case Field::Composer:  return IsKeyword(parts, "songwriter") || IsKeyword(parts, "composer");
    case Field::Genre:     return is_comment("genre");
    case Field::Date:      return is_comment("date") || (!album && IsKeyword(parts, "date"));
    case Field::Disc:      return album && is_comment("discnumber");
  }

  return false;

}

QString CueSheet::FieldLine(const Field field, const QString &value) {

  // Numbers are written without quotes, like other programs do.
  static const QRegularExpression regex_plain(u"^[0-9-]+$"_s);
  const QString text = value.contains(regex_plain) && (field == Field::Date || field == Field::Disc) ? value : u'"' + value + u'"';

  switch (field) {
    case Field::Title:     return u"TITLE "_s + text;
    case Field::Performer: return u"PERFORMER "_s + text;
    case Field::Composer:  return u"SONGWRITER "_s + text;
    case Field::Genre:     return u"REM GENRE "_s + text;
    case Field::Date:      return u"REM DATE "_s + text;
    case Field::Disc:      return u"REM DISCNUMBER "_s + text;
  }

  return QString();

}

QString CueSheet::Value(const int track, const Field field) const {

  const Section section = SectionOf(track);
  // The last one is used when there are several, like in CueParser.
  QString value;
  for (qsizetype i = section.begin; i < section.end; ++i) {
    const QStringList parts = CueParser::SplitCueLine(lines_.at(i));
    if (IsField(parts, field, track == kAlbum)) value = IsKeyword(parts, "rem") ? parts.at(2) : parts.at(1);
  }
  return value;

}

void CueSheet::SetValue(const int track, const Field field, const QString &value) {

  QString new_value = value.simplified();
  new_value.replace(u'"', u'\'');
  if (new_value == Value(track, field)) return;

  static const QRegularExpression regex_indentation(u"^[ \\t]*"_s);

  const Section section = SectionOf(track);
  qsizetype position = -1;
  for (qsizetype i = section.end - 1; i >= section.begin; --i) {
    if (!IsField(CueParser::SplitCueLine(lines_.at(i)), field, track == kAlbum)) continue;
    if (position == -1 && !new_value.isEmpty()) {
      const QString indentation = regex_indentation.match(lines_.at(i)).captured();
      lines_[i] = indentation + FieldLine(field, new_value) + (lines_.at(i).endsWith(u'\n') ? line_ending_ : QString());
      position = i;
    }
    else {
      lines_.removeAt(i);
    }
  }
  if (position != -1 || new_value.isEmpty()) return;

  // Before the first file, or after the TRACK line, a bit more to the right.
  position = section.begin;
  QString indentation;
  if (track == kAlbum) {
    while (position < section.end && !IsKeyword(CueParser::SplitCueLine(lines_.at(position)), "file")) ++position;
  }
  else {
    indentation = regex_indentation.match(lines_.at(section.begin - 1)).captured() + u"  "_s;
    if (section.begin < section.end) {
      const QString next_indentation = regex_indentation.match(lines_.at(section.begin)).captured();
      if (!next_indentation.isEmpty()) indentation = next_indentation;
    }
  }
  if (position > 0 && !lines_.at(position - 1).endsWith(u'\n')) lines_[position - 1] += line_ending_;
  lines_.insert(position, indentation + FieldLine(field, new_value) + line_ending_);

}
