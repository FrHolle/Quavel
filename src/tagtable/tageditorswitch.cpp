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

#include "tageditorswitch.h"

#include <algorithm>

#include <QList>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QPushButton>
#include <QString>
#include <QTimer>

#include "core/iconloader.h"
#include "songeditor/songeditor.h"
#include "tagtableeditor.h"

using namespace Qt::Literals::StringLiterals;

TagEditorSwitch::TagEditorSwitch(SongEditor *editor)
    : QObject(editor),
      editor_(editor),
      button_box_(nullptr),
      switch_after_save_(false),
      save_error_(false) {

  // Named like in the menus.
  editor->setWindowTitle(tr("Edit track details"));

  // Dialogs of the editor, like the one to choose the fetched tags, are children of it and have a button box with the same name.
  const QList<QDialogButtonBox*> button_boxes = editor->findChildren<QDialogButtonBox*>(u"button_box"_s);
  for (QDialogButtonBox *button_box : button_boxes) {
    if (button_box->window() == editor->window()) button_box_ = button_box;
  }
  if (!button_box_) return;
  QPushButton *button = button_box_->addButton(tr("Edit tags..."), QDialogButtonBox::ActionRole);
  button->setObjectName(u"button_tag_table"_s);
  button->setIcon(IconLoader::Load(u"edit-rename"_s));
  button->setAutoDefault(false);
  button->setToolTip(tr("Closes this window and opens the same songs in the tag table, for example to rename the files or search the tags online."));
  QObject::connect(button, &QPushButton::clicked, this, &TagEditorSwitch::Switch);
  QObject::connect(editor, &SongEditor::accepted, this, &TagEditorSwitch::EditorAccepted);
  QObject::connect(editor, &SongEditor::Error, this, [this]() { save_error_ = true; });

}

void TagEditorSwitch::Switch() {

  if (switch_after_save_) return;

  const SongList songs = editor_->original_songs();
  if (songs.isEmpty()) return;
  if (!std::any_of(songs.begin(), songs.end(), [](const Song &song) { return TagTableEditor::IsSupported(song); })) {
    QMessageBox::information(editor_, tr("Edit tags"), tr("Only local files can be edited in the tag table, no streams and no tracks of a cue sheet."));
    return;
  }

  if (editor_->HasChanges()) {
    const QMessageBox::StandardButton button = QMessageBox::question(editor_, tr("Edit tags"), tr("There are unsaved changes. Save them before opening the tag table?"), QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (button == QMessageBox::Save) {
      switch_after_save_ = true;
      save_error_ = false;
      editor_->accept();
      // The buttons are disabled while saving, otherwise the saving was not started, like when the lyrics are not valid.
      if (button_box_->isEnabled()) switch_after_save_ = false;
      return;
    }
    if (button != QMessageBox::Discard) return;
  }

  editor_->reject();
  Q_EMIT OpenInTagTable(songs);

}

void TagEditorSwitch::EditorAccepted() {

  if (!switch_after_save_) return;
  switch_after_save_ = false;
  if (save_error_) return;

  // From the event loop, when the editor is finished with saving.
  const SongList songs = editor_->songs();
  QTimer::singleShot(0, this, [this, songs]() { Q_EMIT OpenInTagTable(songs); });

}
