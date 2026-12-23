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

#include "tagtempodialog.h"

#include <algorithm>
#include <atomic>
#include <optional>

#include <QtConcurrentRun>
#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QFuture>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QThread>
#include <QVBoxLayout>

#include "includes/shared_ptr.h"
#include "engine/tempoanalysis.h"
#include "engine/tempoestimator.h"
#include "tagtablemodel.h"
#include "tempotapper.h"

using namespace Qt::Literals::StringLiterals;
using std::make_shared;

namespace {
constexpr int kMaxThreads = 4;
// The exact tempo, so halving and doubling doesn't add up the rounding.
constexpr int kRole_Bpm = Qt::UserRole;
}  // namespace

TagTempoDialog::TagTempoDialog(TagTableModel *model, const QList<int> &rows, QWidget *parent)
    : QDialog(parent),
      model_(model),
      rows_(rows),
      table_(new QTableWidget(static_cast<int>(rows.count()), ColumnCount, this)),
      button_half_(new QPushButton(tr("Half (½)"), this)),
      button_double_(new QPushButton(tr("Double (×2)"), this)),
      button_tap_(new QPushButton(tr("Tap along"), this)),
      progress_(new QProgressBar(this)),
      label_status_(new QLabel(this)),
      cancelled_(make_shared<std::atomic<bool>>(false)),
      finished_(0),
      updating_(false),
      tap_row_(-1) {

  setWindowTitle(tr("Estimate tempo"));
  resize(760, 620);

  QVBoxLayout *layout = new QVBoxLayout(this);

  const QStringList help = QStringList() << tr("The tempo is calculated from the audio: the program looks for beats which repeat regularly, like the drums, and counts them per minute (BPM).")
                                         << u"• "_s + tr("Reliable: the song has a clear, steady beat.") + u"\n• "_s + tr("Uncertain: there is hardly a steady beat, as in quiet music. The tempo is often wrong, so it's not checked.")
                                         << tr("If the tempo is twice or half as fast as you would count, use Half or Double. If it's wrong, tap along or double-click the tempo to type it.")
                                         << tr("Only checked files are changed. The tempo is written to the files when you save in the tag table.");
  QLabel *label_help = new QLabel(help.join(u"\n\n"_s), this);
  label_help->setTextFormat(Qt::PlainText);
  label_help->setWordWrap(true);
  layout->addWidget(label_help);

  table_->setHorizontalHeaderLabels(QStringList() << tr("File") << tr("Current BPM") << tr("New BPM") << tr("Confidence"));
  table_->verticalHeader()->hide();
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked);
  table_->setAlternatingRowColors(true);
  table_->setWordWrap(false);
  table_->horizontalHeader()->setStretchLastSection(false);
  table_->horizontalHeader()->setSectionResizeMode(Column_File, QHeaderView::Stretch);
  for (int dialog_row = 0; dialog_row < rows_.count(); ++dialog_row) {
    const int row = rows_.at(dialog_row);
    QTableWidgetItem *item_file = new QTableWidgetItem(model_->index(row, TagTableModel::Column_Filename).data().toString());
    item_file->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
    item_file->setCheckState(Qt::Unchecked);
    table_->setItem(dialog_row, Column_File, item_file);
    QTableWidgetItem *item_current = new QTableWidgetItem(model_->Value(row, u"bpm"_s));
    item_current->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    item_current->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    table_->setItem(dialog_row, Column_Current, item_current);
    QTableWidgetItem *item_new = new QTableWidgetItem;
    item_new->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
    item_new->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    table_->setItem(dialog_row, Column_New, item_new);
    QTableWidgetItem *item_confidence = new QTableWidgetItem(tr("Waiting..."));
    item_confidence->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    table_->setItem(dialog_row, Column_Confidence, item_confidence);
  }
  table_->setColumnWidth(Column_Confidence, 170);
  layout->addWidget(table_, 1);

  QHBoxLayout *buttons_layout = new QHBoxLayout;
  button_half_->setToolTip(tr("Halves the new tempo of the selected files."));
  button_double_->setToolTip(tr("Doubles the new tempo of the selected files."));
  button_tap_->setToolTip(tr("Play the selected song in the main window, then press this button or the space bar on every beat."));
  // Enter applies the changes, it must not press these buttons.
  for (QPushButton *button : {button_half_, button_double_, button_tap_}) {
    button->setAutoDefault(false);
    buttons_layout->addWidget(button);
  }
  buttons_layout->addStretch();
  layout->addLayout(buttons_layout);

  progress_->setRange(0, static_cast<int>(rows_.count()));
  layout->addWidget(progress_);

  label_status_->setTextFormat(Qt::PlainText);
  QHBoxLayout *bottom_layout = new QHBoxLayout;
  bottom_layout->addWidget(label_status_, 1);
  QDialogButtonBox *button_box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  bottom_layout->addWidget(button_box);
  layout->addLayout(bottom_layout);

  QObject::connect(button_box, &QDialogButtonBox::accepted, this, &TagTempoDialog::accept);
  QObject::connect(button_box, &QDialogButtonBox::rejected, this, &TagTempoDialog::reject);
  QObject::connect(button_half_, &QPushButton::clicked, this, [this]() { MultiplySelected(0.5); });
  QObject::connect(button_double_, &QPushButton::clicked, this, [this]() { MultiplySelected(2.0); });
  // On pressing, not on releasing, which would be late by a different time for every tap.
  QObject::connect(button_tap_, &QPushButton::pressed, this, &TagTempoDialog::Tap);
  QObject::connect(table_, &QTableWidget::itemChanged, this, &TagTempoDialog::ItemChanged);
  QObject::connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this, &TagTempoDialog::UpdateStatus);

  if (!rows_.isEmpty()) table_->selectRow(0);
  UpdateStatus();

  // Some threads are left for playing music.
  thread_pool_.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 1, kMaxThreads));
  for (int dialog_row = 0; dialog_row < rows_.count(); ++dialog_row) {
    AnalyzeFile(dialog_row);
  }

}

TagTempoDialog::~TagTempoDialog() {

  *cancelled_ = true;
  thread_pool_.waitForDone();

}

void TagTempoDialog::AnalyzeFile(const int dialog_row) {

  const QString filename = model_->entry(rows_.at(dialog_row)).original.url().toLocalFile();
  QFutureWatcher<TempoAnalysis::Result> *watcher = new QFutureWatcher<TempoAnalysis::Result>(this);
  QObject::connect(watcher, &QFutureWatcher<TempoAnalysis::Result>::finished, this, [this, watcher, dialog_row]() {
    const TempoAnalysis::Result result = watcher->result();
    watcher->deleteLater();
    FileAnalyzed(dialog_row, result);
  });
  const SharedPtr<std::atomic<bool>> cancelled = cancelled_;
  watcher->setFuture(QtConcurrent::run(&thread_pool_, [filename, cancelled]() { return TempoAnalysis::Compute(filename, *cancelled); }));

}

void TagTempoDialog::FileAnalyzed(const int dialog_row, const TempoAnalysis::Result &result) {

  ++finished_;

  QString confidence;
  switch (result.status) {
    case TempoAnalysis::Status::Success:{
      const bool reliable = result.estimate.confidence >= TempoEstimator::kReliableConfidence;
      confidence = reliable ? tr("Reliable") : tr("Uncertain");
      table_->item(dialog_row, Column_Confidence)->setToolTip(tr("Regularity of the beat: %1 %").arg(qRound(result.estimate.confidence * 100.0)));
      // A tempo which was typed or tapped in the meantime is kept.
      if (table_->item(dialog_row, Column_New)->text().isEmpty()) {
        // A tempo the file already has is only replaced when the user checks the file.
        SetTempo(dialog_row, result.estimate.bpm, reliable && table_->item(dialog_row, Column_Current)->text().isEmpty());
      }
      break;
    }
    case TempoAnalysis::Status::NoTempo:
      confidence = tr("No beat found");
      break;
    case TempoAnalysis::Status::Error:
      confidence = tr("Could not read the file");
      break;
    case TempoAnalysis::Status::Cancelled:
      break;
  }
  table_->item(dialog_row, Column_Confidence)->setText(confidence);

  UpdateStatus();
  if (finished_ == rows_.count()) Q_EMIT AnalysisFinished();

}

void TagTempoDialog::SetTempo(const int dialog_row, const double bpm, const bool checked) {

  // Whole numbers, since that's what most tags and players use.
  const QString text = TagTableModel::BpmText(qRound(bpm));
  if (TagTableModel::ParseBpm(text) <= 0.0) return;

  updating_ = true;
  QTableWidgetItem *item = table_->item(dialog_row, Column_New);
  item->setText(text);
  item->setData(kRole_Bpm, bpm);
  table_->item(dialog_row, Column_File)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
  updating_ = false;
  UpdateStatus();

}

void TagTempoDialog::ItemChanged(QTableWidgetItem *item) {

  if (updating_) return;

  if (item->column() == Column_New) {
    const double bpm = TagTableModel::ParseBpm(item->text());
    updating_ = true;
    // The text is shown like it's written, a text which is not a tempo is removed.
    item->setText(TagTableModel::BpmText(bpm));
    item->setData(kRole_Bpm, bpm);
    table_->item(item->row(), Column_File)->setCheckState(bpm > 0.0 ? Qt::Checked : Qt::Unchecked);
    updating_ = false;
  }
  UpdateStatus();

}

void TagTempoDialog::MultiplySelected(const double factor) {

  const QModelIndexList indexes = table_->selectionModel()->selectedRows();
  for (const QModelIndex &idx : indexes) {
    const QTableWidgetItem *item = table_->item(idx.row(), Column_New);
    if (item->text().isEmpty()) continue;
    SetTempo(idx.row(), item->data(kRole_Bpm).toDouble() * factor, true);
  }

}

void TagTempoDialog::Tap() {

  const int dialog_row = table_->currentRow();
  if (dialog_row < 0) return;

  if (!tap_timer_.isValid()) tap_timer_.start();
  if (dialog_row != tap_row_) tapper_.Reset();
  tap_row_ = dialog_row;
  tapper_.AddTap(tap_timer_.elapsed());

  const std::optional<double> bpm = tapper_.Bpm();
  if (bpm) {
    SetTempo(dialog_row, *bpm, true);
    button_tap_->setText(tr("Tap along: %1").arg(qRound(*bpm)));
  }
  else {
    button_tap_->setText(tr("Keep tapping... (%1)").arg(tapper_.count()));
  }

}

QList<TagTableModel::Change> TagTempoDialog::Changes() const {

  QList<TagTableModel::Change> changes;
  for (int dialog_row = 0; dialog_row < rows_.count(); ++dialog_row) {
    if (table_->item(dialog_row, Column_File)->checkState() != Qt::Checked) continue;
    const QString text = table_->item(dialog_row, Column_New)->text();
    if (text.isEmpty() || text == table_->item(dialog_row, Column_Current)->text()) continue;
    changes << TagTableModel::Change{rows_.at(dialog_row), u"bpm"_s, text};
  }
  return changes;

}

void TagTempoDialog::UpdateStatus() {

  const bool finished = finished_ >= rows_.count();
  progress_->setValue(finished_);
  progress_->setVisible(!finished);

  const bool selected = table_->selectionModel()->hasSelection();
  button_half_->setEnabled(selected);
  button_double_->setEnabled(selected);
  // One song is played at a time.
  button_tap_->setEnabled(table_->selectionModel()->selectedRows().count() == 1);

  label_status_->setText(tr("%n file(s) will be changed", "", static_cast<int>(Changes().count())));

}
