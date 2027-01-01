/*
 * Strawberry Music Player
 * Copyright 2027, Strawberrytag contributors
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

#include <algorithm>

#include <QByteArray>
#include <QChar>
#include <QSet>

#include "tagchangerules.h"

using namespace Qt::Literals::StringLiterals;

void TagStamp::Add(const SyncTimestamp &time) {
  if (time.is_valid() && time > times_.value(time.device())) times_.insert(time.device(), time);
}

void TagStamp::Add(const TagStamp &other) {
  for (const SyncTimestamp &time : other.times_) Add(time);
}

bool TagStamp::Contains(const TagStamp &other) const {
  return std::all_of(other.times_.begin(), other.times_.end(), [this](const SyncTimestamp &time) { return !(times_.value(time.device()) < time); });
}

QJsonObject TagStamp::ToJson() const {

  QJsonObject object;
  for (const SyncTimestamp &time : times_) object[time.device()] = time.ToString();
  return object;

}

TagStamp TagStamp::FromJson(const QJsonValue &value) {

  const QJsonObject object = value.toObject();
  if (object.count() > kMaxDevices) return TagStamp();
  TagStamp stamp;
  for (auto it = object.begin(); it != object.end(); ++it) {
    const QString text = it.value().toString();
    const SyncTimestamp time = SyncTimestamp::FromString(text);
    if (!time.is_valid() || time.device() != it.key() || time.ToString() != text) return TagStamp();
    stamp.Add(time);
  }
  return stamp;

}

namespace TagFieldValue {

namespace {

bool IsDigit(const QChar c) {
  return c >= u'0' && c <= u'9';
}

bool IsNumber(const QString &text) {
  return !text.isEmpty() && std::all_of(text.begin(), text.end(), IsDigit);
}

// "03" is "3", "0" is no number at all.
QString PlainNumber(const QString &digits) {
  qsizetype i = 0;
  while (i < digits.length() && digits[i] == u'0') ++i;
  return digits.mid(i);
}

QString NormalizeText(const QString &text) {

  QString result = text.normalized(QString::NormalizationForm_C);
  result.replace("\r\n"_L1, "\n"_L1);
  result.replace(u'\r', u'\n');
  // Not QString::trimmed(): the other app has to remove the same characters.
  const auto is_space = [](const QChar c) { return c == u' ' || c == u'\t' || c == u'\n'; };
  qsizetype begin = 0;
  qsizetype end = result.length();
  while (begin < end && is_space(result[begin])) ++begin;
  while (end > begin && is_space(result[end - 1])) --end;
  return result.mid(begin, end - begin);

}

// "2004-05-01" is "2004". What isn't a year stays as it is, so it's seen as a different value.
QString NormalizeYear(const QString &text) {
  const QString year = text.left(4);
  if (IsNumber(year) && (text.length() <= 4 || !IsDigit(text[4])) && (year.length() == 4 || text.length() == year.length())) return PlainNumber(year);
  return text;
}

// "3/12" is "3".
QString NormalizeTrack(const QString &text) {
  const QString number = NormalizeText(text.section(u'/', 0, 0));
  return IsNumber(number) ? PlainNumber(number) : number.isEmpty() ? QString() : text;
}

bool HasValidCharacters(const QString &text) {

  for (qsizetype i = 0; i < text.length(); ++i) {
    const QChar c = text[i];
    if (c.category() == QChar::Other_Control && c != u'\n' && c != u'\t') return false;
    if (c.isHighSurrogate() && i + 1 < text.length() && text[i + 1].isLowSurrogate()) ++i;
    else if (c.isSurrogate()) return false;
  }
  return true;

}

}  // namespace

bool IsKnownField(const QString &field) {
  static const QSet<QString> fields = QSet<QString>() << u"title"_s << u"artist"_s << u"album"_s << u"albumartist"_s << u"position"_s << u"year"_s
                                                      << u"genre"_s << u"composer"_s << u"performer"_s << u"grouping"_s << u"comment"_s
                                                      << u"lyrics"_s << u"synced_lyrics"_s << u"filename"_s;
  return fields.contains(field);
}

QStringList Normalize(const QString &field, const QStringList &values) {

  QStringList result;
  if (field == "position"_L1) {
    for (const QString &value : values) result << NormalizeTrack(NormalizeText(value));
    while (result.count() < 2) result << QString();
    return std::all_of(result.begin(), result.end(), [](const QString &value) { return value.isEmpty(); }) ? QStringList() : result;
  }
  for (const QString &value : values) {
    QString text = NormalizeText(value);
    if (field == "year"_L1) text = NormalizeYear(text);
    if (!text.isEmpty()) result << text;
  }
  return result;

}

bool IsValid(const QString &field, const QStringList &values) {

  if (!IsKnownField(field) || values.count() > kMaxValues) return false;

  const bool lyrics = field == "lyrics"_L1 || field == "synced_lyrics"_L1;
  qsizetype bytes = 0;
  for (const QString &value : values) {
    if (!HasValidCharacters(value)) return false;
    bytes += value.toUtf8().size();
  }
  if (bytes > (lyrics ? kMaxLyricsBytes : kMaxBytes)) return false;

  if (lyrics) return values.count() <= 1;
  if (field == "year"_L1) return values.isEmpty() || (values.count() == 1 && IsNumber(values.first()) && values.first().length() <= 4);
  if (field == "position"_L1) {
    return values.isEmpty() || (values.count() == 2 && std::all_of(values.begin(), values.end(), [](const QString &value) { return value.isEmpty() || (IsNumber(value) && value.length() <= 5); }));
  }
  if (field == "filename"_L1) {
    // Never a path: the name can't lead to another folder.
    if (values.count() != 1) return false;
    const QString &name = values.first();
    return !name.isEmpty() && name != "."_L1 && name != ".."_L1 && !name.contains(u'/') && !name.contains(u'\\') && !name.contains(u'\n') && !name.contains(u'\t');
  }
  return true;

}

}  // namespace TagFieldValue

TagStamp TagChangeRules::TrustedStamp(const TagStamp &stamp) const {

  const SyncTimestamp own = stamp.Time(own_device_id_);
  if (!own.is_valid() || !(own > own_last_)) return stamp;
  TagStamp trusted = stamp;
  trusted.Remove(own_device_id_);
  trusted.Add(own_last_);
  return trusted;

}

// The same stamp with another value can't come from these rules. It isn't ignored, otherwise the devices would stay different without a hint.
bool TagChangeRules::IsIncluded(const TagFieldState &state, const TagStamp &stamp, const QStringList &value) {
  return state.stamp.Contains(stamp) && (state.stamp != stamp || state.known == value);
}

bool TagChangeRules::IsDeclined(const TagFieldState &state, const TagStamp &stamp) {
  return std::any_of(state.declined.begin(), state.declined.end(), [&stamp](const TagStamp &declined) { return declined.Contains(stamp); });
}

void TagChangeRules::DropIncludedDeclined(TagFieldState *state) {
  state->declined.removeIf([state](const TagStamp &declined) { return state->stamp.Contains(declined); });
}

QList<QStringList> TagChangeRules::OldValues(const QList<QStringList> &values, const QStringList &current) {

  QList<QStringList> result;
  for (const QStringList &value : values) {
    if (value != current && !result.contains(value)) result << value;
  }
  // The original value is the most likely one on a device that missed everything.
  while (result.count() > TagFieldState::kMaxOld) result.removeAt(1);
  return result;

}

TagDecision TagChangeRules::Decide(const TagFieldState &state, const QStringList &file_value, const QList<TagVersion> &versions) const {

  struct Candidate {
    TagVersion version;
    bool trusted;
  };
  QList<Candidate> open;
  for (const TagVersion &version : versions) {
    Candidate candidate{version, true};
    candidate.version.stamp = TrustedStamp(version.stamp);
    candidate.trusted = candidate.version.stamp == version.stamp;
    if (IsIncluded(state, candidate.version.stamp, version.value) || IsDeclined(state, candidate.version.stamp)) continue;
    open << candidate;
  }

  TagDecision decision;
  decision.stamp = state.stamp;
  QList<Candidate> candidates;
  for (const Candidate &candidate : open) {
    const bool replaced = std::any_of(open.begin(), open.end(), [&candidate](const Candidate &other) {
      return other.trusted && other.version.stamp != candidate.version.stamp && other.version.stamp.Contains(candidate.version.stamp);
    });
    if (replaced) continue;
    candidates << candidate;
    decision.versions << candidate.version;
    decision.stamp.Add(candidate.version.stamp);
  }
  if (candidates.isEmpty()) return decision;

  const QStringList value = candidates.first().version.value;
  const bool same_value = std::all_of(candidates.begin(), candidates.end(), [&value](const Candidate &candidate) { return candidate.version.value == value; });
  if (same_value && value == file_value) {
    decision.result = TagDecision::Result::Merge;
    decision.value = value;
    return decision;
  }

  const bool has_stamp = !state.stamp.is_empty();
  const bool changed_outside = has_stamp && state.known != file_value;
  const bool follows = std::any_of(candidates.begin(), candidates.end(), [&state, &file_value, has_stamp](const Candidate &candidate) {
    if (!candidate.trusted) return false;
    return has_stamp ? candidate.version.stamp != state.stamp && candidate.version.stamp.Contains(state.stamp) : candidate.version.old.contains(file_value);
  });
  if (same_value && follows && !changed_outside) {
    decision.result = TagDecision::Result::Successor;
    decision.value = value;
    return decision;
  }

  decision.result = TagDecision::Result::Conflict;
  const bool all_trusted = std::all_of(candidates.begin(), candidates.end(), [](const Candidate &candidate) { return candidate.trusted; });
  if (changed_outside) decision.reason = TagDecision::Reason::ChangedOutside;
  else if (!all_trusted) decision.reason = TagDecision::Reason::Untrusted;
  else if (same_value && !has_stamp) decision.reason = TagDecision::Reason::UnknownStart;
  else decision.reason = TagDecision::Reason::Independent;
  return decision;

}

TagFieldState TagChangeRules::Applied(const TagFieldState &state, const QStringList &file_value, const TagDecision &decision) const {

  if (decision.result != TagDecision::Result::Merge && decision.result != TagDecision::Result::Successor) return state;

  TagFieldState result = state;
  QList<QStringList> old;
  for (const TagVersion &version : decision.versions) old << version.old;
  old << state.old << file_value;
  result.old = OldValues(old, decision.value);
  // Another device offers the value already. The own version goes on only when it's the same one.
  result.own = state.own && state.known == decision.value;
  result.known = decision.value;
  result.stamp = decision.stamp;
  DropIncludedDeclined(&result);
  return result;

}

TagFieldState TagChangeRules::Edited(const TagFieldState &state, const std::optional<QStringList> &old_value, const QStringList &new_value, const SyncTimestamp &time, const QList<TagVersion> &seen) const {

  TagFieldState result = state;
  QList<QStringList> old = state.old;
  for (const TagVersion &version : seen) {
    old << version.old << version.value;
    result.stamp.Add(TrustedStamp(version.stamp));
  }
  if (old_value) old << *old_value;
  result.old = OldValues(old, new_value);
  result.stamp.Add(time);
  result.known = new_value;
  result.own = true;
  DropIncludedDeclined(&result);
  return result;

}

TagFieldState TagChangeRules::Declined(const TagFieldState &state, const QList<TagVersion> &versions) const {

  TagFieldState result = state;
  for (const TagVersion &version : versions) {
    const TagStamp stamp = TrustedStamp(version.stamp);
    if (IsDeclined(result, stamp)) continue;
    result.declined.removeIf([&stamp](const TagStamp &declined) { return stamp.Contains(declined); });
    result.declined << stamp;
  }
  return result;

}

TagFieldState TagChangeRules::Undone(const TagFieldState &before, const TagFieldState &after, const QStringList &file_value, const SyncTimestamp &time) const {

  if (before.stamp.Time(own_device_id_) == after.stamp.Time(own_device_id_)) return before;
  return Edited(after, after.known, file_value, time);

}

TagAckResult TagChangeRules::Ack(const TagFieldState &state, const TagVersion &version) const {

  const TagStamp stamp = TrustedStamp(version.stamp);
  if (IsIncluded(state, stamp, version.value)) return state.known == version.value ? TagAckResult::Applied : TagAckResult::Superseded;
  return IsDeclined(state, stamp) ? TagAckResult::Declined : TagAckResult::None;

}

TagVersion TagChangeRules::OwnVersion(const TagFieldState &state) const {

  TagVersion version;
  version.device_id = own_device_id_;
  version.value = state.known;
  version.old = state.old;
  version.stamp = state.stamp;
  return version;

}
