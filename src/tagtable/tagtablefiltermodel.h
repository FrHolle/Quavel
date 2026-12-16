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

#ifndef TAGTABLEFILTERMODEL_H
#define TAGTABLEFILTERMODEL_H

#include <QSortFilterProxyModel>
#include <QList>
#include <QSet>
#include <QString>

class TagTableModel;

// Sorts the tag table, and limits it to the files with incomplete tags found by the checks.
// The files are only checked when the checks are set, so a file stays in the table while its tags are edited.
class TagTableFilterModel : public QSortFilterProxyModel {
  Q_OBJECT

 public:
  explicit TagTableFilterModel(TagTableModel *model, QObject *parent = nullptr);

  enum class Check {
    NoTitle,
    NoArtist,
    NoAlbum,
    NoTrack,
    NoYear,
    NoGenre,
    NoCover,
    TitleIsFilename,
    UnderscoresInTags,
    UnderscoresInFilename
  };

  static QList<Check> Checks();
  static QString CheckTitle(const Check check);
  static QString CheckToolTip(const Check check);

  // Returns whether the current, possibly not saved tags of the row have the problem. Only uses the loaded tags, the file is not read.
  static bool Matches(const TagTableModel *model, const int row, const Check check);
  int MatchCount(const Check check) const;

  // Shows the rows found by at least one of the checks, or all rows when there are no checks.
  // Setting the same checks again updates the rows.
  void SetChecks(const QList<Check> &checks);
  const QList<Check> &checks() const { return checks_; }
  bool is_filtered() const { return !checks_.isEmpty(); }

  bool IsRowShown(const int source_row) const;

 protected:
  bool filterAcceptsRow(const int source_row, const QModelIndex &source_parent) const override;

 private:
  TagTableModel *model_;
  QList<Check> checks_;
  QSet<int> matching_rows_;
};

#endif  // TAGTABLEFILTERMODEL_H
