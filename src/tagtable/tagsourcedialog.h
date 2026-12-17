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

#ifndef TAGSOURCEDIALOG_H
#define TAGSOURCEDIALOG_H

#include <QDialog>
#include <QList>
#include <QMap>
#include <QString>
#include <QByteArray>

#include "credentialsmanager/credentialsreply.h"
#include "tagtablemodel.h"
#include "tagsourcesearch.h"

class QNetworkAccessManager;
class CredentialsManager;
class QComboBox;
class QLineEdit;
class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;
class QCheckBox;
class QDialogButtonBox;

// Searches a release at MusicBrainz or Discogs for the selected files of the tag table, assigns the tracks of the release to the files,
// and returns the tags to apply, and the cover.
class TagSourceDialog : public QDialog {
  Q_OBJECT

 public:
  // The Discogs token is stored with the credentials manager in the system keyring, not in the settings file.
  explicit TagSourceDialog(QNetworkAccessManager *network, CredentialsManager *credentials_manager, TagTableModel *model, const QList<int> &rows, QWidget *parent = nullptr);
  ~TagSourceDialog() override;

  // The tags of the assigned tracks for the selected fields.
  QList<TagTableModel::Change> Changes() const;

  bool apply_cover() const;
  bool embed_cover() const;
  bool save_cover_file() const;
  QByteArray cover_data() const { return cover_data_; }
  QString cover_mimetype() const { return cover_mimetype_; }

  // Which file gets which track of the release.
  struct Assignment {
    // One slot per track of the release, with the row of the file, or -1 when the track has no file.
    QList<int> track_rows;
    // The rows of the files without a track, they are not changed.
    QList<int> unassigned;
    int assigned_count() const;
  };

  // Sorts the rows by disc and track number of the files, or by file name when they have no unique track numbers.
  static QList<int> DefaultOrder(const TagTableModel *model, const QList<int> &rows);
  // The indexes of the tracks of the release on the given disc, or of all tracks for disc 0.
  static QList<int> TrackIndices(const TagSourceSearch::Release &release, const int disc);
  // The disc number in a file name or its directory, like "CD 2", "CD2" or "Disc 2", or 0.
  static int DiscFromPath(const QString &path);
  // The disc of a release with several discs the selected files belong to, from their disc tags or their file names, or 0 when it is unclear.
  static int DetectDisc(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release);
  // Assigns each file the track with the same track number on the given disc, or with the same disc and track number for disc 0.
  // The files without a matching track get the free tracks in order.
  static Assignment AssignByTrackNumber(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release, const int disc);
  // Assigns the files sorted by file name to the tracks of the given disc in order.
  static Assignment AssignInOrder(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release, const int disc);
  // Assigns the files to the tracks of the given disc whose title is the title of the file, or is contained in it or in the file name.
  // The files without such a track are not assigned.
  static Assignment AssignByTitle(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release, const int disc);
  // Gives the file the track, the file it had before is removed from it, the previous file of the track gets no track.
  // With row -1 the track gets no file.
  static void AssignFileToTrack(Assignment *assignment, const int row, const int track_index);
  // Whether the files and the tracks of the given disc all have a length, so the files can be assigned by length.
  static bool LengthsKnown(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release, const int disc);
  // Assigns the files to the tracks of the given disc by the smallest differences of the lengths.
  static Assignment AssignByDuration(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release, const int disc);
  // The tags for the files in track_rows, the file at an index gets the track of the release with the same index.
  static QList<TagTableModel::Change> ChangesForRelease(const TagSourceSearch::Release &release, const QList<int> &track_rows, const QStringList &fields);

  void accept() override;

 private Q_SLOTS:
  void Search();
  void SourceChanged();
  void ReleasesFound(const TagSourceSearch::ReleaseList &releases, const QString &error);
  void ReleaseSelected();
  void ReleaseLoaded(const TagSourceSearch::Release &release, const QString &error);
  void CoverLoaded(const QUrl &url, const QByteArray &image_data, const QString &mimetype, const QString &error);
  void MoveUp();
  void MoveDown();
  void MatchByTrackNumber();
  void MatchInOrder();
  void MatchByDuration();
  void MatchByTitle();
  void ShowAssignmentMenu(const QPoint &pos);
  void DiscChanged();
  void UpdateAssignment();

 private:
  enum class MatchMethod {
    TrackNumber,
    Order,
    Duration,
    Title
  };

  void ApplyMatch(const MatchMethod method, const QString &message = QString());
  QString AssignmentStatus() const;
  void UpdateDiscs();
  void MoveCurrent(const int offset);
  // Swaps the files of two items of the assignment, an item is a track or a file without a track.
  void SwapItems(QTreeWidgetItem *item1, QTreeWidgetItem *item2);
  TagSourceSearch::Source CurrentSource() const;
  QStringList SelectedFields() const;
  void LoadSettings();
  void SaveSettings();
  void ReadDiscogsToken();
  void SaveDiscogsToken();
  void DiscogsTokenRead();
  void DiscogsTokenSaved();
  // Shows in the status when the token is not stored securely, because no system keyring is available.
  void ShowInsecureTokenStorage();
  // The message for a request which failed because of the Discogs token, empty for other errors.
  static QString DiscogsTokenErrorText(const TagSourceSearch::TokenError token_error, const QString &token);

  CredentialsManager *credentials_manager_;
  CredentialsReplyPtr read_token_reply_;
  CredentialsReplyPtr save_token_reply_;
  // The token which is stored in the keyring, or which is being saved there.
  QString saved_discogs_token_;
  // Saving the token failed, it's saved again when it's changed.
  bool save_token_failed_;
  TagSourceSearch *search_;
  TagTableModel *model_;
  const QList<int> rows_;
  Assignment assignment_;
  // The disc whose tracks are shown and assigned, 0 for all discs.
  int disc_;
  MatchMethod match_method_;
  TagSourceSearch::ReleaseList releases_;
  TagSourceSearch::Release release_;
  bool release_loaded_;
  // The tracks of the selected release are being loaded, when loading them failed, clicking the release again loads them again.
  bool release_loading_;
  // The title of the last search, and the index of the track of the loaded release with that title, or -1.
  QString search_title_;
  int found_track_index_;
  QByteArray cover_data_;
  QString cover_mimetype_;

  QComboBox *combobox_source_;
  QLineEdit *lineedit_artist_;
  QLineEdit *lineedit_album_;
  QLineEdit *lineedit_title_;
  QPushButton *button_search_;
  QLabel *label_discogs_token_;
  QLineEdit *lineedit_discogs_token_;
  QLabel *label_discogs_hint_;
  // Shows the token, so a token pasted after the one already in the field can be seen.
  QCheckBox *checkbox_show_discogs_token_;
  QTreeWidget *tree_releases_;
  QLabel *label_disc_;
  QComboBox *combobox_disc_;
  QTreeWidget *tree_assignment_;
  QMap<QString, QCheckBox*> field_checkboxes_;
  QCheckBox *checkbox_cover_;
  QCheckBox *checkbox_embed_cover_;
  QCheckBox *checkbox_cover_file_;
  QLabel *label_cover_;
  QLabel *label_status_;
  QDialogButtonBox *button_box_;
};

#endif  // TAGSOURCEDIALOG_H
