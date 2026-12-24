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

#ifndef TAGLYRICSPANEL_H
#define TAGLYRICSPANEL_H

#include <QWidget>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "songeditor/lyricssearchtype.h"

class QEvent;
class QTabWidget;
class LyricsFetcher;
class LyricsProviders;
class LyricsSearchDialog;
class LyricsSearchResult;
class LyricsTab;
class TagTableModel;

// The tab with the lyrics and the synchronized lyrics of the selected files in the tag table, the changes go to the model like the fields.
class TagLyricsPanel : public QWidget {
  Q_OBJECT

 public:
  explicit TagLyricsPanel(TagTableModel *model, const SharedPtr<LyricsProviders> lyrics_providers, QWidget *parent = nullptr);

  // Shows the lyrics of the rows, what was typed is dropped.
  void SetRows(const QList<int> &rows);
  // Adds what was typed to the changes of the rows it was typed for.
  void Commit();
  void Discard();
  // Whether something was typed which is not in the changes yet.
  bool HasTypedText() const;
  // Shows the lyrics or the synchronized lyrics.
  void ShowSynced(const bool synced);
  // The rows are not valid anymore.
  void CancelSearch();

  LyricsTab *lyrics_tab(const bool synced) const { return synced ? synced_lyrics_tab_ : lyrics_tab_; }

  // Where the lyrics can be saved for the song.
  static bool IsStorageAvailable(const Song &song, const Song::StorageType storage_type, const bool synced);
  static bool IsLyricsSupported(const Song &song, const bool synced);
  // The storage of the song, or where new lyrics are saved when it has none.
  static Song::StorageType StorageOrDefault(const Song &song, const bool synced);
  // Whether the text can be saved as synchronized lyrics.
  static bool IsValidSyncedLyrics(const QString &text);

 Q_SIGNALS:
  void Typed();

 protected:
  bool eventFilter(QObject *o, QEvent *e) override;

 private Q_SLOTS:
  void FetchLyrics();
  void LyricsFetched(const quint64 id, const LyricsSearchResult &result);
  void SearchLyrics();

 private:
  void SetLyrics(const QList<int> &rows, const bool synced, const QString &text, const QString &description);
  void SetStorage(const bool synced, const int index);
  void SetSearchType(const LyricsTab *lyrics_tab, const int index);
  void UpdateTab(const bool synced);
  void UpdateSearch();
  void UpdateFetchStatus();
  void SetStatus(const QString &text);

  struct Request {
    int row;
    bool synced;
  };

  TagTableModel *model_;
  const SharedPtr<LyricsProviders> lyrics_providers_;
  QTabWidget *tabs_;
  LyricsTab *lyrics_tab_;
  LyricsTab *synced_lyrics_tab_;
  LyricsFetcher *lyrics_fetcher_;
  LyricsSearchDialog *lyrics_search_dialog_;
  LyricsSearchType search_type_;
  QList<int> rows_;
  bool updating_;
  bool typed_[2];
  QHash<quint64, Request> requests_;
  int requests_count_;
  QSet<int> rows_searched_;
  QSet<int> rows_found_;
};

#endif  // TAGLYRICSPANEL_H
