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

#include "tagmoretab.h"

#include <algorithm>

#include <QAbstractItemDelegate>
#include <QAbstractItemView>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QUndoStack>
#include <QVBoxLayout>

#include "core/song.h"
#include "utilities/strutils.h"
#include "utilities/timeutils.h"
#include "plaintextmessagebox.h"
#include "tagmultivalues.h"
#include "tagtablemodel.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr int kRoleKey = Qt::UserRole + 1;
constexpr int kRoleText = Qt::UserRole + 2;

QString KeepText() { return QObject::tr("<keep>"); }

QString DateText(const qint64 seconds) {
  return seconds <= 0 ? QString() : QDateTime::fromSecsSinceEpoch(seconds).toString(QLocale::system().dateTimeFormat(QLocale::LongFormat));
}

QString NumberText(const int value, const QString &unit) { return value <= 0 ? QString() : QString::number(value) + u' ' + unit; }

}  // namespace

TagMoreTab::TagMoreTab(TagTableModel *model, QWidget *fields, QWidget *parent)
    : QWidget(parent),
      model_(model),
      table_(new QTableWidget(this)),
      button_remove_(new QPushButton(tr("Remove field"), this)),
      label_id3v2_(new QLabel(tr("ID3v2 version:"), this)),
      combobox_id3v2_(new QComboBox(this)),
      label_details_(new QLabel(this)),
      label_statistics_(new QLabel(this)),
      button_reset_statistics_(new QPushButton(tr("Reset play statistics"), this)),
      updating_(false) {

  QVBoxLayout *layout = new QVBoxLayout(this);
  if (fields) layout->addWidget(fields);

  QGroupBox *group_tags = new QGroupBox(tr("All tags of the files"), this);
  QVBoxLayout *layout_tags = new QVBoxLayout(group_tags);
  table_->setObjectName(u"table_extended_tags"_s);
  table_->setAccessibleName(tr("All tags of the files"));
  table_->setColumnCount(2);
  table_->setHorizontalHeaderLabels(QStringList() << tr("Field") << tr("Value"));
  table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  table_->verticalHeader()->hide();
  table_->verticalHeader()->setDefaultSectionSize(table_->fontMetrics().height() + 8);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
  table_->setTabKeyNavigation(false);
  table_->setWordWrap(false);
  table_->setMinimumHeight(220);
  layout_tags->addWidget(table_);

  QHBoxLayout *buttons = new QHBoxLayout;
  QPushButton *button_add = new QPushButton(tr("Add field..."), this);
  button_add->setObjectName(u"button_add_field"_s);
  button_remove_->setObjectName(u"button_remove_field"_s);
  buttons->addWidget(button_add);
  buttons->addWidget(button_remove_);
  buttons->addStretch();
  layout_tags->addLayout(buttons);

  QLabel *label_hint = new QLabel(tr("Multiple values of a field are separated by %1. Covers and lyrics are not shown here, they have their own tabs.").arg(TagMultiValues::Separator()), this);
  label_hint->setWordWrap(true);
  layout_tags->addWidget(label_hint);

  QHBoxLayout *layout_id3v2 = new QHBoxLayout;
  combobox_id3v2_->setObjectName(u"combobox_id3v2_version"_s);
  combobox_id3v2_->addItem(u"ID3v2.3"_s, 3);
  combobox_id3v2_->addItem(u"ID3v2.4"_s, 4);
  label_id3v2_->setBuddy(combobox_id3v2_);
  layout_id3v2->addWidget(label_id3v2_);
  layout_id3v2->addWidget(combobox_id3v2_);
  layout_id3v2->addStretch();
  layout_tags->addLayout(layout_id3v2);
  layout->addWidget(group_tags);

  QGroupBox *group_details = new QGroupBox(tr("File details"), this);
  QVBoxLayout *layout_details = new QVBoxLayout(group_details);
  layout_details->addWidget(label_details_);
  layout->addWidget(group_details);

  QGroupBox *group_statistics = new QGroupBox(tr("Play statistics"), this);
  QVBoxLayout *layout_statistics = new QVBoxLayout(group_statistics);
  layout_statistics->addWidget(label_statistics_);
  button_reset_statistics_->setObjectName(u"button_reset_statistics"_s);
  layout_statistics->addWidget(button_reset_statistics_, 0, Qt::AlignLeft);
  layout->addWidget(group_statistics);
  layout->addStretch();

  label_details_->setObjectName(u"label_file_details"_s);
  label_statistics_->setObjectName(u"label_play_statistics"_s);
  for (QLabel *label : {label_details_, label_statistics_}) {
    // The labels show file names, they are never interpreted as rich text.
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
  }
  label_details_->setAccessibleName(tr("File details"));
  label_statistics_->setAccessibleName(tr("Play statistics"));

  QObject::connect(button_add, &QPushButton::clicked, this, &TagMoreTab::AskForField);
  QObject::connect(button_remove_, &QPushButton::clicked, this, &TagMoreTab::RemoveFields);
  QObject::connect(table_, &QTableWidget::itemSelectionChanged, this, &TagMoreTab::UpdateButtons);
  QObject::connect(table_, &QTableWidget::itemChanged, this, &TagMoreTab::ItemChanged);
  QObject::connect(combobox_id3v2_, &QComboBox::activated, this, &TagMoreTab::SetId3v2Version);
  QObject::connect(button_reset_statistics_, &QPushButton::clicked, this, &TagMoreTab::ResetStatistics);

  SetRows(QList<int>());

}

QStringList TagMoreTab::CommonFields() {

  return QStringList() << u"ALBUMARTISTSORT"_s << u"ALBUMSORT"_s << u"ARRANGER"_s << u"ARTISTSORT"_s << u"BARCODE"_s << u"BPM"_s
                       << u"CATALOGNUMBER"_s << u"COMPILATION"_s << u"COMPOSERSORT"_s << u"CONDUCTOR"_s << u"COPYRIGHT"_s
                       << u"DISCSUBTITLE"_s << u"ENCODEDBY"_s << u"ENCODING"_s << u"INITIALKEY"_s << u"ISRC"_s << u"LABEL"_s
                       << u"LANGUAGE"_s << u"LYRICIST"_s << u"MEDIA"_s << u"MIXER"_s << u"MOOD"_s
                       << u"MUSICBRAINZ_ALBUMARTISTID"_s << u"MUSICBRAINZ_ALBUMID"_s << u"MUSICBRAINZ_ARTISTID"_s
                       << u"MUSICBRAINZ_RELEASEGROUPID"_s << u"MUSICBRAINZ_TRACKID"_s << u"ORIGINALDATE"_s << u"PRODUCER"_s
                       << u"PUBLISHER"_s << u"R128_ALBUM_GAIN"_s << u"R128_TRACK_GAIN"_s << u"RELEASECOUNTRY"_s << u"RELEASESTATUS"_s << u"RELEASETYPE"_s << u"REMIXER"_s
                       << u"REPLAYGAIN_ALBUM_GAIN"_s << u"REPLAYGAIN_ALBUM_PEAK"_s << u"REPLAYGAIN_TRACK_GAIN"_s
                       << u"REPLAYGAIN_TRACK_PEAK"_s << u"SCRIPT"_s << u"SUBTITLE"_s << u"TITLESORT"_s << u"URL"_s;

}

bool TagMoreTab::IsLyricsKey(const QString &key) {
  return key == "LYRICS"_L1 || key == "UNSYNCEDLYRICS"_L1 || key == "SYNCEDLYRICS"_L1 || key.startsWith("LYRICS:"_L1);
}

void TagMoreTab::SetRows(const QList<int> &rows) {

  if (rows != rows_) new_keys_.clear();
  rows_ = rows;
  UpdateTags();
  UpdateDetails();
  UpdateStatistics();

}

void TagMoreTab::UpdateTags() {

  // The cell which was edited keeps the focus when the table is filled again.
  const QTableWidgetItem *current_item = table_->currentItem();
  const QString current_key = current_item ? table_->item(current_item->row(), 0)->data(kRoleKey).toString() : QString();

  updating_ = true;
  table_->setRowCount(0);

  QList<QMap<QString, QStringList>> properties;
  QSet<QString> unique_keys;
  for (const int row : std::as_const(rows_)) {
    const QMap<QString, QStringList> current_properties = model_->CurrentProperties(row);
    for (QMap<QString, QStringList>::const_iterator it = current_properties.constBegin(); it != current_properties.constEnd(); ++it) unique_keys << it.key();
    // Also the tags which are removed when saving.
    if (model_->IsModified(row)) {
      const QMap<QString, QStringList> &file_properties = model_->entry(row).properties;
      for (QMap<QString, QStringList>::const_iterator it = file_properties.constBegin(); it != file_properties.constEnd(); ++it) unique_keys << it.key();
    }
    properties << current_properties;
  }
  for (const QString &key : std::as_const(new_keys_)) unique_keys << key;
  QStringList keys = unique_keys.values();
  keys.sort();

  for (const QString &key : std::as_const(keys)) {
    if (IsLyricsKey(key)) continue;
    const QStringList value = properties.isEmpty() ? QStringList() : properties.first().value(key);
    // A field is kept when its value is different in the files, or when it's missing in some of them.
    const bool keep = std::any_of(properties.begin(), properties.end(), [&key, &value](const QMap<QString, QStringList> &p) { return p.value(key) != value; });
    const bool removed = !new_keys_.contains(key) && std::none_of(properties.begin(), properties.end(), [&key](const QMap<QString, QStringList> &p) { return p.contains(key); });
    const bool modified = std::any_of(rows_.begin(), rows_.end(), [this, &key](const int row) { return model_->IsPropertyModified(row, key); });
    AddRow(key, keep ? KeepText() : value.join(TagMultiValues::Separator()), keep, modified, removed);
    if (key == current_key) table_->setCurrentCell(table_->rowCount() - 1, 1);
  }
  table_->setEnabled(!rows_.isEmpty());

  // Without a change the version of the files is shown.
  int version = 0;
  bool different = false;
  bool modified_version = false;
  bool supported = false;
  for (const int row : std::as_const(rows_)) {
    const TagTableModel::Entry &e = model_->entry(row);
    if (!e.original.id3v2_tags_supported()) continue;
    const QString new_version = model_->Value(row, u"id3v2_version"_s);
    // A file without a tag gets the newer version.
    const int row_version = !new_version.isEmpty() ? new_version.toInt() : e.original.id3v2_version() == 3 ? 3 : 4;
    if (!new_version.isEmpty()) modified_version = true;
    if (supported && row_version != version) different = true;
    version = row_version;
    supported = true;
  }
  label_id3v2_->setVisible(supported);
  combobox_id3v2_->setVisible(supported);
  combobox_id3v2_->setPlaceholderText(different ? tr("Different") : QString());
  combobox_id3v2_->setCurrentIndex(different || !supported ? -1 : combobox_id3v2_->findData(version));
  QFont font(this->font());
  font.setBold(modified_version);
  combobox_id3v2_->setFont(font);

  updating_ = false;
  UpdateButtons();

}

void TagMoreTab::AddRow(const QString &key, const QString &value, const bool keep, const bool modified, const bool removed) {

  const int row = table_->rowCount();
  table_->insertRow(row);

  QFont font = table_->font();
  // Bold like the changed fields in the table.
  font.setBold(modified);
  QTableWidgetItem *item_key = new QTableWidgetItem(key);
  item_key->setFlags(item_key->flags() & ~Qt::ItemIsEditable);
  item_key->setData(kRoleKey, key);
  QFont font_key = font;
  font_key.setStrikeOut(removed);
  item_key->setFont(font_key);
  if (removed) {
    item_key->setToolTip(tr("The field is removed when saving."));
    // The line through the text can't be heard.
    item_key->setData(Qt::AccessibleDescriptionRole, tr("The field is removed when saving."));
  }
  table_->setItem(row, 0, item_key);

  QTableWidgetItem *item_value = new QTableWidgetItem(value);
  item_value->setData(kRoleText, value);
  font.setItalic(keep);
  item_value->setFont(font);
  table_->setItem(row, 1, item_value);

}

void TagMoreTab::ItemChanged(QTableWidgetItem *item) {

  if (updating_ || item->column() != 1) return;

  const QString value = item->text();
  if (value == item->data(kRoleText).toString()) return;
  const QString key = table_->item(item->row(), 0)->data(kRoleKey).toString();
  item->setData(kRoleText, value);
  if (value == KeepText()) return;
  const QList<int> rows = rows_;
  // The table is filled again by the change, that's not possible while the cell is set.
  QMetaObject::invokeMethod(this, [this, rows, key, value]() {
    if (rows == rows_) model_->ApplyExtended(rows, key, value, tr("Edit %1").arg(key));
  }, Qt::QueuedConnection);

}

bool TagMoreTab::IsEditing() const {

  const QList<QLineEdit*> editors = table_->viewport()->findChildren<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly);
  // A closed editor is hidden until it's deleted.
  return std::any_of(editors.begin(), editors.end(), [](const QLineEdit *editor) { return !editor->isHidden(); });

}

void TagMoreTab::Commit() {

  const QTableWidgetItem *item = table_->currentItem();
  if (!item || !IsEditing()) return;

  QString value;
  const QList<QLineEdit*> editors = table_->viewport()->findChildren<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly);
  for (QLineEdit *editor : editors) {
    if (editor->isHidden()) continue;
    value = editor->text();
    // The text is applied here, the table is filled again by the change.
    Q_EMIT table_->itemDelegate()->closeEditor(editor, QAbstractItemDelegate::RevertModelCache);
  }
  if (value == item->data(kRoleText).toString() || value == KeepText()) return;
  const QString key = table_->item(item->row(), 0)->data(kRoleKey).toString();
  model_->ApplyExtended(rows_, key, value, tr("Edit %1").arg(key));

}

QString TagMoreTab::AddField(const QString &key) {

  if (key.isEmpty() || rows_.isEmpty()) return QString();
  if (IsLyricsKey(key)) return tr("The lyrics are edited in the tab \"Lyrics\".");

  int row = -1;
  for (int i = 0; i < table_->rowCount(); ++i) {
    if (table_->item(i, 0)->data(kRoleKey).toString() == key) row = i;
  }
  if (row == -1) {
    new_keys_ << key;
    updating_ = true;
    AddRow(key, QString(), false, false, false);
    updating_ = false;
    row = table_->rowCount() - 1;
  }
  table_->setCurrentCell(row, 1);
  table_->scrollToItem(table_->item(row, 1));
  if (isVisible()) table_->editItem(table_->item(row, 1));
  return QString();

}

void TagMoreTab::AskForField() {

  if (rows_.isEmpty()) return;
  Commit();
  QStringList fields = CommonFields();
  for (int row = 0; row < table_->rowCount(); ++row) fields.removeAll(table_->item(row, 0)->data(kRoleKey).toString());
  bool ok = false;
  const QString key = QInputDialog::getItem(this, tr("Add field"), tr("Field name (any name can be entered):"), fields, 0, true, &ok).trimmed().toUpper();
  if (!ok) return;
  const QString error = AddField(key);
  if (!error.isEmpty()) PlainTextMessageBox::Warning(this, tr("Add field"), error);

}

QStringList TagMoreTab::SelectedKeys() const {

  QStringList keys;
  const QModelIndexList indexes = table_->selectionModel()->selectedRows();
  for (const QModelIndex &idx : indexes) keys << table_->item(idx.row(), 0)->data(kRoleKey).toString();
  return keys;

}

void TagMoreTab::RemoveFields() {

  const QStringList keys = SelectedKeys();
  if (keys.isEmpty()) return;

  for (const QString &key : keys) new_keys_.removeAll(key);
  const QList<int> rows = rows_;
  model_->undo_stack()->beginMacro(tr("Remove field"));
  for (const QString &key : keys) model_->ApplyExtended(rows, key, QString(), tr("Remove field"));
  model_->undo_stack()->endMacro();
  UpdateTags();

}

void TagMoreTab::SetId3v2Version(const int index) {

  const int version = combobox_id3v2_->itemData(index).toInt();
  if (updating_ || version == 0) return;

  QList<TagTableModel::Change> changes;
  for (const int row : std::as_const(rows_)) {
    const Song &song = model_->entry(row).original;
    // The files of the version are not changed.
    if (song.id3v2_tags_supported()) changes << TagTableModel::Change{row, u"id3v2_version"_s, song.id3v2_version() == version ? QString() : QString::number(version)};
  }
  model_->ApplyChanges(changes, TagTableModel::FieldTitle(u"id3v2_version"_s));

}

void TagMoreTab::UpdateDetails() {

  if (rows_.isEmpty()) {
    label_details_->clear();
    return;
  }

  QStringList lines;
  const auto add = [&lines](const QString &title, const QString &text) { if (!text.isEmpty()) lines << title + u": "_s + text; };
  if (rows_.count() == 1) {
    const Song &song = model_->entry(rows_.first()).original;
    const QFileInfo fileinfo(song.url().toLocalFile());
    add(tr("Length"), Utilities::PrettyTimeNanosec(song.length_nanosec()));
    add(tr("File type"), song.TextForFiletype());
    add(tr("Bitrate"), NumberText(song.bitrate(), tr("kbps")));
    add(tr("Sample rate"), NumberText(song.samplerate(), u"Hz"_s));
    add(tr("Bit depth"), NumberText(song.bitdepth(), u"Bit"_s));
    add(tr("EBU R 128 integrated loudness"), song.Ebur128LoudnessLUFSToText());
    add(tr("EBU R 128 loudness range"), song.Ebur128LoudnessRangeLUToText());
    if (song.filesize() > 0) add(tr("File size"), Utilities::PrettySize(static_cast<quint64>(song.filesize())));
    add(tr("Date modified"), DateText(song.mtime()));
    add(tr("Date created"), DateText(song.ctime()));
    add(tr("Filename"), fileinfo.fileName());
    add(tr("Path"), QDir::toNativeSeparators(fileinfo.path()));
  }
  else {
    qint64 length = 0;
    quint64 size = 0;
    for (const int row : std::as_const(rows_)) {
      const Song &song = model_->entry(row).original;
      length += qMax(0LL, song.length_nanosec());
      if (song.filesize() > 0) size += static_cast<quint64>(song.filesize());
    }
    lines << tr("%n selected file(s)", "", static_cast<int>(rows_.count()));
    add(tr("Total length"), Utilities::PrettyTimeNanosec(length));
    add(tr("Total size"), Utilities::PrettySize(size));
  }
  label_details_->setText(lines.join(u'\n'));

}

void TagMoreTab::UpdateStatistics() {

  QStringList lines;
  bool in_collection = false;
  bool has_statistics = false;
  bool reset = false;
  quint64 playcount = 0;
  quint64 skipcount = 0;
  qint64 lastplayed = -1;
  for (const int row : std::as_const(rows_)) {
    const Song &song = model_->entry(row).original;
    if (!song.is_local_collection_song()) continue;
    in_collection = true;
    if (model_->IsFieldModified(row, u"statistics_reset"_s)) {
      reset = true;
      continue;
    }
    playcount += song.playcount();
    skipcount += song.skipcount();
    lastplayed = qMax(lastplayed, song.lastplayed());
    if (song.playcount() > 0 || song.skipcount() > 0 || song.lastplayed() > 0) has_statistics = true;
  }
  if (in_collection) {
    lines << tr("Play count") + u": "_s + QString::number(playcount);
    lines << tr("Skip count") + u": "_s + QString::number(skipcount);
    lines << tr("Last played") + u": "_s + (lastplayed <= 0 ? tr("Never") : DateText(lastplayed));
    if (reset) lines << tr("The play statistics are reset when saving.");
  }
  else if (!rows_.isEmpty()) {
    lines << tr("Only songs in the collection have play statistics.");
  }
  label_statistics_->setText(lines.join(u'\n'));
  button_reset_statistics_->setEnabled(has_statistics);

}

void TagMoreTab::ResetStatistics() {

  QList<TagTableModel::Change> changes;
  for (const int row : std::as_const(rows_)) {
    const Song &song = model_->entry(row).original;
    if (song.is_local_collection_song() && (song.playcount() > 0 || song.skipcount() > 0 || song.lastplayed() > 0)) changes << TagTableModel::Change{row, u"statistics_reset"_s, u"1"_s};
  }
  model_->ApplyChanges(changes, button_reset_statistics_->text());

}

void TagMoreTab::UpdateButtons() {
  button_remove_->setEnabled(!rows_.isEmpty() && !table_->selectionModel()->selectedRows().isEmpty());
}
