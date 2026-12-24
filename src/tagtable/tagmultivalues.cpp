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

#include "tagmultivalues.h"
#include "tagtablemodel.h"

using namespace Qt::Literals::StringLiterals;

namespace {

bool HasID3v2Tag(const Song::FileType filetype) {

  switch (filetype) {
    case Song::FileType::MPEG:
    case Song::FileType::WAV:
    case Song::FileType::AIFF:
    case Song::FileType::DSF:
    case Song::FileType::DSDIFF:
    case Song::FileType::TrueAudio:
      return true;
    default:
      return false;
  }

}

}  // namespace

namespace TagMultiValues {

QString Separator() {
  return u"\\\\"_s;
}

QStringList Fields() {
  return QStringList() << u"artist"_s << u"albumartist"_s << u"genre"_s << u"composer"_s << u"performer"_s;
}

QString PropertyKey(const Song::FileType filetype, const QString &field) {

  switch (filetype) {
    // The properties of ASF files only have the first value of the author, the values of the other fields are in a different order.
    case Song::FileType::ASF:
    case Song::FileType::Unknown:
    case Song::FileType::Stream:
    case Song::FileType::CDDA:
      return QString();
    default:
      break;
  }

  if (field == "artist"_L1) return u"ARTIST"_s;
  if (field == "albumartist"_L1) return u"ALBUMARTIST"_s;
  if (field == "genre"_L1) return u"GENRE"_s;
  if (field == "composer"_L1) return u"COMPOSER"_s;
  if (field == "performer"_L1) {
    // The performer is the original artist (TOPE) in ID3v2 tags.
    if (HasID3v2Tag(filetype)) return u"ORIGINALARTIST"_s;
    switch (filetype) {
      // The tagger doesn't read or write a performer for MP4 files.
      case Song::FileType::MP4:
      case Song::FileType::ALAC:
        return QString();
      default:
        return u"PERFORMER"_s;
    }
  }
  return QString();

}

QString TagKey(const Song::FileType filetype, const QString &field) {

  if (Fields().contains(field)) return PropertyKey(filetype, field);
  if (field == "title"_L1) return u"TITLE"_s;
  if (field == "album"_L1) return u"ALBUM"_s;
  if (field == "track"_L1) return u"TRACKNUMBER"_s;
  if (field == "disc"_L1) return u"DISCNUMBER"_s;
  if (field == "year"_L1) return u"DATE"_s;
  if (field == "bpm"_L1) return u"BPM"_s;
  if (field == "comment"_L1) return u"COMMENT"_s;
  if (field == "grouping"_L1) {
    // The tagger writes the content group (TIT1) in ID3v2 tags, TagLib has it as the work.
    return HasID3v2Tag(filetype) ? u"WORK"_s : u"GROUPING"_s;
  }
  if (field == "titlesort"_L1) return u"TITLESORT"_s;
  if (field == "artistsort"_L1) return u"ARTISTSORT"_s;
  if (field == "albumsort"_L1) return u"ALBUMSORT"_s;
  if (field == "albumartistsort"_L1) return u"ALBUMARTISTSORT"_s;
  if (field == "composersort"_L1) return u"COMPOSERSORT"_s;
  if (field == "performersort"_L1) return u"PERFORMERSORT"_s;
  if (field == "compilation"_L1) return u"COMPILATION"_s;
  return QString();

}

QString FieldForTagKey(const Song::FileType filetype, const QString &key) {

  if (key.isEmpty()) return QString();
  const QStringList fields = TagTableModel::EditableFields();
  for (const QString &field : fields) {
    if (TagKey(filetype, field) == key) return field;
  }
  return QString();

}

QStringList Split(const QString &value) {

  QStringList values;
  const QStringList parts = value.split(Separator());
  for (const QString &part : parts) {
    if (!part.isEmpty()) values << part;
  }
  return values;

}

void ApplyProperties(const QMap<QString, QStringList> &properties, Song *song) {

  const QStringList fields = Fields();
  for (const QString &field : fields) {
    const QString key = PropertyKey(song->filetype(), field);
    if (key.isEmpty()) continue;
    const QStringList values = properties.value(key);
    if (values.count() < 2) continue;
    // Only when the properties are the values the song has from the tagger, which joins them with a space, a comma or a slash (TagLib 2), or takes the first value.
    const QString value = TagTableModel::FieldValue(*song, field);
    if (value != values.join(u' ') && value != values.join(u", "_s) && value != values.join(u" / "_s) && value != values.first()) continue;
    TagTableModel::SetFieldValue(song, field, values.join(Separator()));
  }

}

void Unjoin(Song *song) {

  const QStringList fields = Fields();
  for (const QString &field : fields) {
    const QString value = TagTableModel::FieldValue(*song, field);
    if (value.contains(Separator())) {
      TagTableModel::SetFieldValue(song, field, Split(value).join(u' '));
    }
  }

}

bool UpdateProperties(const Song &current, const QStringList &changed_fields, const QMap<QString, QStringList> &properties_before, QMap<QString, QStringList> *properties) {

  bool changed = false;
  const QStringList fields = Fields();
  for (const QString &field : fields) {
    const QString key = PropertyKey(current.filetype(), field);
    if (key.isEmpty()) continue;
    // An unchanged text with the separator which is one value in the file stays one value.
    const QStringList values = changed_fields.contains(field) ? Split(TagTableModel::FieldValue(current, field)) : properties_before.value(key);
    // A single value or an empty field was written with the other fields already.
    if (values.count() < 2) continue;
    if (properties->value(key) == values) continue;
    properties->insert(key, values);
    changed = true;
  }
  return changed;

}

void ApplyBpm(const QMap<QString, QStringList> &properties, Song *song) {

  if (song->bpm() > 0) return;
  const QStringList values = properties.value(u"BPM"_s);
  if (!values.isEmpty()) TagTableModel::SetFieldValue(song, u"bpm"_s, values.first());

}

bool UpdateBpm(const Song &current, const QStringList &changed_fields, QMap<QString, QStringList> *properties) {

  if (!changed_fields.contains(u"bpm"_s)) return false;

  QString value = TagTableModel::FieldValue(current, u"bpm"_s);
  if (value.isEmpty()) return properties->remove(u"BPM"_s) > 0;

  // MP4 files can only have a whole number.
  if (current.filetype() == Song::FileType::MP4 || current.filetype() == Song::FileType::ALAC) {
    value = QString::number(qRound(static_cast<double>(current.bpm())));
  }
  properties->insert(u"BPM"_s, QStringList() << value);
  return true;

}

}  // namespace TagMultiValues
