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

#include "tagtablemodel.h"
#include "tagformatparser.h"
#include "utilities/strutils.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QSet>
#include <QMap>
#include <QFileInfo>
#include <QUrl>
#include <QColor>
#include <QBrush>
#include <QFont>
#include <QUndoStack>
#include <QUndoCommand>

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr double kMaxBpm = 999.0;
constexpr double kMaxStars = 5.0;

struct FieldChange {
  int row;
  QString field;
  QString old_value;
  QString new_value;
};

QString ChangedInFileText(const QString &title, const QString &file_value) {

  if (file_value.isEmpty()) return TagTableModel::tr("%1 was changed in the file too, it's empty there now. Saving writes the value from the table.").arg(title);
  return TagTableModel::tr("%1 was changed in the file too, it's \"%2\" there now. Saving writes the value from the table.").arg(title, file_value.left(200));

}

}  // namespace

class TagTableUndoCommand : public QUndoCommand {
 public:
  TagTableUndoCommand(TagTableModel *model, const QList<FieldChange> &changes, const QString &text) : QUndoCommand(text), model_(model), changes_(changes) {}

  void undo() override {
    QList<TagTableModel::Change> values;
    values.reserve(changes_.count());
    for (qsizetype i = changes_.count() - 1; i >= 0; --i) {
      const FieldChange &change = changes_.at(i);
      values << TagTableModel::Change{change.row, change.field, change.old_value};
    }
    model_->SetValuesInternal(values);
  }

  void redo() override {
    QList<TagTableModel::Change> values;
    values.reserve(changes_.count());
    for (const FieldChange &change : std::as_const(changes_)) values << TagTableModel::Change{change.row, change.field, change.new_value};
    model_->SetValuesInternal(values);
  }

  const QList<FieldChange> &changes() const { return changes_; }

 private:
  TagTableModel *model_;
  QList<FieldChange> changes_;
};

TagTableModel::TagTableModel(QObject *parent) : QAbstractTableModel(parent), undo_stack_(new QUndoStack(this)) {}

QStringList TagTableModel::EditableFields() {

  // Used for every row and field, so it's only created once.
  static const QStringList fields = QStringList() << u"filename"_s
                                                  << u"title"_s
                                                  << u"artist"_s
                                                  << u"album"_s
                                                  << u"albumartist"_s
                                                  << u"track"_s
                                                  << u"disc"_s
                                                  << u"year"_s
                                                  << u"genre"_s
                                                  << u"bpm"_s
                                                  << u"composer"_s
                                                  << u"performer"_s
                                                  << u"grouping"_s
                                                  << u"comment"_s
                                                  << AdditionalFields();
  return fields;

}

QStringList TagTableModel::AdditionalFields() {

  return QStringList() << u"titlesort"_s
                       << u"artistsort"_s
                       << u"albumsort"_s
                       << u"albumartistsort"_s
                       << u"composersort"_s
                       << u"performersort"_s
                       << u"compilation"_s
                       << u"rating"_s;

}

bool TagTableModel::IsFieldSupported(const Song &song, const QString &field) {

  if (field == "titlesort"_L1) return song.titlesort_supported();
  if (field == "artistsort"_L1) return song.artistsort_supported();
  if (field == "albumsort"_L1) return song.albumsort_supported();
  if (field == "albumartistsort"_L1) return song.albumartistsort_supported();
  if (field == "composersort"_L1) return song.composersort_supported();
  if (field == "performersort"_L1) return song.performersort_supported();
  if (field == "compilation"_L1) return song.compilation_supported();
  if (field == "rating"_L1) return song.rating_supported();
  return true;

}

QStringList TagTableModel::FormatFields() {

  return EditableFields() << u"length"_s << u"bitrate"_s << u"samplerate"_s << u"filetype"_s << u"extension"_s;

}

QString TagTableModel::FieldForColumn(const int column) {

  switch (column) {
    case Column_Filename: return u"filename"_s;
    case Column_Title: return u"title"_s;
    case Column_Artist: return u"artist"_s;
    case Column_Album: return u"album"_s;
    case Column_AlbumArtist: return u"albumartist"_s;
    case Column_Track: return u"track"_s;
    case Column_Disc: return u"disc"_s;
    case Column_Year: return u"year"_s;
    case Column_Genre: return u"genre"_s;
    case Column_Composer: return u"composer"_s;
    case Column_Performer: return u"performer"_s;
    case Column_Grouping: return u"grouping"_s;
    case Column_Comment: return u"comment"_s;
    case Column_Lyrics: return u"lyrics"_s;
    case Column_Cover: return u"cover"_s;
    case Column_Length: return u"length"_s;
    case Column_Bitrate: return u"bitrate"_s;
    case Column_Samplerate: return u"samplerate"_s;
    case Column_Filetype: return u"filetype"_s;
    case Column_Path: return u"path"_s;
    case Column_Bpm: return u"bpm"_s;
    case Column_TitleSort: return u"titlesort"_s;
    case Column_ArtistSort: return u"artistsort"_s;
    case Column_AlbumSort: return u"albumsort"_s;
    case Column_AlbumArtistSort: return u"albumartistsort"_s;
    case Column_ComposerSort: return u"composersort"_s;
    case Column_PerformerSort: return u"performersort"_s;
    case Column_Compilation: return u"compilation"_s;
    case Column_Rating: return u"rating"_s;
    default: return QString();
  }

}

int TagTableModel::ColumnForField(const QString &field) {

  for (int column = 0; column < ColumnCount; ++column) {
    if (FieldForColumn(column) == field) return column;
  }
  return -1;

}

QString TagTableModel::FieldTitle(const QString &field) {

  if (field == "filename"_L1) return tr("Filename");
  if (field == "title"_L1) return tr("Title");
  if (field == "artist"_L1) return tr("Artist");
  if (field == "album"_L1) return tr("Album");
  if (field == "albumartist"_L1) return tr("Album artist");
  if (field == "track"_L1) return tr("Track");
  if (field == "disc"_L1) return tr("Disc");
  if (field == "year"_L1) return tr("Year");
  if (field == "genre"_L1) return tr("Genre");
  if (field == "composer"_L1) return tr("Composer");
  if (field == "performer"_L1) return tr("Performer");
  if (field == "grouping"_L1) return tr("Grouping");
  if (field == "comment"_L1) return tr("Comment");
  if (field == "lyrics"_L1) return tr("Lyrics");
  if (field == "cover"_L1) return tr("Cover");
  if (field == "length"_L1) return tr("Length");
  if (field == "bitrate"_L1) return tr("Bit rate");
  if (field == "samplerate"_L1) return tr("Sample rate");
  if (field == "filetype"_L1) return tr("File type");
  if (field == "path"_L1) return tr("Path");
  if (field == "extension"_L1) return tr("Extension");
  if (field == "bpm"_L1) return tr("BPM");
  if (field == "titlesort"_L1) return tr("Title sort");
  if (field == "artistsort"_L1) return tr("Artist sort");
  if (field == "albumsort"_L1) return tr("Album sort");
  if (field == "albumartistsort"_L1) return tr("Album artist sort");
  if (field == "composersort"_L1) return tr("Composer sort");
  if (field == "performersort"_L1) return tr("Performer sort");
  if (field == "compilation"_L1) return tr("Compilation");
  if (field == "rating"_L1) return tr("Rating");
  return field;

}

QString TagTableModel::BpmText(const double bpm) {

  if (!std::isfinite(bpm) || bpm <= 0.0) return QString();
  const double rounded = std::round(bpm * 100.0) / 100.0;
  if (rounded <= 0.0) return QString();
  // Not the general format, which would write large values with an exponent.
  QString text = QString::number(rounded, 'f', 2);
  while (text.endsWith(u'0')) text.chop(1);
  if (text.endsWith(u'.')) text.chop(1);
  return text;

}

double TagTableModel::ParseBpm(const QString &text) {

  bool ok = false;
  const double bpm = QString(text).replace(u',', u'.').trimmed().toDouble(&ok);
  return ok && std::isfinite(bpm) && bpm > 0.0 && bpm <= kMaxBpm ? bpm : -1.0;

}

QString TagTableModel::RatingText(const float rating) {

  // BpmText() writes the number with at most two decimals.
  return rating > 0.0F && rating <= 1.0F ? BpmText(static_cast<double>(rating) * kMaxStars) : QString();

}

float TagTableModel::ParseRating(const QString &text) {

  const double stars = ParseBpm(text);
  return stars > 0.0 && stars <= kMaxStars ? static_cast<float>(stars / kMaxStars) : -1.0F;

}

QString TagTableModel::DisplayText(const QString &field, const QString &value) {

  if (field == "compilation"_L1) return value.isEmpty() ? tr("No") : tr("Yes");
  if (field == "rating"_L1 && !value.isEmpty()) {
    const int half_stars = qRound(static_cast<double>(ParseRating(value)) * kMaxStars * 2);
    QString text(half_stars / 2, QChar(0x2605));
    if (half_stars % 2 == 1) text += QChar(0x00BD);
    return text;
  }
  return value;

}

std::optional<QString> TagTableModel::ValueFromText(const QString &field, const QString &text) {

  if (text.isEmpty()) return QString();

  if (field == "compilation"_L1) {
    const QString trimmed = text.trimmed();
    const auto is = [&trimmed](const QString &other) { return trimmed.compare(other, Qt::CaseInsensitive) == 0; };
    if (is(u"1"_s) || is(u"yes"_s) || is(tr("Yes"))) return u"1"_s;
    if (trimmed.isEmpty() || is(u"0"_s) || is(u"no"_s) || is(tr("No"))) return QString();
    return std::nullopt;
  }

  if (field == "rating"_L1) {
    // No stars are no rating.
    bool ok = false;
    if (text.trimmed().toDouble(&ok) == 0.0 && ok) return QString();
    // Also the stars as they are shown.
    if (text.contains(QChar(0x2605)) || text.contains(QChar(0x00BD))) {
      const double stars = static_cast<double>(text.count(QChar(0x2605))) + (text.contains(QChar(0x00BD)) ? 0.5 : 0.0);
      return stars <= kMaxStars ? std::optional<QString>(BpmText(stars)) : std::nullopt;
    }
    const QString rating = RatingText(ParseRating(text));
    return rating.isEmpty() ? std::nullopt : std::optional<QString>(rating);
  }

  if (field == "track"_L1 || field == "disc"_L1 || field == "year"_L1 || field == "bpm"_L1) {
    // A text which is not a number would leave the field empty.
    Song song;
    SetFieldValue(&song, field, text);
    if (FieldValue(song, field).isEmpty()) return std::nullopt;
  }
  return text;

}

QString TagTableModel::BaseName(const Song &song) {

  const QFileInfo fileinfo(song.url().toLocalFile());
  const QString suffix = fileinfo.suffix();
  const QString filename = fileinfo.fileName();
  return suffix.isEmpty() ? filename : filename.left(filename.length() - suffix.length() - 1);

}

QString TagTableModel::Extension(const Song &song) {

  return QFileInfo(song.url().toLocalFile()).suffix();

}

QString TagTableModel::FieldValue(const Song &song, const QString &field) {

  const auto number = [](const int value) { return value > 0 ? QString::number(value) : QString(); };

  if (field == "filename"_L1) return BaseName(song);
  if (field == "title"_L1) return song.title();
  if (field == "artist"_L1) return song.artist();
  if (field == "album"_L1) return song.album();
  if (field == "albumartist"_L1) return song.albumartist();
  if (field == "track"_L1) return number(song.track());
  if (field == "disc"_L1) return number(song.disc());
  if (field == "year"_L1) return number(song.year());
  if (field == "genre"_L1) return song.genre();
  if (field == "bpm"_L1) return BpmText(static_cast<double>(song.bpm()));
  if (field == "composer"_L1) return song.composer();
  if (field == "performer"_L1) return song.performer();
  if (field == "grouping"_L1) return song.grouping();
  if (field == "comment"_L1) return song.comment();
  if (field == "titlesort"_L1) return song.titlesort();
  if (field == "artistsort"_L1) return song.artistsort();
  if (field == "albumsort"_L1) return song.albumsort();
  if (field == "albumartistsort"_L1) return song.albumartistsort();
  if (field == "composersort"_L1) return song.composersort();
  if (field == "performersort"_L1) return song.performersort();
  if (field == "compilation"_L1) return song.compilation() ? u"1"_s : QString();
  if (field == "rating"_L1) return RatingText(song.rating());
  if (field == "length"_L1) return song.PrettyLength();
  if (field == "bitrate"_L1) return number(song.bitrate());
  if (field == "samplerate"_L1) return number(song.samplerate());
  if (field == "filetype"_L1) return song.TextForFiletype();
  if (field == "extension"_L1) return Extension(song);
  if (field == "path"_L1) return QFileInfo(song.url().toLocalFile()).path();
  return QString();

}

void TagTableModel::SetFieldValue(Song *song, const QString &field, const QString &value) {

  const auto number = [&value]() {
    bool ok = false;
    // Values like "3/12" for the track are cut at the slash.
    const int n = value.section(u'/', 0, 0).trimmed().toInt(&ok);
    return ok && n > 0 ? n : -1;
  };

  if (field == "title"_L1) song->set_title(value);
  else if (field == "artist"_L1) song->set_artist(value);
  else if (field == "album"_L1) song->set_album(value);
  else if (field == "albumartist"_L1) song->set_albumartist(value);
  else if (field == "track"_L1) song->set_track(number());
  else if (field == "disc"_L1) song->set_disc(number());
  else if (field == "year"_L1) song->set_year(number());
  else if (field == "genre"_L1) song->set_genre(value);
  else if (field == "bpm"_L1) song->set_bpm(static_cast<float>(ParseBpm(value)));
  else if (field == "composer"_L1) song->set_composer(value);
  else if (field == "performer"_L1) song->set_performer(value);
  else if (field == "grouping"_L1) song->set_grouping(value);
  else if (field == "comment"_L1) song->set_comment(value);
  else if (field == "titlesort"_L1) song->set_titlesort(value);
  else if (field == "artistsort"_L1) song->set_artistsort(value);
  else if (field == "albumsort"_L1) song->set_albumsort(value);
  else if (field == "albumartistsort"_L1) song->set_albumartistsort(value);
  else if (field == "composersort"_L1) song->set_composersort(value);
  else if (field == "performersort"_L1) song->set_performersort(value);
  else if (field == "compilation"_L1) song->set_compilation(!ValueFromText(field, value).value_or(QString()).isEmpty());
  else if (field == "rating"_L1) song->set_rating(ParseRating(value));

}

int TagTableModel::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : static_cast<int>(entries_.count());
}

int TagTableModel::columnCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : ColumnCount;
}

QString TagTableModel::Value(const int row, const QString &field) const {

  if (row < 0 || row >= entries_.count()) return QString();
  const Entry &e = entries_.at(row);
  if (field == "filename"_L1 && !e.new_basename.isEmpty()) return e.new_basename;
  return FieldValue(e.current, field);

}

QVariant TagTableModel::data(const QModelIndex &idx, const int role) const {

  if (!idx.isValid() || idx.row() >= entries_.count()) return QVariant();

  const Entry &e = entries_.at(idx.row());
  const QString field = FieldForColumn(idx.column());

  switch (role) {
    case Qt::DisplayRole:
    case Qt::EditRole:{
      if (idx.column() == Column_Lyrics) {
        QStringList kinds;
        if (!e.current.lyrics().isEmpty()) kinds << tr("Text");
        if (!e.current.synced_lyrics().isEmpty()) kinds << tr("Synced");
        return kinds.join(u", "_s);
      }
      if (idx.column() == Column_Cover) {
        return e.current.art_embedded() ? tr("Embedded") : QString();
      }
      if (idx.column() == Column_Filename && role == Qt::DisplayRole) {
        return QString(Value(idx.row(), field) + u'.' + Extension(e.current));
      }
      if (idx.column() == Column_Compilation || (idx.column() == Column_Rating && role == Qt::DisplayRole)) {
        return IsFieldSupported(e.current, field) ? DisplayText(field, Value(idx.row(), field)) : QString();
      }
      return Value(idx.row(), field);
    }
    case Qt::ToolTipRole:
      if (!IsFieldSupported(e.current, field)) return tr("Files of this format don't have this field.");
      if (IsChangedInFile(idx.row(), field)) return Utilities::PlainTextForRichWidget(ChangedInFileText(FieldTitle(field), FieldValue(e.original, field)));
      if (idx.column() == Column_Lyrics && !e.current.lyrics().isEmpty()) return Utilities::PlainTextForRichWidget(e.current.lyrics().left(500));
      if (idx.column() == Column_Filename || idx.column() == Column_Path) return Utilities::PlainTextForRichWidget(e.current.url().toLocalFile());
      return QVariant();
    case Qt::FontRole:
      if (IsFieldModified(idx.row(), field)) {
        QFont font;
        font.setBold(true);
        return font;
      }
      return QVariant();
    case Qt::ForegroundRole:
      if (IsFieldModified(idx.row(), field)) return QBrush(QColor(0xC0, 0x30, 0x30));
      return QVariant();
    case Qt::TextAlignmentRole:
      if (idx.column() == Column_Track || idx.column() == Column_Disc || idx.column() == Column_Year || idx.column() == Column_Bpm || idx.column() == Column_Bitrate || idx.column() == Column_Samplerate || idx.column() == Column_Length) {
        return QVariant(Qt::AlignRight | Qt::AlignVCenter);
      }
      return QVariant();
    default:
      return QVariant();
  }

}

QVariant TagTableModel::headerData(const int section, const Qt::Orientation orientation, const int role) const {

  if (role == Qt::ToolTipRole && orientation == Qt::Vertical && IsChangedInFile(section)) {
    QStringList texts;
    const QStringList fields = EditableFields();
    for (const QString &field : fields) {
      if (IsChangedInFile(section, field)) texts << ChangedInFileText(FieldTitle(field), FieldValue(entries_.at(section).original, field));
    }
    return Utilities::PlainTextForRichWidget(texts.join(u'\n'));
  }
  if (role != Qt::DisplayRole) return QVariant();
  if (orientation == Qt::Vertical) {
    if (IsChangedInFile(section)) return u"! %1"_s.arg(section + 1);
    if (section >= 0 && section < entries_.count() && IsModified(section)) return u"* %1"_s.arg(section + 1);
    return section + 1;
  }
  return FieldTitle(FieldForColumn(section));

}

Qt::ItemFlags TagTableModel::flags(const QModelIndex &idx) const {

  Qt::ItemFlags f = QAbstractTableModel::flags(idx);
  const QString field = FieldForColumn(idx.column());
  if (idx.isValid() && idx.row() < entries_.count() && EditableFields().contains(field) && IsFieldSupported(entries_.at(idx.row()).current, field)) {
    f |= Qt::ItemIsEditable;
  }
  return f;

}

bool TagTableModel::setData(const QModelIndex &idx, const QVariant &value, const int role) {

  if (role != Qt::EditRole || !idx.isValid()) return false;
  const QString field = FieldForColumn(idx.column());
  if (!EditableFields().contains(field)) return false;
  // A text which can't be used clears a field with a number.
  const QString new_value = ValueFromText(field, value.toString()).value_or(QString());
  if (Value(idx.row(), field) == new_value) return false;
  ApplyChanges(QList<Change>() << Change{idx.row(), field, new_value}, tr("Edit %1").arg(FieldTitle(field)));
  return true;

}

void TagTableModel::SetSongs(const SongList &songs) {

  beginResetModel();
  entries_.clear();
  for (const Song &song : songs) {
    entries_ << Entry{song, song, QString(), QStringList()};
  }
  undo_stack_->clear();
  endResetModel();

}

void TagTableModel::ApplyChanges(const QList<Change> &changes, const QString &description) {

  QList<FieldChange> field_changes;
  for (const Change &change : changes) {
    if (change.row < 0 || change.row >= entries_.count()) continue;
    if (!EditableFields().contains(change.field)) continue;
    if (!IsFieldSupported(entries_.at(change.row).current, change.field)) continue;
    QString new_value = change.value;
    // The compilation and the rating always have the same text for the same value.
    if (change.field == "compilation"_L1 || change.field == "rating"_L1) new_value = ValueFromText(change.field, new_value).value_or(QString());
    if (change.field == "filename"_L1) {
      // The file is renamed within its directory when saving, so a name must not contain a path like "../x".
      new_value = TagFormatParser::SanitizeFilename(new_value, TagFormatParser::LoadFilenameCharacters());
      if (new_value.isEmpty()) continue;
    }
    const QString old_value = Value(change.row, change.field);
    if (old_value == new_value) continue;
    field_changes << FieldChange{change.row, change.field, old_value, new_value};
  }
  if (field_changes.isEmpty()) return;

  undo_stack_->push(new TagTableUndoCommand(this, field_changes, description));

}

void TagTableModel::SetValuesInternal(const QList<Change> &changes) {

  // The first and the last changed row of each field.
  QMap<int, std::pair<int, int>> columns;
  int first_row = -1;
  int last_row = -1;
  for (const Change &change : changes) {
    if (change.row < 0 || change.row >= entries_.count()) continue;
    SetValueInternal(change.row, change.field, change.value);
    const int column = ColumnForField(change.field);
    if (!columns.contains(column)) columns.insert(column, std::make_pair(change.row, change.row));
    std::pair<int, int> &rows = columns[column];
    rows.first = qMin(rows.first, change.row);
    rows.second = qMax(rows.second, change.row);
    first_row = first_row == -1 ? change.row : qMin(first_row, change.row);
    last_row = qMax(last_row, change.row);
  }
  if (first_row == -1) return;

  for (QMap<int, std::pair<int, int>>::const_iterator it = columns.constBegin(); it != columns.constEnd(); ++it) {
    Q_EMIT dataChanged(index(it.value().first, it.key()), index(it.value().second, it.key()));
  }
  Q_EMIT headerDataChanged(Qt::Vertical, first_row, last_row);

}

void TagTableModel::SetValueInternal(const int row, const QString &field, const QString &value) {

  Entry &e = entries_[row];
  if (field == "filename"_L1) {
    e.new_basename = value == BaseName(e.original) ? QString() : value;
  }
  else {
    SetFieldValue(&e.current, field, value);
  }

}

bool TagTableModel::IsFieldModified(const int row, const QString &field) const {

  if (row < 0 || row >= entries_.count()) return false;
  const Entry &e = entries_.at(row);
  if (field == "filename"_L1) return !e.new_basename.isEmpty();
  if (!EditableFields().contains(field)) return false;
  return FieldValue(e.original, field) != FieldValue(e.current, field);

}

bool TagTableModel::IsModified(const int row) const {

  if (row < 0 || row >= entries_.count()) return false;
  const Entry &e = entries_.at(row);
  if (!e.new_basename.isEmpty()) return true;
  const Song &a = e.original;
  const Song &b = e.current;
  // Most files have the same texts, comparing them doesn't create any strings.
  if (a.title() != b.title() || a.artist() != b.artist() || a.album() != b.album() || a.albumartist() != b.albumartist() || a.genre() != b.genre() || a.composer() != b.composer() || a.performer() != b.performer() || a.grouping() != b.grouping() || a.comment() != b.comment()) return true;
  if (a.titlesort() != b.titlesort() || a.artistsort() != b.artistsort() || a.albumsort() != b.albumsort() || a.albumartistsort() != b.albumartistsort() || a.composersort() != b.composersort() || a.performersort() != b.performersort()) return true;
  if (a.compilation() != b.compilation()) return true;
  // A different number can have the same text, like no number.
  const auto number_modified = [&a, &b](const QString &field, const bool different) { return different && FieldValue(a, field) != FieldValue(b, field); };
  return number_modified(u"track"_s, a.track() != b.track()) || number_modified(u"disc"_s, a.disc() != b.disc()) || number_modified(u"year"_s, a.year() != b.year()) || number_modified(u"bpm"_s, a.bpm() != b.bpm()) || number_modified(u"rating"_s, a.rating() != b.rating());

}

bool TagTableModel::HasChanges() const {

  for (int row = 0; row < entries_.count(); ++row) {
    if (IsModified(row)) return true;
  }
  return false;

}

int TagTableModel::ModifiedCount() const {

  int count = 0;
  for (int row = 0; row < entries_.count(); ++row) {
    if (IsModified(row)) ++count;
  }
  return count;

}

void TagTableModel::ResetRow(const int row, const Song &song) {

  if (row < 0 || row >= entries_.count()) return;
  entries_[row] = Entry{song, song, QString(), QStringList()};
  Q_EMIT dataChanged(index(row, 0), index(row, ColumnCount - 1));
  Q_EMIT headerDataChanged(Qt::Vertical, row, row);

}

void TagTableModel::RefreshRows(const QList<int> &rows, const SongList &songs, const bool mark_changed) {

  QStringList tag_fields = EditableFields();
  tag_fields.removeAll(u"filename"_s);

  int first_row = -1;
  int last_row = -1;
  QSet<std::pair<int, QString>> file_changes;
  for (qsizetype i = 0; i < rows.count() && i < songs.count(); ++i) {
    const int row = rows.at(i);
    if (row < 0 || row >= entries_.count()) continue;
    Entry &e = entries_[row];
    const Song &song = songs.at(i);
    // The file can have another name when it was renamed back.
    if (BaseName(song) != BaseName(e.original)) file_changes.insert(std::make_pair(row, u"filename"_s));
    Entry refreshed{song, song, e.new_basename == BaseName(song) ? QString() : e.new_basename, QStringList()};
    for (const QString &field : std::as_const(tag_fields)) {
      const bool changed_in_file = FieldValue(song, field) != FieldValue(e.original, field);
      if (changed_in_file) file_changes.insert(std::make_pair(row, field));
      if (!IsFieldModified(row, field)) continue;
      SetFieldValue(&refreshed.current, field, FieldValue(e.current, field));
      if ((changed_in_file && mark_changed) || e.changed_in_file.contains(field)) refreshed.changed_in_file << field;
    }
    e = refreshed;
    first_row = first_row == -1 ? row : qMin(first_row, row);
    last_row = qMax(last_row, row);
  }
  if (first_row != -1) {
    Q_EMIT dataChanged(index(first_row, 0), index(last_row, ColumnCount - 1));
    Q_EMIT headerDataChanged(Qt::Vertical, first_row, last_row);
  }

  if (file_changes.isEmpty()) return;
  for (int i = 0; i < undo_stack_->count(); ++i) {
    const QList<FieldChange> &changes = static_cast<const TagTableUndoCommand*>(undo_stack_->command(i))->changes();
    if (std::any_of(changes.begin(), changes.end(), [&file_changes](const FieldChange &change) { return file_changes.contains(std::make_pair(change.row, change.field)); })) {
      undo_stack_->clear();
      return;
    }
  }

}

bool TagTableModel::IsChangedInFile(const int row, const QString &field) const {
  return row >= 0 && row < entries_.count() && entries_.at(row).changed_in_file.contains(field) && IsFieldModified(row, field);
}

bool TagTableModel::IsChangedInFile(const int row) const {

  if (row < 0 || row >= entries_.count()) return false;
  const QStringList &fields = entries_.at(row).changed_in_file;
  return std::any_of(fields.begin(), fields.end(), [this, row](const QString &field) { return IsFieldModified(row, field); });

}

int TagTableModel::ChangedInFileCount() const {

  int count = 0;
  for (int row = 0; row < entries_.count(); ++row) {
    if (IsChangedInFile(row)) ++count;
  }
  return count;

}

void TagTableModel::DiscardChanges() {

  // Not with the undo history, after saving some of the files failed it also has the changes of the files which were saved.
  // The views are told once, and not for each row.
  bool changed = false;
  for (int row = 0; row < entries_.count(); ++row) {
    if (!IsModified(row)) continue;
    const Song song = entries_.at(row).original;
    entries_[row] = Entry{song, song, QString(), QStringList()};
    changed = true;
  }
  if (changed) {
    Q_EMIT dataChanged(index(0, 0), index(rowCount() - 1, ColumnCount - 1));
    Q_EMIT headerDataChanged(Qt::Vertical, 0, rowCount() - 1);
  }
  undo_stack_->clear();

}
