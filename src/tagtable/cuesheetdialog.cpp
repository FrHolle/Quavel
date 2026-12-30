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

#include "cuesheetdialog.h"
#include "plaintextmessagebox.h"

#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

using namespace Qt::Literals::StringLiterals;

namespace {

CueSheet::Field ColumnField(const int column) {

  switch (column) {
    case CueSheetDialog::Column_Performer: return CueSheet::Field::Performer;
    case CueSheetDialog::Column_Composer:  return CueSheet::Field::Composer;
    case CueSheetDialog::Column_Genre:     return CueSheet::Field::Genre;
    case CueSheetDialog::Column_Date:      return CueSheet::Field::Date;
    default:                               return CueSheet::Field::Title;
  }

}

}  // namespace

CueSheetDialog::CueSheetDialog(const CueSheet &cue_sheet, const int track_number, QWidget *parent)
    : QDialog(parent),
      cue_sheet_(cue_sheet),
      table_(new QTableWidget(cue_sheet.track_count(), ColumnCount, this)) {

  setWindowTitle(tr("Edit CUE sheet – %1").arg(QFileInfo(cue_sheet_.filename()).fileName()));
  resize(900, 620);

  QVBoxLayout *layout = new QVBoxLayout(this);

  QStringList help = QStringList() << tr("The tracks share one audio file, so their tags are saved in the CUE sheet, the audio file is not changed. An empty artist, composer, genre or year is taken from the album.");
  if (cue_sheet_.converted()) help << tr("The CUE sheet has an older encoding, it's saved as UTF-8.");
  QLabel *label_help = new QLabel(help.join(u"\n\n"_s), this);
  label_help->setTextFormat(Qt::PlainText);
  label_help->setWordWrap(true);
  layout->addWidget(label_help);

  QFormLayout *form_layout = new QFormLayout;
  layout->addLayout(form_layout);
  const auto add_field = [this, form_layout](const QString &label, const CueSheet::Field field) {
    QLineEdit *line_edit = new QLineEdit(cue_sheet_.Value(CueSheet::kAlbum, field), this);
    line_edit->setCursorPosition(0);
    form_layout->addRow(label, line_edit);
    album_fields_ << AlbumField{field, line_edit};
  };
  add_field(tr("Album:"), CueSheet::Field::Title);
  add_field(tr("Album artist:"), CueSheet::Field::Performer);
  add_field(tr("Composer:"), CueSheet::Field::Composer);
  add_field(tr("Genre:"), CueSheet::Field::Genre);
  add_field(tr("Year:"), CueSheet::Field::Date);
  add_field(tr("Disc:"), CueSheet::Field::Disc);

  table_->setAccessibleName(tr("Tracks of the CUE sheet"));
  table_->setHorizontalHeaderLabels(QStringList() << tr("Track") << tr("Title") << tr("Artist") << tr("Composer") << tr("Genre") << tr("Year"));
  table_->verticalHeader()->hide();
  table_->setAlternatingRowColors(true);
  table_->setWordWrap(false);
  table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked | QAbstractItemView::AnyKeyPressed);
  int selected_row = 0;
  for (int row = 0; row < table_->rowCount(); ++row) {
    const QString number = cue_sheet_.TrackNumber(row);
    if (number.toInt() == track_number) selected_row = row;
    QTableWidgetItem *item_track = new QTableWidgetItem(number);
    item_track->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    item_track->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    table_->setItem(row, Column_Track, item_track);
    for (int column = Column_Title; column < ColumnCount; ++column) {
      table_->setItem(row, column, new QTableWidgetItem(cue_sheet_.Value(row, ColumnField(column))));
    }
  }
  table_->horizontalHeader()->setSectionResizeMode(Column_Title, QHeaderView::Stretch);
  table_->setColumnWidth(Column_Track, 60);
  table_->setColumnWidth(Column_Performer, 180);
  table_->setColumnWidth(Column_Composer, 150);
  table_->setColumnWidth(Column_Genre, 110);
  table_->setColumnWidth(Column_Date, 70);
  layout->addWidget(table_, 1);

  QDialogButtonBox *button_box = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
  layout->addWidget(button_box);
  QObject::connect(button_box, &QDialogButtonBox::accepted, this, &CueSheetDialog::accept);
  QObject::connect(button_box, &QDialogButtonBox::rejected, this, &CueSheetDialog::reject);

  if (table_->rowCount() > 0) table_->setCurrentCell(selected_row, Column_Title);
  table_->setFocus();

}

CueSheet CueSheetDialog::CurrentCueSheet() const {

  CueSheet cue_sheet = cue_sheet_;
  for (const AlbumField &album_field : album_fields_) {
    // Only changed values are set, so the other lines are kept as they are.
    if (album_field.line_edit->text() != cue_sheet_.Value(CueSheet::kAlbum, album_field.field)) {
      cue_sheet.SetValue(CueSheet::kAlbum, album_field.field, album_field.line_edit->text());
    }
  }
  for (int row = 0; row < table_->rowCount(); ++row) {
    for (int column = Column_Title; column < ColumnCount; ++column) {
      const QString value = table_->item(row, column)->text();
      if (value != cue_sheet_.Value(row, ColumnField(column))) cue_sheet.SetValue(row, ColumnField(column), value);
    }
  }
  return cue_sheet;

}

bool CueSheetDialog::HasChanges() const {
  return !CurrentCueSheet().HasSameText(cue_sheet_);
}

void CueSheetDialog::accept() {

  // Takes over the text of a cell which is still being edited.
  table_->setFocus();

  CueSheet cue_sheet = CurrentCueSheet();
  if (!cue_sheet.HasSameText(cue_sheet_)) {
    const QString error = cue_sheet.Save();
    if (!error.isEmpty()) {
      PlainTextMessageBox::Warning(this, tr("Edit CUE sheet"), error);
      return;
    }
    Q_EMIT Saved(cue_sheet.filename());
  }
  QDialog::accept();

}

void CueSheetDialog::reject() {

  table_->setFocus();
  if (HasChanges() && QMessageBox::question(this, tr("Edit CUE sheet"), tr("The changes are not saved. Close the window anyway?"), QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Discard) return;
  QDialog::reject();

}
