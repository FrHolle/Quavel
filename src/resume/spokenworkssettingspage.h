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

#ifndef SPOKENWORKSSETTINGSPAGE_H
#define SPOKENWORKSSETTINGSPAGE_H

#include <QString>
#include <QStringList>

#include "settings/settingspage.h"

class QCheckBox;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class SettingsDialog;

// Settings > Audiobooks: what is recognized as an audiobook, radio play or podcast, and how its position is kept.
class SpokenWorksSettingsPage : public SettingsPage {
  Q_OBJECT

 public:
  explicit SpokenWorksSettingsPage(SettingsDialog *dialog, QWidget *parent = nullptr);

  void Load() override;

  // The genres of a text with one genre per line, without empty lines and duplicates.
  static QStringList GenresFromText(const QString &text);

 private:
  void Save() override;
  void AddMark(QTableWidget *table, const QString &key, const QString &mark);
  static void RemoveSelected(QTableWidget *table);
  static QTableWidget *CreateTable(const QString &title, QWidget *parent);

 private Q_SLOTS:
  void AddFolder();

 private:
  QCheckBox *enabled_;
  QCheckBox *ask_;
  QCheckBox *music_normal_speed_;
  QPlainTextEdit *genres_;
  QTableWidget *folders_;
  QTableWidget *albums_;
  QPushButton *add_folder_;
  QPushButton *remove_folder_;
  QPushButton *remove_album_;
  QSpinBox *expiry_audiobook_;
  QSpinBox *expiry_drama_;
  QSpinBox *expiry_podcast_;
};

#endif  // SPOKENWORKSSETTINGSPAGE_H
