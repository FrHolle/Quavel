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

#ifndef TAGMULTIVALUES_H
#define TAGMULTIVALUES_H

#include <QMap>
#include <QString>
#include <QStringList>

#include "core/song.h"

// Fields of the tag table which can have several values in the file, like two ARTIST fields in a Vorbis comment or a TPE1 frame with two strings in ID3v2.4.
// The song only has one text for a field, TagLib joins the values with a space or a comma, or the tagger takes only the first value.
// In the tag table the values are joined with the separator \\ like in Mp3tag and in the extended tags, a value with the separator is written as several values again.
namespace TagMultiValues {

QString Separator();

// The fields of the tag table which can have several values: artist, album artist, genre, composer and performer.
QStringList Fields();

// The key of the field in the property map of TagLib for the file type, empty when the values of the field can't be written separately for the file type.
QString PropertyKey(const Song::FileType filetype, const QString &field);

// The key of any field of the tag table in the property map of TagLib for the file type, empty when it's not known.
QString TagKey(const Song::FileType filetype, const QString &field);

// The field of the tag table which shows the key of the property map, empty when none does.
QString FieldForTagKey(const Song::FileType filetype, const QString &key);

// The values of a text of the tag table, the empty values are left out.
QStringList Split(const QString &value);

// Joins the values of the fields with several values from the property map of the file with the separator, when they are the values TagLib or the tagger read for the song.
void ApplyProperties(const QMap<QString, QStringList> &properties, Song *song);

// The text of the fields with the separator as the tagger reads it, so the song can be read from the file again or used outside the tag table.
void Unjoin(Song *song);

// Sets the fields with several values in the property map of the file after the other fields were saved, which writes them as one text, returns whether the property map was changed.
// For a field in changed_fields the values of the song of the tag table are used, else the values the file had before saving.
bool UpdateProperties(const Song &current, const QStringList &changed_fields, const QMap<QString, QStringList> &properties_before, QMap<QString, QStringList> *properties);

// The tagger reads the BPM, but not for all file types, and doesn't write it, so the tag table uses the property map of the file.
void ApplyBpm(const QMap<QString, QStringList> &properties, Song *song);

// Sets or removes the BPM in the property map of the file when it was changed, returns whether the property map was changed.
bool UpdateBpm(const Song &current, const QStringList &changed_fields, QMap<QString, QStringList> *properties);

}  // namespace TagMultiValues

#endif  // TAGMULTIVALUES_H
