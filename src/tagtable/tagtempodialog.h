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

#ifndef TAGTEMPODIALOG_H
#define TAGTEMPODIALOG_H

#include <atomic>

#include <QDialog>
#include <QElapsedTimer>
#include <QList>
#include <QString>
#include <QThreadPool>

#include "includes/shared_ptr.h"
#include "engine/tempoanalysis.h"
#include "tagtablemodel.h"
#include "tempotapper.h"

class QLabel;
class QProgressBar;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;

// Estimates the tempo of the files of the tag table in the background and shows it as a suggestion.
// The values can be halved, doubled, typed or tapped, only the checked files are changed.
class TagTempoDialog : public QDialog {
  Q_OBJECT

 public:
  explicit TagTempoDialog(TagTableModel *model, const QList<int> &rows, QWidget *parent = nullptr);
  ~TagTempoDialog() override;

  enum Column {
    Column_File = 0,
    Column_Current,
    Column_New,
    Column_Confidence,
    ColumnCount
  };

  // The changes for the checked files with a valid tempo.
  QList<TagTableModel::Change> Changes() const;

 Q_SIGNALS:
  // Emitted when all files were analyzed.
  void AnalysisFinished();

 private Q_SLOTS:
  void Tap();
  void ItemChanged(QTableWidgetItem *item);
  void UpdateStatus();

 private:
  void AnalyzeFile(const int dialog_row);
  void FileAnalyzed(const int dialog_row, const TempoAnalysis::Result &result);
  // Sets the new tempo of a file and whether the file is checked.
  void SetTempo(const int dialog_row, const double bpm, const bool checked);
  void MultiplySelected(const double factor);

  TagTableModel *model_;
  const QList<int> rows_;

  QTableWidget *table_;
  QPushButton *button_half_;
  QPushButton *button_double_;
  QPushButton *button_tap_;
  QProgressBar *progress_;
  QLabel *label_status_;

  QThreadPool thread_pool_;
  const SharedPtr<std::atomic<bool>> cancelled_;
  int finished_;
  bool updating_;

  TempoTapper tapper_;
  QElapsedTimer tap_timer_;
  int tap_row_;
};

#endif  // TAGTEMPODIALOG_H
