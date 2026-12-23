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

#include "transcriptutils.h"

#include <algorithm>
#include <optional>

#include <QChar>
#include <QList>
#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QRegularExpressionMatchIterator>
#include <QString>
#include <QStringList>
#include <QStringView>

#include "lrcutils.h"

using namespace Qt::Literals::StringLiterals;

namespace Utilities {

namespace {

// A longer gap between two cues gets an empty line, so the last line isn't shown until the next one.
constexpr qint64 kMinGapMsec = 3000;
// How long the last line is shown at most.
constexpr qint64 kMaxLastLineMsec = 10000;

struct Cue {
  qint64 start = 0;
  qint64 end = 0;
  QString text;
};

QString NormalizeLineBreaks(QString text) {

  text.replace("\r\n"_L1, "\n"_L1);
  text.replace(u'\r', u'\n');
  if (text.startsWith(QChar(QChar::ByteOrderMark))) text.remove(0, 1);
  return text;

}

// Hours, minutes, seconds and fraction from the capture groups, -1 if they are not valid.
qint64 CueTime(const QRegularExpressionMatch &match, const int group) {

  const qint64 hours = match.captured(group).toLongLong();
  const qint64 minutes = match.captured(group + 1).toLongLong();
  const qint64 seconds = match.captured(group + 2).toLongLong();
  const qint64 milliseconds = match.captured(group + 3).leftJustified(3, u'0').toLongLong();
  if (minutes >= 60 || seconds >= 60) return -1;
  return (((hours * 60) + minutes) * 60 + seconds) * 1000 + milliseconds;

}

// Removes the formatting, and replaces the voice tags with the name of the speaker, only when it's another speaker than before.
QString CueText(const QString &raw, QString &speaker) {

  static const QRegularExpression regex_voice(u"<v(?:\\.[^\\s<>]*)?[ \\t]([^<>]*)>"_s, QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression regex_tag(u"</?(?:i|b|u|s|c|v|ruby|rt|lang|font)(?:[.\\s][^<>]*)?>|<\\d[\\d:.]*>|\\{\\\\[^{}]*\\}"_s, QRegularExpression::CaseInsensitiveOption);

  QString text;
  qsizetype pos = 0;
  bool have_voice = false;
  QRegularExpressionMatchIterator it = regex_voice.globalMatch(raw);
  while (it.hasNext()) {
    const QRegularExpressionMatch match = it.next();
    const QString name = match.captured(1).simplified();
    text += QStringView(raw).mid(pos, match.capturedStart(0) - pos);
    if (!name.isEmpty() && name != speaker) text += u' ' + name + ": "_L1;
    if (!name.isEmpty()) speaker = name;
    have_voice = true;
    pos = match.capturedEnd(0);
  }
  text += QStringView(raw).mid(pos);
  if (!have_voice) speaker.clear();

  text.remove(regex_tag);
  text.replace("&nbsp;"_L1, " "_L1);
  text.remove("&lrm;"_L1);
  text.remove("&rlm;"_L1);
  text.replace("&lt;"_L1, "<"_L1);
  text.replace("&gt;"_L1, ">"_L1);
  text.replace("&amp;"_L1, "&"_L1);

  return text.simplified();

}

QList<Cue> ParseCues(const QString &transcript) {

  static const QRegularExpression regex_time(u"^\\s*(?:(\\d{1,3}):)?(\\d{1,2}):(\\d{2})[.,](\\d{1,3})\\s*-->\\s*(?:(\\d{1,3}):)?(\\d{1,2}):(\\d{2})[.,](\\d{1,3})(?:\\s.*)?$"_s);
  static const QRegularExpression regex_number(u"^\\s*\\d+\\s*$"_s);
  static const QRegularExpression regex_block(u"^(?:NOTE|STYLE|REGION)(?:\\s.*)?$"_s);

  const QStringList lines = NormalizeLineBreaks(transcript).split(u'\n');
  QList<Cue> cues;
  QString speaker;
  qsizetype i = 0;
  while (i < lines.count()) {
    const QRegularExpressionMatch match = regex_time.match(lines[i]);
    if (!match.hasMatch()) {
      // Comments and styles go to the next blank line.
      if (regex_block.match(lines[i]).hasMatch()) {
        while (i < lines.count() && !lines[i].trimmed().isEmpty()) ++i;
      }
      else {
        ++i;
      }
      continue;
    }
    ++i;
    QStringList text;
    while (i < lines.count() && !lines[i].trimmed().isEmpty() && !regex_time.match(lines[i]).hasMatch()) {
      text << lines[i];
      ++i;
    }
    // Without a blank line between the cues, the last line is the number of the next cue.
    if (i < lines.count() && !lines[i].trimmed().isEmpty() && !text.isEmpty() && regex_number.match(text.last()).hasMatch()) {
      text.removeLast();
    }
    Cue cue;
    cue.start = CueTime(match, 1);
    cue.end = std::max(CueTime(match, 5), cue.start);
    if (cue.start < 0) continue;
    cue.text = CueText(text.join(u' '), speaker);
    if (!cue.text.isEmpty()) cues << cue;
  }

  std::stable_sort(cues.begin(), cues.end(), [](const Cue &a, const Cue &b) { return a.start < b.start; });

  return cues;

}

QString LRCTime(const qint64 time) {

  return QStringLiteral("[%1:%2.%3]").arg(time / 60000, 2, 10, QChar(u'0')).arg((time / 1000) % 60, 2, 10, QChar(u'0')).arg((time / 10) % 100, 2, 10, QChar(u'0'));

}

QString LongTime(const qint64 time, const QChar separator) {

  return QStringLiteral("%1:%2:%3").arg(time / 3600000, 2, 10, QChar(u'0')).arg((time / 60000) % 60, 2, 10, QChar(u'0')).arg((time / 1000) % 60, 2, 10, QChar(u'0')) + separator + QStringLiteral("%1").arg(time % 1000, 3, 10, QChar(u'0'));

}

QList<Cue> LRCToCues(const QString &lrc, const qint64 length_ms) {

  const std::optional<LRCLines> lines = ParseLRC(lrc);
  if (!lines.has_value()) return QList<Cue>();

  QList<Cue> cues;
  // The first line with a later time.
  qsizetype next = 0;
  for (qsizetype i = 0; i < lines->count(); ++i) {
    const LRCLine &line = lines->at(i);
    while (next < lines->count() && lines->at(next).time <= line.time) ++next;
    if (line.text.isEmpty()) continue;
    Cue cue;
    cue.start = line.time;
    cue.text = line.text;
    if (next < lines->count()) {
      cue.end = static_cast<qint64>(lines->at(next).time) - 1;
    }
    else {
      cue.end = cue.start + kMaxLastLineMsec;
      if (length_ms > cue.start) cue.end = std::min(cue.end, length_ms);
    }
    cue.end = std::max(cue.end, cue.start + 1);
    cues << cue;
  }

  return cues;

}

QString EscapeVTT(QString text) {

  text.replace("&"_L1, "&amp;"_L1);
  text.replace("<"_L1, "&lt;"_L1);
  text.replace(">"_L1, "&gt;"_L1);
  return text;

}

}  // namespace

QString TranscriptToLRC(const QString &transcript) {

  const QList<Cue> cues = ParseCues(transcript);
  QStringList lines;
  qint64 end = 0;
  for (const Cue &cue : cues) {
    if (!lines.isEmpty() && cue.start - end > kMinGapMsec) lines << LRCTime(end);
    lines << LRCTime(cue.start) + cue.text;
    end = std::max(end, cue.end);
  }

  return lines.join(u'\n');

}

QString LRCToSRT(const QString &lrc, const qint64 length_ms) {

  const QList<Cue> cues = LRCToCues(lrc, length_ms);
  QString srt;
  int number = 0;
  for (const Cue &cue : cues) {
    if (number > 0) srt += u'\n';
    srt += QString::number(++number) + u'\n' + LongTime(cue.start, u',') + " --> "_L1 + LongTime(cue.end, u',') + u'\n' + cue.text + u'\n';
  }

  return srt;

}

QString LRCToVTT(const QString &lrc, const qint64 length_ms) {

  static const QRegularExpression regex_metadata(u"^\\s*\\[(ar|ti):([^\\]]*)\\]\\s*$"_s, QRegularExpression::CaseInsensitiveOption);
  // Only short names with capital letters, so a normal sentence with a colon isn't a speaker.
  static const QRegularExpression regex_speaker(u"^(\\p{Lu}[\\p{L}\\p{N}.'-]*(?: [\\p{Lu}\\p{N}][\\p{L}\\p{N}.'-]*){0,2}): (?=\\S)"_s);

  const QList<Cue> cues = LRCToCues(lrc, length_ms);
  if (cues.isEmpty()) return QString();

  QString vtt = u"WEBVTT\n"_s;
  const QStringList lines = NormalizeLineBreaks(lrc).split(u'\n');
  for (const QString &line : lines) {
    const QRegularExpressionMatch match = regex_metadata.match(line);
    const QString value = match.captured(2).simplified();
    if (!match.hasMatch() || value.isEmpty()) continue;
    vtt += "\nNOTE "_L1 + (match.captured(1).toLower() == "ar"_L1 ? "Artist: "_L1 : "Title: "_L1) + QString(value).replace("-->"_L1, "->"_L1) + u'\n';
  }
  for (const Cue &cue : cues) {
    QString text = cue.text;
    QString voice;
    const QRegularExpressionMatch match = regex_speaker.match(text);
    if (match.hasMatch()) {
      voice = "<v "_L1 + match.captured(1) + u'>';
      text.remove(0, match.capturedLength(0));
    }
    vtt += u'\n' + LongTime(cue.start, u'.') + " --> "_L1 + LongTime(cue.end, u'.') + u'\n' + voice + EscapeVTT(text) + u'\n';
  }

  return vtt;

}

QString LRCToText(const QString &lrc) {

  const std::optional<LRCLines> lrc_lines = ParseLRC(lrc);
  if (!lrc_lines.has_value() || lrc_lines->isEmpty()) return NormalizeLineBreaks(lrc);

  QStringList lines;
  for (const LRCLine &line : *lrc_lines) {
    lines << line.text;
  }
  while (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
  while (!lines.isEmpty() && lines.first().isEmpty()) lines.removeFirst();

  return lines.isEmpty() ? QString() : lines.join(u'\n') + u'\n';

}

bool IsTranscriptFilename(const QString &filename) {
  return filename.endsWith(".srt"_L1, Qt::CaseInsensitive) || filename.endsWith(".vtt"_L1, Qt::CaseInsensitive);
}

}  // namespace Utilities
