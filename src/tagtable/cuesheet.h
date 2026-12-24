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

#ifndef CUESHEET_H
#define CUESHEET_H

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// The text of a CUE sheet with the values which can be edited, everything else, like the files, the indices and other comments, is kept as it is.
// The values are the ones CueParser reads.
class CueSheet {
 public:
  explicit CueSheet() = default;

  enum class Field {
    Title,
    Performer,
    Composer,
    Genre,
    Date,
    // Only for the album.
    Disc
  };

  // Returns an error, or an empty string.
  QString Load(const QString &filename);
  // Doesn't replace a CUE sheet which was changed by something else since it was loaded.
  // A CUE sheet in another encoding is saved as UTF-8 with a byte order mark, so all characters can be written.
  // Returns an error, or an empty string.
  QString Save();

  const QString &filename() const { return filename_; }
  // Whether it's in another encoding than UTF-8.
  bool converted() const { return converted_; }
  bool HasSameText(const CueSheet &other) const { return lines_ == other.lines_; }

  int track_count() const;
  // The text after TRACK, like "01".
  QString TrackNumber(const int track) const;
  // The first number of the values is the track, starting with 0, or kAlbum for the values of the album.
  static constexpr int kAlbum = -1;
  QString Value(const int track, const Field field) const;
  // An empty value removes the line. Quotes can't be written in a CUE sheet, they are replaced.
  void SetValue(const int track, const Field field, const QString &value);

 private:
  struct Section {
    qsizetype begin = 0;
    qsizetype end = 0;
  };

  void SetData(const QByteArray &data);
  QByteArray Data() const;
  QList<qsizetype> TrackLines() const;
  Section SectionOf(const int track) const;
  static bool IsField(const QStringList &parts, const Field field, const bool album);
  static QString FieldLine(const Field field, const QString &value);

  QString filename_;
  QByteArray data_;
  // With their line endings.
  QStringList lines_;
  QString line_ending_;
  bool byte_order_mark_ = false;
  bool converted_ = false;
};

#endif  // CUESHEET_H
