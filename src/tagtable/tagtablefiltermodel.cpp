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

#include "tagtablefiltermodel.h"
#include "tagtablemodel.h"

#include <algorithm>

using namespace Qt::Literals::StringLiterals;

TagTableFilterModel::TagTableFilterModel(TagTableModel *model, QObject *parent) : QSortFilterProxyModel(parent), model_(model) {
  setSourceModel(model_);
}

QList<TagTableFilterModel::Check> TagTableFilterModel::Checks() {

  return QList<Check>() << Check::NoTitle
                        << Check::NoArtist
                        << Check::NoAlbum
                        << Check::NoTrack
                        << Check::NoYear
                        << Check::NoGenre
                        << Check::NoCover
                        << Check::TitleIsFilename
                        << Check::UnderscoresInTags
                        << Check::UnderscoresInFilename;

}

QString TagTableFilterModel::CheckTitle(const Check check) {

  switch (check) {
    case Check::NoTitle: return tr("Without title");
    case Check::NoArtist: return tr("Without artist");
    case Check::NoAlbum: return tr("Without album");
    case Check::NoTrack: return tr("Without track number");
    case Check::NoYear: return tr("Without year");
    case Check::NoGenre: return tr("Without genre");
    case Check::NoCover: return tr("Without embedded cover");
    case Check::TitleIsFilename: return tr("Title is the file name");
    case Check::UnderscoresInTags: return tr("Underscores in title or artist");
    case Check::UnderscoresInFilename: return tr("Underscores in file name");
  }
  return QString();

}

QString TagTableFilterModel::CheckToolTip(const Check check) {

  switch (check) {
    case Check::NoCover: return tr("Cover files in the album folder are not taken into account.");
    case Check::UnderscoresInFilename: return tr("Underscores can be intended, for example as replacement for characters which are not allowed in file names.");
    default: return QString();
  }

}

bool TagTableFilterModel::Matches(const TagTableModel *model, const int row, const Check check) {

  if (row < 0 || row >= model->rowCount()) return false;

  const auto is_blank = [model, row](const QString &field) { return model->Value(row, field).trimmed().isEmpty(); };

  switch (check) {
    case Check::NoTitle: return is_blank(u"title"_s);
    case Check::NoArtist: return is_blank(u"artist"_s);
    case Check::NoAlbum: return is_blank(u"album"_s);
    case Check::NoTrack: return is_blank(u"track"_s);
    case Check::NoYear: return is_blank(u"year"_s);
    case Check::NoGenre: return is_blank(u"genre"_s);
    case Check::NoCover: return !model->entry(row).current.art_embedded();
    case Check::TitleIsFilename:{
      const QString title = model->Value(row, u"title"_s);
      const QString basename = model->Value(row, u"filename"_s);
      return !title.isEmpty() && (title.compare(basename, Qt::CaseInsensitive) == 0 || title.compare(QString(basename + u'.' + model->Value(row, u"extension"_s)), Qt::CaseInsensitive) == 0);
    }
    case Check::UnderscoresInTags: return model->Value(row, u"title"_s).contains(u'_') || model->Value(row, u"artist"_s).contains(u'_');
    case Check::UnderscoresInFilename: return model->Value(row, u"filename"_s).contains(u'_');
  }
  return false;

}

int TagTableFilterModel::MatchCount(const Check check) const {

  int count = 0;
  for (int row = 0; row < model_->rowCount(); ++row) {
    if (Matches(model_, row, check)) ++count;
  }
  return count;

}

void TagTableFilterModel::SetChecks(const QList<Check> &checks) {

  QSet<int> matching_rows;
  for (int row = 0; row < model_->rowCount(); ++row) {
    if (std::any_of(checks.begin(), checks.end(), [this, row](const Check check) { return Matches(model_, row, check); })) {
      matching_rows << row;
    }
  }

#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
  beginFilterChange();
#endif
  checks_ = checks;
  matching_rows_ = matching_rows;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
  endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
  invalidateRowsFilter();
#endif

}

bool TagTableFilterModel::IsRowShown(const int source_row) const {
  return checks_.isEmpty() || matching_rows_.contains(source_row);
}

bool TagTableFilterModel::filterAcceptsRow(const int source_row, const QModelIndex &source_parent) const {

  Q_UNUSED(source_parent)
  return IsRowShown(source_row);

}
