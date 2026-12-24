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

#ifndef TAGTABLEMODEL_H
#define TAGTABLEMODEL_H

#include <optional>

#include <QObject>
#include <QAbstractTableModel>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariant>

#include "core/song.h"
#include "tagcover.h"

class QUndoStack;

// The songs of the tag table, one row per file, with the original and the edited tags.
// Edits go through the undo stack, so they can be undone until they are saved.
class TagTableModel : public QAbstractTableModel {
  Q_OBJECT

 public:
  explicit TagTableModel(QObject *parent = nullptr);

  enum Column {
    Column_Filename = 0,
    Column_Title,
    Column_Artist,
    Column_Album,
    Column_AlbumArtist,
    Column_Track,
    Column_Disc,
    Column_Year,
    Column_Genre,
    Column_Composer,
    Column_Performer,
    Column_Grouping,
    Column_Comment,
    Column_Lyrics,
    Column_Cover,
    Column_Length,
    Column_Bitrate,
    Column_Samplerate,
    Column_Filetype,
    Column_Path,
    // New columns are added at the end, the saved state of the table has the columns by their number.
    Column_Bpm,
    // These are hidden until they are shown with the menu of the columns.
    Column_TitleSort,
    Column_ArtistSort,
    Column_AlbumSort,
    Column_AlbumArtistSort,
    Column_ComposerSort,
    Column_PerformerSort,
    Column_Compilation,
    Column_Rating,
    ColumnCount
  };

  struct Entry {
    Song original;
    Song current;
    // The new file name without extension when the file is renamed on save, empty when it is not renamed.
    QString new_basename;
    // The changed fields which were changed in the file by something else too, saving would replace the value in the file.
    QStringList changed_in_file;
    // All text tags of the file.
    QMap<QString, QStringList> properties;
    // The changes which are not in the current song, by their field, see PartFields().
    QMap<QString, QString> pending;
  };

  struct Change {
    int row;
    QString field;
    QString value;
  };

  // The field ids of the editable columns, used in the format strings like %artist%, "filename" is the file name without extension.
  static QStringList EditableFields();
  // The editable fields which are used less often, their columns and their values in the field panel are not shown at first.
  static QStringList AdditionalFields();
  // Returns whether the file format has the field, this is only checked for the additional fields.
  static bool IsFieldSupported(const Song &song, const QString &field);
  // The fields which can be used in format strings, the editable fields and read-only ones like %bitrate%.
  static QStringList FormatFields();
  // The changes which are not a field of the table: the lyrics with their storage, the cover, the ID3v2 version and the play statistics.
  // They are changes like the fields, so they can be undone the same way, but they are not used by the converters and actions.
  static QStringList PartFields();
  // The field of a text tag which is not a field of the table. Its value is empty without a change, otherwise a "=" and the new text, which is empty when the tag is removed.
  static QString ExtendedField(const QString &key);
  // Returns the text tag of the field from ExtendedField(), empty for other fields.
  static QString ExtendedKey(const QString &field);
  static bool IsPartField(const QString &field);
  static bool IsLyricsField(const QString &field);
  static QString FieldForColumn(const int column);
  static int ColumnForField(const QString &field);
  static QString FieldTitle(const QString &field);

  static QString FieldValue(const Song &song, const QString &field);
  static void SetFieldValue(Song *song, const QString &field, const QString &value);
  // The tempo as text with at most two decimals, empty when it's not set or not valid.
  static QString BpmText(const double bpm);
  // Returns the tempo of a text, or -1 when it's not a valid tempo, the decimal separator can be a comma.
  static double ParseBpm(const QString &text);
  // The value as it's shown, different for the compilation, which is 1 or empty, and is shown as Yes or No, and the rating, which is shown as stars.
  static QString DisplayText(const QString &field, const QString &value);
  // Returns the value of a field for a text the user typed, like 1 for a compilation from Yes, or nothing when the text can't be used for the field.
  // An empty text is an empty value for all fields.
  static std::optional<QString> ValueFromText(const QString &field, const QString &text);
  // The rating as the number of stars, from 0.5 to 5, empty without a rating.
  static QString RatingText(const float rating);
  // Returns the rating for the number of stars, or -1 when it's not valid.
  static float ParseRating(const QString &text);
  static QString BaseName(const Song &song);
  static QString Extension(const Song &song);

  int rowCount(const QModelIndex &parent = QModelIndex()) const override;
  int columnCount(const QModelIndex &parent = QModelIndex()) const override;
  QVariant data(const QModelIndex &idx, const int role = Qt::DisplayRole) const override;
  QVariant headerData(const int section, const Qt::Orientation orientation, const int role = Qt::DisplayRole) const override;
  Qt::ItemFlags flags(const QModelIndex &idx) const override;
  bool setData(const QModelIndex &idx, const QVariant &value, const int role = Qt::EditRole) override;

  // The properties are the text tags of the files, in the order of the songs.
  void SetSongs(const SongList &songs, const QList<QMap<QString, QStringList>> &properties = QList<QMap<QString, QStringList>>());
  const QList<Entry> &entries() const { return entries_; }
  const Entry &entry(const int row) const { return entries_.at(row); }

  // The current value of a field, for the filename the new name when it is renamed.
  QString Value(const int row, const QString &field) const;
  // Applies the changes as one undoable step.
  void ApplyChanges(const QList<Change> &changes, const QString &description);

  // Sets the text tag for the rows as one undoable step, without a value it's removed.
  // The fields of the table which show the tag are changed too.
  void ApplyExtended(const QList<int> &rows, const QString &key, const QString &value, const QString &description);
  // The text tags of the file with the changes which are not saved, several values of a tag are separate.
  QMap<QString, QStringList> CurrentProperties(const int row) const;
  // Returns whether the text tag has a change which is not saved.
  bool IsPropertyModified(const int row, const QString &key) const;
  // The text tags which are set by hand, an empty list removes the tag.
  QMap<QString, QStringList> ExtendedChanges(const int row) const;

  // Keeps the cover for changes of the field "cover_change", and returns the value for the change. Rows with the same cover share it.
  QString AddCover(const TagCover &cover);
  // The change of the cover of the row which is not saved.
  TagCover Cover(const int row) const;

  bool IsModified(const int row) const;
  bool IsFieldModified(const int row, const QString &field) const;
  // The changed fields of the row, with the parts which are not a field of the table.
  QStringList ModifiedFields(const int row) const;
  bool HasChanges() const;
  int ModifiedCount() const;

  // Replaces the song of the row after it was saved or reloaded, its changes are cleared.
  // The changes of the fields in keep_fields are kept, like when they could not be saved.
  void ResetRow(const int row, const Song &song, const QMap<QString, QStringList> &properties = QMap<QString, QStringList>(), const QStringList &keep_fields = QStringList());
  // Replaces the original songs of the rows after their files were read again, the changed fields and the new file names are kept.
  // The undo history is kept unless one of its fields was changed in a file, undoing would bring back a value which is not in the file anymore.
  // The changed fields which were changed in the file too are marked, unless mark_changed is false.
  void RefreshRows(const QList<int> &rows, const SongList &songs, const bool mark_changed = true, const QList<QMap<QString, QStringList>> &properties = QList<QMap<QString, QStringList>>());
  // Returns whether the field has a change which is not saved, and was changed in the file too.
  bool IsChangedInFile(const int row, const QString &field) const;
  bool IsChangedInFile(const int row) const;
  int ChangedInFileCount() const;
  // Reverts all changes which are not saved, and clears the undo history.
  void DiscardChanges();

  QUndoStack *undo_stack() const { return undo_stack_; }

 private:
  friend class TagTableUndoCommand;
  // Sets the value without the undo stack, used by the undo commands.
  // Sets the values, the views are told once for each field, and not for each row, so it's also fast with thousands of files.
  void SetValuesInternal(const QList<Change> &changes);
  void SetValueInternal(const int row, const QString &field, const QString &value);
  static void SetValueInternal(Entry *e, const QString &field, const QString &value, const TagCover &cover);
  // The value of the field in the file or the collection.
  static QString OriginalValue(const Entry &e, const QString &field);
  static QString ChangedInFileText(const Entry &e, const QString &field);

  QList<Entry> entries_;
  QUndoStack *undo_stack_;
  // The covers of the changes, also of the ones which can be redone.
  QMap<QString, TagCover> covers_;
  int next_cover_;
};

#endif  // TAGTABLEMODEL_H
