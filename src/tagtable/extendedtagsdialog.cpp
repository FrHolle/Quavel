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

#include "extendedtagsdialog.h"
#include "plaintextmessagebox.h"

#include <QApplication>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QProgressDialog>
#include <QFileInfo>
#include <QFont>
#include <QSet>

#include "tagreader/tagreaderclient.h"
#include "tagreader/tagreaderresult.h"

using namespace Qt::Literals::StringLiterals;

const char ExtendedTagsDialog::kValueSeparator[] = "\\\\";

namespace {

constexpr int kRoleKey = Qt::UserRole + 1;
constexpr int kRoleKeep = Qt::UserRole + 2;
constexpr int kRoleOriginal = Qt::UserRole + 3;
constexpr int kRoleNew = Qt::UserRole + 4;

QString KeepText() { return QObject::tr("<keep>"); }

}  // namespace

ExtendedTagsDialog::ExtendedTagsDialog(const SharedPtr<TagReaderClient> tagreader_client, const QStringList &filenames, QWidget *parent)
    : QDialog(parent),
      tagreader_client_(tagreader_client),
      filenames_(filenames),
      table_(new QTableWidget(this)),
      label_info_(new QLabel(this)),
      button_add_(new QPushButton(tr("Add field..."), this)),
      button_remove_(new QPushButton(tr("Remove field"), this)) {

  setWindowTitle(tr("Extended tags"));
  resize(760, 560);

  QVBoxLayout *layout = new QVBoxLayout(this);
  label_info_->setTextFormat(Qt::PlainText);
  label_info_->setWordWrap(true);
  layout->addWidget(label_info_);

  table_->setColumnCount(2);
  table_->setHorizontalHeaderLabels(QStringList() << tr("Field") << tr("Value"));
  table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  table_->verticalHeader()->hide();
  table_->verticalHeader()->setDefaultSectionSize(table_->fontMetrics().height() + 8);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
  table_->setWordWrap(false);
  layout->addWidget(table_);

  QHBoxLayout *buttons = new QHBoxLayout;
  buttons->addWidget(button_add_);
  buttons->addWidget(button_remove_);
  buttons->addStretch();
  layout->addLayout(buttons);

  QLabel *label_hint = new QLabel(tr("Multiple values of a field are separated by %1. Embedded covers and synchronized lyrics are not shown here, they are kept.").arg(QLatin1String(kValueSeparator)), this);
  label_hint->setWordWrap(true);
  layout->addWidget(label_hint);

  QDialogButtonBox *button_box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  layout->addWidget(button_box);

  QObject::connect(button_box, &QDialogButtonBox::accepted, this, &ExtendedTagsDialog::accept);
  QObject::connect(button_box, &QDialogButtonBox::rejected, this, &ExtendedTagsDialog::reject);
  QObject::connect(button_add_, &QPushButton::clicked, this, &ExtendedTagsDialog::AddField);
  QObject::connect(button_remove_, &QPushButton::clicked, this, &ExtendedTagsDialog::RemoveFields);
  QObject::connect(table_, &QTableWidget::itemSelectionChanged, this, &ExtendedTagsDialog::UpdateButtons);

  Load();
  UpdateButtons();

}

QStringList ExtendedTagsDialog::CommonFields() {

  return QStringList() << u"ALBUMARTISTSORT"_s << u"ALBUMSORT"_s << u"ARRANGER"_s << u"ARTISTSORT"_s << u"BARCODE"_s << u"BPM"_s
                       << u"CATALOGNUMBER"_s << u"COMPILATION"_s << u"COMPOSERSORT"_s << u"CONDUCTOR"_s << u"COPYRIGHT"_s
                       << u"DISCSUBTITLE"_s << u"ENCODEDBY"_s << u"ENCODING"_s << u"INITIALKEY"_s << u"ISRC"_s << u"LABEL"_s
                       << u"LANGUAGE"_s << u"LYRICIST"_s << u"LYRICS"_s << u"MEDIA"_s << u"MIXER"_s << u"MOOD"_s
                       << u"MUSICBRAINZ_ALBUMARTISTID"_s << u"MUSICBRAINZ_ALBUMID"_s << u"MUSICBRAINZ_ARTISTID"_s
                       << u"MUSICBRAINZ_RELEASEGROUPID"_s << u"MUSICBRAINZ_TRACKID"_s << u"ORIGINALDATE"_s << u"PRODUCER"_s
                       << u"PUBLISHER"_s << u"R128_ALBUM_GAIN"_s << u"R128_TRACK_GAIN"_s << u"RELEASECOUNTRY"_s << u"RELEASESTATUS"_s << u"RELEASETYPE"_s << u"REMIXER"_s
                       << u"REPLAYGAIN_ALBUM_GAIN"_s << u"REPLAYGAIN_ALBUM_PEAK"_s << u"REPLAYGAIN_TRACK_GAIN"_s
                       << u"REPLAYGAIN_TRACK_PEAK"_s << u"SCRIPT"_s << u"SUBTITLE"_s << u"TITLESORT"_s << u"URL"_s;

}

void ExtendedTagsDialog::Load() {

  QProgressDialog progress(tr("Reading tags..."), tr("Cancel"), 0, static_cast<int>(filenames_.count()), parentWidget());
  progress.setWindowModality(Qt::WindowModal);
  progress.setMinimumDuration(500);

  properties_.clear();
  load_errors_.clear();
  for (int i = 0; i < filenames_.count(); ++i) {
    progress.setValue(i);
    QMap<QString, QStringList> properties;
    const TagReaderResult result = tagreader_client_->ReadPropertiesBlocking(filenames_.at(i), &properties);
    if (!result.success()) {
      load_errors_ << u"%1: %2"_s.arg(filenames_.at(i), result.error_string());
    }
    properties_ << properties;
  }
  progress.setValue(static_cast<int>(filenames_.count()));

  QStringList keys;
  for (const QMap<QString, QStringList> &properties : std::as_const(properties_)) {
    for (const QString &key : properties.keys()) {
      if (!keys.contains(key)) keys << key;
    }
  }
  keys.sort();
  loaded_keys_ = keys;

  table_->setRowCount(0);
  for (const QString &key : std::as_const(keys)) {
    // A field is kept when its value is different in the files, or when it's missing in some of them.
    bool keep = false;
    QStringList first_value;
    bool first = true;
    for (const QMap<QString, QStringList> &properties : std::as_const(properties_)) {
      const QStringList value = properties.value(key);
      if (first) {
        first_value = value;
        first = false;
      }
      else if (value != first_value) {
        keep = true;
        break;
      }
    }
    for (const QMap<QString, QStringList> &properties : std::as_const(properties_)) {
      if (!properties.contains(key)) keep = true;
    }
    AddRow(key, keep ? KeepText() : first_value.join(QLatin1String(kValueSeparator)), keep, false);
  }

  QString info = filenames_.count() == 1 ? QFileInfo(filenames_.first()).fileName() : tr("%1 files selected").arg(filenames_.count());
  if (!load_errors_.isEmpty()) {
    info += u"\n"_s + tr("Could not read: %1").arg(load_errors_.join(u", "_s));
  }
  label_info_->setText(info);

}

void ExtendedTagsDialog::AddRow(const QString &key, const QString &value, const bool keep, const bool is_new) {

  const int row = table_->rowCount();
  table_->insertRow(row);

  QTableWidgetItem *item_key = new QTableWidgetItem(key);
  item_key->setFlags(item_key->flags() & ~Qt::ItemIsEditable);
  item_key->setData(kRoleKey, key);
  item_key->setData(kRoleNew, is_new);
  table_->setItem(row, 0, item_key);

  QTableWidgetItem *item_value = new QTableWidgetItem(value);
  item_value->setData(kRoleKeep, keep);
  item_value->setData(kRoleOriginal, value);
  if (keep) {
    QFont font = item_value->font();
    font.setItalic(true);
    item_value->setFont(font);
  }
  table_->setItem(row, 1, item_value);

}

void ExtendedTagsDialog::AddField() {

  bool ok = false;
  QStringList fields = CommonFields();
  for (int row = 0; row < table_->rowCount(); ++row) {
    fields.removeAll(table_->item(row, 0)->data(kRoleKey).toString());
  }
  const QString key = QInputDialog::getItem(this, tr("Add field"), tr("Field name (any name can be entered):"), fields, 0, true, &ok).trimmed().toUpper();
  if (!ok || key.isEmpty()) return;

  for (int row = 0; row < table_->rowCount(); ++row) {
    if (table_->item(row, 0)->data(kRoleKey).toString() == key) {
      table_->setCurrentCell(row, 1);
      table_->editItem(table_->item(row, 1));
      return;
    }
  }

  AddRow(key, QString(), false, true);
  const int row = table_->rowCount() - 1;
  table_->setCurrentCell(row, 1);
  table_->editItem(table_->item(row, 1));

}

void ExtendedTagsDialog::RemoveFields() {

  QList<int> rows;
  for (const QModelIndex &idx : table_->selectionModel()->selectedRows()) {
    rows << idx.row();
  }
  std::sort(rows.begin(), rows.end(), std::greater<int>());
  for (const int row : std::as_const(rows)) {
    table_->removeRow(row);
  }

}

void ExtendedTagsDialog::UpdateButtons() {
  button_remove_->setEnabled(!table_->selectionModel()->selectedRows().isEmpty());
}

void ExtendedTagsDialog::accept() {

  // The fields to set, and the fields to remove, the fields which still show <keep> are not changed.
  QMap<QString, QStringList> set_fields;
  QSet<QString> present_keys;
  for (int row = 0; row < table_->rowCount(); ++row) {
    const QString key = table_->item(row, 0)->data(kRoleKey).toString();
    const QTableWidgetItem *item_value = table_->item(row, 1);
    const QString value = item_value->text();
    present_keys << key;
    const bool keep = item_value->data(kRoleKeep).toBool();
    const bool is_new = table_->item(row, 0)->data(kRoleNew).toBool();
    if (keep && value == KeepText()) continue;
    if (!is_new && value == item_value->data(kRoleOriginal).toString()) continue;
    set_fields.insert(key, value.isEmpty() ? QStringList() : value.split(QLatin1String(kValueSeparator)));
  }
  QStringList remove_fields;
  for (const QString &key : std::as_const(loaded_keys_)) {
    if (!present_keys.contains(key)) remove_fields << key;
  }

  if (set_fields.isEmpty() && remove_fields.isEmpty()) {
    QDialog::accept();
    return;
  }

  QProgressDialog progress(tr("Writing tags..."), QString(), 0, static_cast<int>(filenames_.count()), this);
  progress.setWindowModality(Qt::WindowModal);
  progress.setMinimumDuration(500);

  QStringList errors;
  QSet<QString> unsupported;
  written_files_.clear();
  for (int i = 0; i < filenames_.count(); ++i) {
    progress.setValue(i);
    const QString &filename = filenames_.at(i);
    // Read again, the file can have changed since the dialog was opened.
    QMap<QString, QStringList> properties;
    TagReaderResult result = tagreader_client_->ReadPropertiesBlocking(filename, &properties);
    if (!result.success()) {
      errors << u"%1: %2"_s.arg(filename, result.error_string());
      continue;
    }
    for (auto it = set_fields.constBegin(); it != set_fields.constEnd(); ++it) {
      if (it.value().isEmpty()) properties.remove(it.key());
      else properties.insert(it.key(), it.value());
    }
    for (const QString &key : std::as_const(remove_fields)) {
      properties.remove(key);
    }
    QStringList unsupported_keys;
    result = tagreader_client_->WritePropertiesBlocking(filename, properties, &unsupported_keys);
    if (!result.success()) {
      errors << u"%1: %2"_s.arg(filename, result.error_string());
      continue;
    }
    for (const QString &key : std::as_const(unsupported_keys)) unsupported << key;
    written_files_ << filename;
  }
  progress.setValue(static_cast<int>(filenames_.count()));

  QStringList messages;
  if (!errors.isEmpty()) {
    messages << tr("Could not write the tags of these files:") << errors;
  }
  if (!unsupported.isEmpty()) {
    QStringList keys = unsupported.values();
    keys.sort();
    messages << tr("These fields are not supported by the tag format of some files and were not saved: %1").arg(keys.join(u", "_s));
  }
  if (!messages.isEmpty()) {
    PlainTextMessageBox::Warning(this, tr("Extended tags"), messages.join(u"\n"_s));
  }

  QDialog::accept();

}
