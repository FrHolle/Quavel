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

#ifndef TAGEDITORSWITCH_H
#define TAGEDITORSWITCH_H

#include <QObject>

#include "core/song.h"

class QPushButton;
class QDialogButtonBox;
class SongEditor;

// Adds a button to the tag editor which opens its songs in the tag table instead, without changing the tag editor itself.
// Changes which are not saved are saved or discarded after asking.
class TagEditorSwitch : public QObject {
  Q_OBJECT

 public:
  // The switch is owned by the editor.
  explicit TagEditorSwitch(SongEditor *editor);

 Q_SIGNALS:
  // Emitted after the editor was closed.
  void OpenInTagTable(const SongList &songs);

 private Q_SLOTS:
  void Switch();
  void EditorAccepted();

 private:
  SongEditor *editor_;
  QDialogButtonBox *button_box_;
  // Open the tag table when the running saving is finished without errors.
  bool switch_after_save_;
  bool save_error_;
};

#endif  // TAGEDITORSWITCH_H
