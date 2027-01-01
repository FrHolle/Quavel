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

#ifndef TAGTABLEEDITOR_H
#define TAGTABLEEDITOR_H

#include <functional>
#include <optional>
#include <utility>

#include <QDialog>
#include <QList>
#include <QMap>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QUrl>
#include <QByteArray>
#include <QSize>
#include <QString>
#include <QStringList>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "tagconverterdialog.h"
#include "tagsaveundo.h"
#include "tagtablemodel.h"

class QTableView;
class QBoxLayout;
class QPushButton;
class QComboBox;
class QStringListModel;
class QLabel;
class QToolBar;
class QToolButton;
class MarqueeToolButton;
class QMenu;
class QTabWidget;
class QAction;
class QCloseEvent;
class QMimeData;
class QEvent;
class QPoint;

class NetworkAccessManager;
class TaggerClient;
class CollectionBackend;
class AlbumCoverLoader;
class CurrentAlbumCoverLoader;
class CoverProviders;
class LyricsProviders;
class StreamingServices;
class CredentialsManager;
class AlbumCoverChoiceController;
class AlbumCoverImageResult;
class TagCoverFiles;
class TagCoverTab;
class TagLyricsPanel;
class TagMoreTab;
class TagSaveJob;
class TagUndoJob;
class TagTableFilterModel;
struct TagChangeEdit;

// A Mp3tag-like editor: the songs are shown in a table with one row per file, the tags can be edited in the cells,
// or for all selected files at once in the field panel, where different values are shown as <keep>.
// The cover, the lyrics and all other tags are in their own tabs, all changes are written together when saving.
// It has the converters filename - tag, tag - filename and tag - tag.
class TagTableEditor : public QDialog {
  Q_OBJECT

  friend class TagTableEditorTestAccess;

 public:
  explicit TagTableEditor(const SharedPtr<NetworkAccessManager> network,
                          const SharedPtr<TaggerClient> tagger_client,
                          const SharedPtr<CollectionBackend> collection_backend,
                          const SharedPtr<AlbumCoverLoader> albumcover_loader,
                          const SharedPtr<CurrentAlbumCoverLoader> current_albumcover_loader,
                          const SharedPtr<CoverProviders> cover_providers,
                          const SharedPtr<LyricsProviders> lyrics_providers,
                          const SharedPtr<StreamingServices> streaming_services,
                          const SharedPtr<CredentialsManager> credentials_manager,
                          QWidget *parent = nullptr);
  ~TagTableEditor() override;

  // Returns whether a song can be edited in the tag table: a local file which is not part of a cue sheet.
  static bool IsSupported(const Song &song);

  // Reads the tags of a song again from its file, keeping the collection data like the ID and the play count, see ReloadSong(). Can be used in any thread.
  static Song ReadSong(const SharedPtr<TaggerClient> tagger_client, const Song &table_song, QMap<QString, QStringList> *properties, bool *success = nullptr);
  // The song for the tag table, with the values of the fields with several values joined with the separator, properties are the text tags of the file.
  static Song TableSong(const Song &song, const QMap<QString, QStringList> &properties);

  // Sets the songs to edit, returns false when the current songs have unsaved changes and the user cancelled, or chose to save them.
  // When they are saved, the songs are set after saving without errors. opened is called when the songs are set, also when it's later.
  // Songs which are not supported are left out, the status shows how many.
  bool SetSongs(const SongList &songs, const std::function<void()> &opened = std::function<void()>());

  // Adds the values of other devices to the changes, as one step. A value is left out when the file is not open or has another value than the one
  // the user decided it for, returns how many.
  int ApplyTagChanges(const QList<TagChangeEdit> &edits);

  // Asks for a folder and opens its audio files, without adding them to the collection.
  void OpenFolder();
  // Opens the audio files in the directory, and in its subdirectories with subdirectories, returns false when there are none, the user cancelled, or they are opened after saving the current files.
  bool OpenFolder(const QString &directory, const bool subdirectories);

  // Opens the files, and the audio files of directories, like from the file browser. opened is called when they are opened, also when it's after saving the current files.
  bool OpenFiles(const QStringList &paths, const std::function<void()> &opened = std::function<void()>());

  // The audio files in the directory, sorted like a file manager does, at most max_files.
  static QStringList AudioFilesInFolder(const QString &directory, const bool subdirectories, const qsizetype max_files);

  // The most files opened from a folder, reading more would take too long.
  static constexpr qsizetype kMaxFolderFiles = 10000;

  // The tabs next to the table.
  enum class Tab {
    Tags = 0,
    Cover,
    Lyrics,
    More
  };
  void ShowTab(const Tab tab);
  // Finds the tags of the files by how they sound, with their fingerprints. Does nothing when built without the tag fetcher.
  void IdentifySongs();
  // Shows the tab with the lyrics, with the lyrics or the synced lyrics.
  void ShowSyncedLyrics(const bool synced);

  // Shows the song which is playing, an invalid song when nothing is playing.
  void SetPlayingSong(const Song &song);

  void reject() override;

  // Covers are small, a larger file is not an image to use as cover.
  static constexpr qint64 kMaxCoverFileSize = 64LL * 1024 * 1024;

  // Returns whether the mime data has an image, or a local image file which can be used as cover, like a dragged or copied image.
  // Only the header of the file is read, so it can be used for every drag entering the cover and for the context menu.
  static bool MimeDataHasCover(const QMimeData *mime_data);

  // Returns the image data of an image or a local image file in the mime data, like a dropped or pasted image.
  // Only regular files up to kMaxCoverFileSize are read, so a named pipe or a device like /dev/zero doesn't block or fill the memory.
  static QByteArray CoverDataFromMimeData(const QMimeData *mime_data, QString *mimetype);

 Q_SIGNALS:
  void Error(const QString &message);
  // Emitted after saving, with the URLs the songs had before saving and the saved songs, which can have a new URL when the file was renamed.
  // rated_files are the URLs before saving of the files with a changed rating, cover_files of the ones whose cover in the collection was changed, and statistics_files of the ones with other play statistics.
  void SongsSaved(const QList<QUrl> &old_urls, const SongList &songs, const QSet<QUrl> &rated_files, const QSet<QUrl> &cover_files, const QSet<QUrl> &statistics_files);
  // Emitted after saving, and with undone after the last saving was taken back, with the URLs from before and the songs as they are now.
  void TagsSaved(const QList<QUrl> &old_urls, const SongList &songs, const bool undone);
  // The window was closed, or has other files now.
  void EditsDiscarded();
  // Adds the files to a new playlist of Strawberry, the receiver deletes the mime data.
  void AddToPlaylist(QMimeData *mimedata);
  // Emitted when the files of a folder were opened, they are not from a playlist.
  void FolderOpened();

 protected:
  void closeEvent(QCloseEvent *e) override;
  // Handles the context menu, double click and dropped images on the cover.
  bool eventFilter(QObject *o, QEvent *e) override;

 private Q_SLOTS:
  void SelectionChanged();
  // The user selected other files: what was typed in the fields is applied to the previous files, or they are selected again when it can't be used.
  void TableSelectionChanged();
  void RestoreFieldPanelSelection();
  // The songs were changed, but not the selection, so values typed in the field panel are kept.
  void SongsChanged();
  // Applies the changed fields to the files they are shown for, as one step.
  void ApplyFieldPanel();
  void Save();
  // Takes back the last saving, also the covers, the lyrics and the names of the files, changes which are not saved are kept.
  void UndoLastSave();
  void PreviousFile();
  void NextFile();
  void Reload();
  void FilenameToTag();
  void TagToFilename();
  void TagToTag();
  void TagSources();
  void Actions();
  void QuickAction();
  void RunActionGroup(const int index);
  void EstimateTempo();
  void ExportCsv();
  void ExportHtml();
  void ExportTemplate();
  void CreatePlaylist();
  void SavePlaylistFile();
  void UpdateStatus();
  // Selects the file which is playing, when it's open.
  void ShowPlayingFile();
  // Shows the checks with the number of files found by them in the menu.
  void UpdateChecksMenu();
  void ShowAllFiles();
  void ShowCoverMenu(const QPoint &global_pos);
  void LoadCoverFromFile();
  void LoadCoverFromURL();
  void SearchCover();
  void PasteCover();
  void CopyCover();
  void SaveCoverToFile();
  void ShowCover();
  void RemoveCover();
  // Shows no cover for the songs in the collection.
  void UnsetCover();
  // Forgets the cover chosen or unset in the collection.
  void ResetCover();
  // Removes the embedded covers and deletes the cover files, after asking.
  void DeleteCover();

 private:
  QList<int> SelectedRows() const;
  // All rows are the shown ones, files hidden by the checks are never changed by an action.
  QList<int> SelectedOrAllRows() const;
  // The rows for completing the tags and the album search, all shown files when the user has not selected any yet.
  QList<int> RowsForOnlineSearch() const;
  // Limits the table to the files found by the checks selected in the menu, keeping the selection of the files which are still shown.
  void ApplyChecks();
  // The selected or all rows in the order they are shown, and the visible columns in their shown order, for the export.
  QList<int> RowsInViewOrder() const;
  QList<int> VisibleColumns() const;
  void Export(const bool html);
  // Reads and shows the files, directory is the folder they are from, or empty.
  bool ShowFiles(const QStringList &filenames, const QString &directory);
  // Shows the songs which were read for the tag table.
  void ShowSongs(const SongList &table_songs, const QList<QMap<QString, QStringList>> &properties = QList<QMap<QString, QStringList>>());
  void RunConverter(const TagConverterDialog::Mode mode);
  // Asks to save unsaved changes before an action, returns whether the action can continue now.
  // Saving is asynchronous, so when the user chose to save, it returns false and continue_action is called when everything was saved without errors.
  bool MaybeSave(const QString &question, const std::function<void()> &continue_action);
  // The songs with the new URLs of the files which were renamed by the last saving.
  SongList SongsWithNewUrls(const SongList &songs) const;
  // Reads the tags of a song again from its file, keeping the collection data like the ID and the play count.
  // The result has the text of the fields as the tagger reads it, also for a song of the tag table with the values joined with the separator.
  // When properties is set, it gets the text tags of the file from the same reading, for TableSong().
  Song ReloadSong(const Song &table_song, QMap<QString, QStringList> *properties = nullptr) const;
  // Reads the song again from its file for the tag table, the file is read once.
  Song ReloadTableSong(const Song &table_song, Song *song = nullptr, QMap<QString, QStringList> *song_properties = nullptr) const;
  // Reads the files again and discards the changes of the rows.
  void ReloadRows(const QList<int> &rows);
  // Reads the files again after something was written to them, and keeps the changes which are not saved.
  // Returns the songs as they are in the files, without the changes and with the text of the fields as the tagger reads it, for the collection and the playlist.
  // The data which is not from the files, like the lyrics in the database, is from base_songs when set, otherwise from the original songs of the rows.
  // The changes which are not saved are marked when their fields were changed in the files too, unless mark_changed is false.
  SongList RefreshRows(const QList<int> &rows, const SongList &base_songs = SongList(), const bool mark_changed = true);
  // Returns false after a warning when a file can't get its new name.
  bool CheckNewFilenames();
  // Returns false after a warning when synced lyrics can't be saved, and shows them.
  bool CheckSyncedLyrics();
  // The table and the tabs can't be used while saving, the rows are set again.
  void SetEditingEnabled(const bool enabled);
  void SaveJobFinished(const int row, const TagSaveJob *job);
  // Shows the new cover of the song when it's the current song.
  void CoverSaved(const QUrl &old_url, const Song &song);
  // The other open songs which used the deleted cover files don't have them anymore.
  void UpdateDeletedCoverFiles(const QSet<QString> &filenames);
  void SaveFinished();
  void UndoJobFinished(const TagUndoJob *job);
  void UndoLastSaveFinished();
  void UpdateUndoLastSave();
  // The compact view shows the fields and the cover of one file, without the table. Changes which are not saved are kept.
  // Returns false when the view was not changed, because a field has a text which can't be used.
  bool SetCompact(const bool compact);
  // The row of the table which is shown in the compact view, sorted and filtered like the table.
  int CurrentViewRow() const;
  void ShowViewRow(const int view_row);
  // Adds the tags which were found for the files to the changes, as one step, the first song has the URL of the file, the second the tags.
  void ApplyIdentifiedSongs(const QList<std::pair<Song, Song>> &identified_songs);
  static QString UndoLastSaveToolTip();
  // The value of a field in the field panel, nothing when the values of the files are kept.
  std::optional<QString> FieldPanelValue(const QString &field) const;
  // Returns whether values were typed in the field panel which are not applied to the selected files yet.
  bool FieldPanelHasChanges() const;
  // Returns why a value typed in the field panel can't be applied, empty when all can be applied.
  QString FieldPanelError() const;
  // Returns why the text of the field can't be used, or an empty string.
  QString FieldError(const QString &field) const;
  void ApplyFields(const QStringList &fields);
  // The field was left, or enter was pressed in it, its value is applied to the selected files. A text which can't be used stays in the field and is marked.
  void FinishField(const QString &field, const bool show_warning);
  // Finishes the fields which were left while the files were saved.
  void FinishFieldsWithoutFocus();
  void MarkFieldError(const QString &field, const QString &error);
  void SelectRows(const QList<int> &rows);
  // Returns why the value can't be used for the field, empty when it can be used.
  QString ValueError(const QString &field, const QString &value) const;
  // Takes over the text of a cell which is still being edited, returns false after a warning when it can't be used, then the cell keeps its value.
  bool CommitCellEditor();
  bool HasUnsavedChanges() const;
  void SaveAndClose();
  void CloseWindow();
  // Takes over the text of an edited cell and the values typed in the field panel as changes, returns false after a warning when a value can't be used.
  bool ApplyInput();
  // Takes over what was typed in the tabs with the lyrics and all tags.
  void CommitTabs();
  void UpdateTabs();
  void UpdateTabTitles(const QList<int> &rows);
  // Shows the tab with the field and gives it the focus.
  void ShowField(const QString &field);
  void ShowFieldWithError();
  void UpdateFieldPanel(const QList<int> &rows);
  // Reads the genres of the collection in another thread.
  void LoadCollectionGenres();
  // The genres which can be chosen are the ones of the collection and of the open files, also when they are not saved yet.
  void UpdateGenres();
  void UpdateCoverPreview(const QList<int> &rows);
  struct ShownCover {
    QByteArray data;
    QString source;
  };
  // The cover of the row with its changes: the new, the embedded, or the cover file from the collection.
  ShownCover CurrentCover(const int row) const;
  void CreateCoverActions();
  void UpdateCoverActions(const QList<int> &rows);
  AlbumCoverChoiceController *CoverChoiceController();
  // The changes for a new cover, in the image format from the settings, embedded and/or as cover file in the album directories.
  QList<TagTableModel::Change> CoverChanges(const QList<int> &rows, const QByteArray &image_data, const QString &mimetype, const bool embed, const bool cover_file, QString *error);
  // Adds the cover to the changes of the selected files, with the targets chosen in the tab with the cover.
  void StageCover(const QByteArray &image_data, const QString &mimetype);
  void StageCoverResult(const QList<int> &rows, const AlbumCoverImageResult &result);
  void StageCoverAction(const QList<int> &rows, const TagCover &cover, const QString &description);
  void LoadSettings();
  void SaveSettings();

  const SharedPtr<NetworkAccessManager> network_;
  const SharedPtr<TaggerClient> tagger_client_;
  const SharedPtr<CollectionBackend> collection_backend_;
  const SharedPtr<AlbumCoverLoader> albumcover_loader_;
  const SharedPtr<CurrentAlbumCoverLoader> current_albumcover_loader_;
  const SharedPtr<CoverProviders> cover_providers_;
  const SharedPtr<LyricsProviders> lyrics_providers_;
  const SharedPtr<StreamingServices> streaming_services_;
  const SharedPtr<CredentialsManager> credentials_manager_;

  TagTableModel *model_;
  TagTableFilterModel *proxy_;
  QTableView *table_;
  QToolBar *toolbar_;
  QAction *action_save_;
  QAction *action_undo_;
  QAction *action_redo_;
  QAction *action_undo_save_;
  QAction *action_compact_;
  // The actions of the toolbar for several files, which are not shown in the compact view.
  QList<QAction*> table_actions_;
  QWidget *table_panel_;
  QBoxLayout *panel_layout_;
  QPushButton *button_previous_;
  QPushButton *button_next_;
  bool compact_;
  QSize compact_size_;
  // The table view, while the compact view is shown.
  QByteArray table_geometry_;
  QSize table_size_;
  QByteArray table_splitter_state_;
  QToolButton *button_undo_save_;
  QMenu *menu_checks_;
  QToolButton *button_checks_;
  QToolButton *button_check_again_;
  QToolButton *button_show_all_;
  QLabel *label_checks_;
  QMap<QString, QComboBox*> field_combos_;
  QStringList collection_genres_;
  QStringListModel *genres_model_;
  // The first file is selected when files are opened, the user didn't select it.
  bool initial_selection_;
  // The files the fields are shown for.
  QList<int> field_panel_rows_;
  // The number of songs which were selected, but can't be edited in the table.
  int left_out_;
  bool restoring_selection_;
  QTabWidget *tabs_;
  TagCoverTab *cover_tab_;
  TagLyricsPanel *lyrics_panel_;
  TagMoreTab *more_tab_;
  AlbumCoverChoiceController *album_cover_choice_controller_;
  QAction *action_load_cover_ = nullptr;
  QAction *action_load_cover_url_ = nullptr;
  QAction *action_search_cover_ = nullptr;
  QAction *action_paste_cover_ = nullptr;
  QAction *action_copy_cover_ = nullptr;
  QAction *action_save_cover_ = nullptr;
  QAction *action_show_cover_ = nullptr;
  QAction *action_remove_cover_ = nullptr;
  QAction *action_unset_cover_ = nullptr;
  QAction *action_reset_cover_ = nullptr;
  QAction *action_delete_cover_ = nullptr;
  // The actions in the order of the menu, null is a separator.
  QList<QAction*> cover_actions_;
  QStringList field_panel_dirty_;
  QLabel *label_cover_;
  QLabel *label_cover_info_;
  QLabel *label_status_;
  MarqueeToolButton *button_playing_;
  QUrl playing_url_;
  bool updating_field_panel_;
  bool updating_checks_;

  QPointer<QWidget> focus_before_save_;

  // The folder the files were opened from, empty when they were opened from the collection or a playlist.
  QString folder_;

  // Saving state.
  int save_pending_;
  // Close the window when the running saving is finished without errors.
  bool close_after_save_;
  bool updating_rows_;
  // The action which waits for the running saving, called when it's finished without errors.
  std::function<void()> after_save_;
  // The new URLs of the files renamed by the last saving.
  QHash<QUrl, QUrl> renamed_files_;
  QStringList save_errors_;
  QList<QUrl> saved_old_urls_;
  SongList saved_songs_;
  QSet<QUrl> saved_rated_files_;
  QSet<QUrl> saved_cover_files_;
  QSet<QUrl> saved_statistics_files_;
  // The text tags which the format of a file doesn't have.
  QSet<QString> saved_unsupported_;
  QStringList saved_hidden_by_files_;
  SharedPtr<TagCoverFiles> cover_files_;
  SongList saved_collection_songs_;

  // The last saving, to take it back.
  QList<TagSaveUndo::Item> undo_save_items_;
  QList<TagSaveUndo::FileChange> undo_save_files_;
  // The running saving, or what is left of the last saving while it's taken back.
  QList<TagSaveUndo::Item> saving_undo_items_;
  QList<TagSaveUndo::FileChange> saving_undo_files_;
  QSet<QUrl> undone_cover_files_;
  // The number of files whose tags can't be taken back.
  int saved_without_undo_;
  int undone_files_;
};

#endif  // TAGTABLEEDITOR_H
