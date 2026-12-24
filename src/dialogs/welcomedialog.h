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

#ifndef WELCOMEDIALOG_H
#define WELCOMEDIALOG_H

#include <QDialog>
#include <QString>
#include <QStringList>

class QIcon;
class QLabel;
class QPushButton;
class QVBoxLayout;

// Shown once, at the first start with an empty profile: the ways to get to the music, everything in it can be skipped.
class WelcomeDialog : public QDialog {
  Q_OBJECT

 public:
  explicit WelcomeDialog(QWidget *parent = nullptr);

  // Returns false when the folder can't be used for the collection, error tells why.
  bool AddMusicFolder(const QString &path, QString *error = nullptr);

 Q_SIGNALS:
  void MusicFolderAdded(const QString &path);
  void OpenFolderInTagTable();

 private Q_SLOTS:
  void ChooseMusicFolder();
  void TagTableClicked();

 private:
  QVBoxLayout *AddStep(QVBoxLayout *layout, const QIcon &icon, const QString &title, const QString &text);

  QLabel *label_folders_;
  QPushButton *button_close_;
  QStringList folders_;
};

#endif  // WELCOMEDIALOG_H
