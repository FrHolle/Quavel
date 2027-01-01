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

#ifndef TAGCHANGEVALUES_H
#define TAGCHANGEVALUES_H

#include <QMap>
#include <QString>
#include <QStringList>
#include <QUrl>

#include "core/song.h"

// A value of another device that the tag table has to set in a file. here is the value the user decided it for.
struct TagChangeEdit {
  QUrl url;
  QString field;
  QStringList here;
  QStringList value;
};

// The fields of a song as the sync of the tag changes compares them (docs/sync-tags-format-v1.md), from the values the tag table has.
namespace TagChangeValues {

// Normalized values by field. table_song has several values of a field joined with the separator of the tag table.
QMap<QString, QStringList> FromTableSong(const Song &table_song);

// Whether the file format has the field on this computer.
bool IsSupported(const Song &song, const QString &field);

// The fields of the tag table with the text to set for a value, two for the position.
QMap<QString, QString> ToTableFields(const QString &field, const QStringList &values);

}  // namespace TagChangeValues

#endif  // TAGCHANGEVALUES_H
