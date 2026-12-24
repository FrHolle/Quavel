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

#ifndef CUESHEETDIALOG_H
#define CUESHEETDIALOG_H

#include <QDialog>
#include <QList>
#include <QString>

#include "cuesheet.h"

class QLineEdit;
class QTableWidget;

// Edits the tags of the tracks of a CUE sheet, they are in the CUE sheet and not in the audio file the tracks share.
class CueSheetDialog : public QDialog {
  Q_OBJECT

 public:
  // track_number is the track which is selected first.
  explicit CueSheetDialog(const CueSheet &cue_sheet, const int track_number = -1, QWidget *parent = nullptr);

  enum Column {
    Column_Track = 0,
    Column_Title,
    Column_Performer,
    Column_Composer,
    Column_Genre,
    Column_Date,
    ColumnCount
  };

  bool HasChanges() const;

 public Q_SLOTS:
  void accept() override;
  void reject() override;

 Q_SIGNALS:
  void Saved(const QString &filename);

 private:
  // The CUE sheet with the values of the dialog.
  CueSheet CurrentCueSheet() const;

  struct AlbumField {
    CueSheet::Field field;
    QLineEdit *line_edit;
  };

  const CueSheet cue_sheet_;
  QList<AlbumField> album_fields_;
  QTableWidget *table_;
};

#endif  // CUESHEETDIALOG_H
