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

#include "tagtable/tagmultivalues.h"
#include "tagtable/tagtablemodel.h"
#include "tagchangerules.h"
#include "tagchangevalues.h"

using namespace Qt::Literals::StringLiterals;

namespace TagChangeValues {

QMap<QString, QStringList> FromTableSong(const Song &table_song) {

  static const QStringList fields = QStringList() << u"title"_s << u"artist"_s << u"album"_s << u"albumartist"_s << u"year"_s << u"genre"_s
                                                  << u"composer"_s << u"performer"_s << u"grouping"_s << u"comment"_s << u"filename"_s;
  QMap<QString, QStringList> values;
  for (const QString &field : fields) {
    const QString text = TagTableModel::FieldValue(table_song, field);
    values.insert(field, TagFieldValue::Normalize(field, TagMultiValues::Fields().contains(field) ? TagMultiValues::Split(text) : QStringList() << text));
  }
  values.insert(u"position"_s, TagFieldValue::Normalize(u"position"_s, QStringList() << TagTableModel::FieldValue(table_song, u"track"_s) << TagTableModel::FieldValue(table_song, u"disc"_s)));
  values.insert(u"lyrics"_s, TagFieldValue::Normalize(u"lyrics"_s, QStringList() << table_song.lyrics()));
  values.insert(u"synced_lyrics"_s, TagFieldValue::Normalize(u"synced_lyrics"_s, QStringList() << table_song.synced_lyrics()));
  return values;

}

bool IsSupported(const Song &song, const QString &field) {
  // The lyrics can also be stored in the database or in a file.
  if (field == "position"_L1 || field == "lyrics"_L1 || field == "synced_lyrics"_L1 || field == "filename"_L1) return true;
  // ASF files can't have several values here, but one.
  if (song.filetype() == Song::FileType::ASF && TagMultiValues::Fields().contains(field)) return true;
  return !TagMultiValues::TagKey(song.filetype(), field).isEmpty();
}

QMap<QString, QString> ToTableFields(const QString &field, const QStringList &values) {

  if (field == "position"_L1) return QMap<QString, QString>{{u"track"_s, values.value(0)}, {u"disc"_s, values.value(1)}};
  if (field == "lyrics"_L1) return QMap<QString, QString>{{u"lyrics_text"_s, values.value(0)}};
  if (field == "synced_lyrics"_L1) return QMap<QString, QString>{{u"synced_lyrics_text"_s, values.value(0)}};
  return QMap<QString, QString>{{field, values.join(TagMultiValues::Separator())}};

}

}  // namespace TagChangeValues
