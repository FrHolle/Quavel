/*
 * Strawberry Music Player
 * Copyright 2027, Strawberrytag contributors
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

#ifndef TAGSYNCDIALOG_H
#define TAGSYNCDIALOG_H

#include <QDialog>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include "core/song.h"
#include "includes/shared_ptr.h"
#include "tagsyncmodule.h"

class QComboBox;
class QLabel;
class QPoint;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;
class CollectionBackend;

// Shows the changed tags of the other devices by album, file and field. The user decides for each field, nothing is written here: the values are
// taken over to the tag table, which has to be saved.
class TagSyncDialog : public QDialog {
  Q_OBJECT

  friend class TagSyncDialogTestAccess;

 public:
  explicit TagSyncDialog(TagSyncModule *module, const SharedPtr<CollectionBackend> collection_backend, QWidget *parent = nullptr);

  // More files at once take too long to open in the tag table.
  static constexpr int kMaxFiles = 500;

  // One line of plain text. Characters that change the direction of the text are shown, otherwise a name could look like another one.
  static QString DisplayText(const QString &field, const QStringList &values);
  static QString FieldTitle(const QString &field);

 Q_SIGNALS:
  // The songs have to be opened in the tag table, and when they are open, the values of Accept() have to be applied there.
  void TakeOver(const SongList &songs, const QList<TagSyncModule::Choice> &choices);
  void SearchCover(const Song &song);

 private:
  enum Column { Column_Name = 0, Column_Here, Column_Before, Column_Other, Column_State, Column_Decision, ColumnCount };
  enum class Kind { Group, File, Field, Cover, Info };
  enum class Action { Later, TakeOver, KeepForAll, Decline, Seen };
  enum class Filter { All, Ready, Conflicts, NotMatched };

  struct Option {
    Action action;
    QString text;
    QStringList value;
  };

  void UpdateProposals();
  void AddProposal(const TagProposal &proposal, const int index);
  QTreeWidgetItem *GroupItem(const QString &title, const bool expanded);
  void AddOptions(QTreeWidgetItem *item, const QList<Option> &options, const int current);
  void SetCurrent(QTreeWidgetItem *item, const int current);
  const Option *CurrentOption(const QTreeWidgetItem *item) const;
  // Sets the decision of all fields below the item that have it. With TakeOver, a conflict of several values stays open.
  void SetAction(QTreeWidgetItem *item, const Action action);
  QList<QTreeWidgetItem*> DecisionItems() const;
  void ApplyFilter();
  void UpdateButtons();
  void ShowMenu(const QPoint &pos);
  void ShowDetails();
  void ChooseFile(const TagChange &change);
  void Apply();

 private:
  TagSyncModule *module_;
  SharedPtr<CollectionBackend> collection_backend_;
  QComboBox *filter_;
  QTreeWidget *tree_;
  QLabel *label_details_;
  QLabel *label_status_;
  QPushButton *button_apply_;
  QHash<QString, QTreeWidgetItem*> groups_;
  QHash<const QTreeWidgetItem*, QList<Option>> options_;
  // What the user chose, by song and field, so it's still there after the proposals were made again. Only for the same versions.
  QHash<QString, int> chosen_;
  bool updating_;
};

#endif  // TAGSYNCDIALOG_H
