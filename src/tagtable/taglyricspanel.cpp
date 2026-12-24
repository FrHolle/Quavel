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

#include "taglyricspanel.h"

#include <algorithm>
#include <optional>

#include <QComboBox>
#include <QEvent>
#include <QFont>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTextDocument>
#include <QVBoxLayout>

#include "constants/collectionsettings.h"
#include "constants/timeconstants.h"
#include "core/settings.h"
#include "lyrics/lyricsfetcher.h"
#include "lyrics/lyricssearchresult.h"
#include "songeditor/lyricssearchdialog.h"
#include "songeditor/lyricstab.h"
#include "utilities/lrcutils.h"
#include "widgets/textedit.h"
#include "tagtablemodel.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr char kSettingsGroup[] = "TagTableEditor";
constexpr char kSearchType[] = "lyrics_search_type";

QString TextField(const bool synced) { return synced ? u"synced_lyrics_text"_s : u"lyrics_text"_s; }
QString StorageField(const bool synced) { return synced ? u"synced_lyrics_storage"_s : u"lyrics_storage"_s; }
QString Text(const Song &song, const bool synced) { return synced ? song.synced_lyrics() : song.lyrics(); }
Song::StorageType Storage(const Song &song, const bool synced) { return synced ? song.synced_lyrics_storage_type() : song.lyrics_storage_type(); }

}  // namespace

TagLyricsPanel::TagLyricsPanel(TagTableModel *model, const SharedPtr<LyricsProviders> lyrics_providers, QWidget *parent)
    : QWidget(parent),
      model_(model),
      lyrics_providers_(lyrics_providers),
      tabs_(new QTabWidget(this)),
      lyrics_tab_(new LyricsTab(false, this)),
      synced_lyrics_tab_(new LyricsTab(true, this)),
      lyrics_fetcher_(nullptr),
      lyrics_search_dialog_(nullptr),
      search_type_(LyricsSearchType::Both),
      updating_(false),
      typed_{false, false},
      requests_count_(0) {

  QVBoxLayout *layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  tabs_->setObjectName(u"lyrics_tabs"_s);
  tabs_->setDocumentMode(true);
  tabs_->addTab(lyrics_tab_, tr("Lyrics"));
  tabs_->addTab(synced_lyrics_tab_, tr("Synced lyrics"));
  layout->addWidget(tabs_);

  {
    Settings s;
    s.beginGroup(QLatin1String(kSettingsGroup));
    const int search_type = s.value(kSearchType, static_cast<int>(LyricsSearchType::Both)).toInt();
    if (search_type >= static_cast<int>(LyricsSearchType::Lyrics) && search_type <= static_cast<int>(LyricsSearchType::Both)) search_type_ = static_cast<LyricsSearchType>(search_type);
    s.endGroup();
  }

  for (const bool synced : {false, true}) {
    LyricsTab *tab = lyrics_tab(synced);
    tab->lyrics()->setAccessibleName(synced ? tr("Synced lyrics") : tr("Lyrics"));
    // The tab key goes to the next control, lyrics don't have tabs.
    tab->lyrics()->setTabChangesFocus(true);
    tab->lyrics()->installEventFilter(this);
    tab->search_type()->setCurrentIndex(tab->search_type()->findData(static_cast<int>(search_type_)));
    QObject::connect(tab->lyrics(), &QPlainTextEdit::textChanged, this, [this, synced]() {
      if (updating_ || rows_.isEmpty()) return;
      typed_[synced ? 1 : 0] = true;
      Q_EMIT Typed();
    });
    QObject::connect(tab, &LyricsTab::StorageChanged, this, [this, synced](const int index) { SetStorage(synced, index); });
    QObject::connect(tab, &LyricsTab::SearchTypeChanged, this, [this, tab](const int index) { SetSearchType(tab, index); });
    QObject::connect(tab, &LyricsTab::FetchLyrics, this, &TagLyricsPanel::FetchLyrics);
    QObject::connect(tab, &LyricsTab::SearchLyrics, this, &TagLyricsPanel::SearchLyrics);
  }
  SetRows(QList<int>());

}

bool TagLyricsPanel::IsStorageAvailable(const Song &song, const Song::StorageType storage_type, const bool synced) {

  switch (storage_type) {
    case Song::StorageType::None:
      return false;
    case Song::StorageType::Database:
      return song.is_local_collection_song();
    case Song::StorageType::Tag:
      return synced ? song.synced_lyrics_supported() : song.lyrics_supported();
    case Song::StorageType::File:
      // Only the collection watcher reads LRC files, other songs would lose the lyrics when they are read again.
      return synced && song.is_local_collection_song();
  }
  return false;

}

bool TagLyricsPanel::IsLyricsSupported(const Song &song, const bool synced) {
  return IsStorageAvailable(song, Song::StorageType::Tag, synced) || IsStorageAvailable(song, Song::StorageType::Database, synced);
}

Song::StorageType TagLyricsPanel::StorageOrDefault(const Song &song, const bool synced) {

  if (IsStorageAvailable(song, Storage(song, synced), synced)) return Storage(song, synced);

  // The same setting as for the lyrics in the context.
  Settings s;
  s.beginGroup(CollectionSettings::kSettingsGroup);
  const bool save_to_tags = s.value(CollectionSettings::kSaveLyrics, CollectionSettings::kDefaultSaveLyrics).toBool();
  s.endGroup();
  const Song::StorageType preferred = save_to_tags ? Song::StorageType::Tag : Song::StorageType::Database;
  if (IsStorageAvailable(song, preferred, synced)) return preferred;
  const Song::StorageType other = save_to_tags ? Song::StorageType::Database : Song::StorageType::Tag;
  return IsStorageAvailable(song, other, synced) ? other : Song::StorageType::None;

}

bool TagLyricsPanel::IsValidSyncedLyrics(const QString &text) {

  if (text.isEmpty()) return true;
  const std::optional<Utilities::LRCLines> lines = Utilities::ParseLRC(text);
  return lines.has_value() && !lines->isEmpty();

}

void TagLyricsPanel::ShowSynced(const bool synced) {
  tabs_->setCurrentWidget(lyrics_tab(synced));
}

bool TagLyricsPanel::HasTypedText() const { return typed_[0] || typed_[1]; }

void TagLyricsPanel::Discard() { typed_[0] = typed_[1] = false; }

void TagLyricsPanel::Commit() {

  // Adding the changes updates the tabs, so the text of both is taken first.
  const bool typed[2] = { typed_[0], typed_[1] };
  const QString texts[2] = { lyrics_tab_->lyrics()->toPlainText(), synced_lyrics_tab_->lyrics()->toPlainText() };
  const QList<int> rows = rows_;
  Discard();
  for (const bool synced : {false, true}) {
    if (typed[synced ? 1 : 0]) SetLyrics(rows, synced, texts[synced ? 1 : 0], synced ? tr("Edit synced lyrics") : tr("Edit lyrics"));
  }
  // Also when the text was no change, like only spaces.
  for (const bool synced : {false, true}) {
    if (typed[synced ? 1 : 0]) UpdateTab(synced);
  }

}

void TagLyricsPanel::SetLyrics(const QList<int> &rows, const bool synced, const QString &text, const QString &description) {

  const QString new_text = text.trimmed().isEmpty() ? QString() : text;
  QList<TagTableModel::Change> changes;
  for (const int row : rows) {
    if (row >= model_->rowCount()) continue;
    const TagTableModel::Entry &e = model_->entry(row);
    if (!IsLyricsSupported(e.current, synced)) continue;
    // Without lyrics before and after nothing is changed, also not where they would be saved.
    const Song::StorageType storage = new_text.isEmpty() && Text(e.original, synced).isEmpty() ? Storage(e.original, synced) : StorageOrDefault(e.current, synced);
    changes << TagTableModel::Change{row, TextField(synced), new_text};
    changes << TagTableModel::Change{row, StorageField(synced), QString::number(static_cast<int>(storage))};
  }
  model_->ApplyChanges(changes, description);

}

void TagLyricsPanel::SetStorage(const bool synced, const int index) {

  if (updating_ || index < 0) return;
  const Song::StorageType storage_type = static_cast<Song::StorageType>(lyrics_tab(synced)->storage()->itemData(index).toInt());
  Commit();
  QList<TagTableModel::Change> changes;
  for (const int row : std::as_const(rows_)) {
    const Song &song = model_->entry(row).current;
    // The other files keep where their lyrics are saved.
    if (IsStorageAvailable(song, storage_type, synced)) changes << TagTableModel::Change{row, StorageField(synced), QString::number(static_cast<int>(storage_type))};
  }
  model_->ApplyChanges(changes, TagTableModel::FieldTitle(StorageField(synced)));
  UpdateTab(synced);

}

void TagLyricsPanel::SetSearchType(const LyricsTab *lyrics_tab, const int index) {

  if (updating_) return;
  search_type_ = static_cast<LyricsSearchType>(lyrics_tab->search_type()->itemData(index).toInt());
  // The search is the same in both tabs.
  for (const LyricsTab *tab : {lyrics_tab_, synced_lyrics_tab_}) {
    const QSignalBlocker signal_blocker(tab->search_type());
    tab->search_type()->setCurrentIndex(tab->search_type()->findData(static_cast<int>(search_type_)));
  }
  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  s.setValue(kSearchType, static_cast<int>(search_type_));
  s.endGroup();
  UpdateSearch();

}

void TagLyricsPanel::SetRows(const QList<int> &rows) {

  if (rows != rows_) {
    if (requests_.isEmpty()) SetStatus(QString());
    // Text which was typed for the same files is kept when they are shown again.
    Discard();
  }
  rows_ = rows;
  UpdateTab(false);
  UpdateTab(true);
  UpdateSearch();

}

void TagLyricsPanel::UpdateTab(const bool synced) {

  LyricsTab *tab = lyrics_tab(synced);
  updating_ = true;

  QList<int> rows;
  for (const int row : std::as_const(rows_)) {
    if (IsLyricsSupported(model_->entry(row).current, synced)) rows << row;
  }

  const QString text = rows.isEmpty() ? QString() : Text(model_->entry(rows.first()).current, synced);
  const bool same_text = std::all_of(rows.begin(), rows.end(), [this, synced, &text](const int row) { return Text(model_->entry(row).current, synced) == text; });
  const QString shown_text = same_text ? text : QString();
  // The cursor and what can be undone in the text are kept when the text is the same.
  if (!typed_[synced ? 1 : 0] && tab->lyrics()->toPlainText() != shown_text) tab->lyrics()->setPlainText(shown_text);
  tab->lyrics()->setPlaceholderText(rows_.isEmpty() ? tr("Select files in the table.") : rows.isEmpty() ? tr("The lyrics of these files can't be saved.") : same_text ? QString() : tr("The lyrics of the selected files are different. Typing here replaces all of them."));
  tab->setEnabled(!rows.isEmpty());
  tab->SetSong(rows.count() == 1 ? model_->entry(rows.first()).original.url().toLocalFile() : QString(), rows.count() == 1 ? model_->entry(rows.first()).original.length_nanosec() / kNsecPerMsec : 0);

  // A storage can be chosen when it's available for at least one of the files.
  QComboBox *combobox = tab->storage();
  if (QStandardItemModel *items = qobject_cast<QStandardItemModel*>(combobox->model())) {
    for (int i = 0; i < combobox->count(); ++i) {
      const Song::StorageType storage_type = static_cast<Song::StorageType>(combobox->itemData(i).toInt());
      items->item(i)->setEnabled(std::any_of(rows.begin(), rows.end(), [this, storage_type, synced](const int row) { return IsStorageAvailable(model_->entry(row).current, storage_type, synced); }));
    }
  }
  const Song::StorageType storage_type = rows.isEmpty() ? Song::StorageType::None : StorageOrDefault(model_->entry(rows.first()).current, synced);
  const bool same_storage = std::all_of(rows.begin(), rows.end(), [this, synced, storage_type](const int row) { return StorageOrDefault(model_->entry(row).current, synced) == storage_type; });
  combobox->setPlaceholderText(same_storage ? QString() : tr("Different"));
  combobox->setCurrentIndex(same_storage ? combobox->findData(static_cast<int>(storage_type)) : -1);

  // Bold like the changed fields in the table.
  const bool modified = std::any_of(rows.begin(), rows.end(), [this, synced](const int row) { return model_->IsFieldModified(row, TextField(synced)) || model_->IsFieldModified(row, StorageField(synced)); });
  QFont font(this->font());
  font.setBold(modified);
  combobox->setFont(font);
  tabs_->setTabText(tabs_->indexOf(tab), (synced ? tr("Synced lyrics") : tr("Lyrics")) + (modified ? u" *"_s : QString()));

  updating_ = false;

}

void TagLyricsPanel::UpdateSearch() {

  bool available = false;
  if (lyrics_providers_) {
    for (const int row : std::as_const(rows_)) {
      const Song &song = model_->entry(row).current;
      if ((LyricsSearchTypeHasLyrics(search_type_) && IsLyricsSupported(song, false)) || (LyricsSearchTypeHasSyncedLyrics(search_type_) && IsLyricsSupported(song, true))) {
        available = true;
        break;
      }
    }
  }
  for (const LyricsTab *tab : {lyrics_tab_, synced_lyrics_tab_}) {
    tab->fetch_button()->setEnabled(available);
    tab->search_button()->setEnabled(available && rows_.count() == 1);
    tab->search_button()->setToolTip(rows_.count() > 1 ? tr("Select a single file to search for its lyrics, use \"Complete lyrics automatically\" for several files") : tr("Search all lyrics providers and choose the lyrics to use"));
  }

}

void TagLyricsPanel::SetStatus(const QString &text) {

  lyrics_tab_->status()->setText(text);
  synced_lyrics_tab_->status()->setText(text);

}

void TagLyricsPanel::CancelSearch() {

  if (lyrics_fetcher_) lyrics_fetcher_->Clear();
  requests_.clear();
  requests_count_ = 0;
  rows_searched_.clear();
  rows_found_.clear();
  SetStatus(QString());

}

void TagLyricsPanel::FetchLyrics() {

  if (rows_.isEmpty() || !lyrics_providers_) return;

  Commit();
  CancelSearch();
  if (!lyrics_fetcher_) {
    lyrics_fetcher_ = new LyricsFetcher(lyrics_providers_, this);
    QObject::connect(lyrics_fetcher_, &LyricsFetcher::LyricsFetched, this, &TagLyricsPanel::LyricsFetched);
  }

  // The best lyrics are used for each file which is missing them, the lyrics a file has are not replaced.
  for (const int row : std::as_const(rows_)) {
    const Song &song = model_->entry(row).current;
    for (const bool synced : {false, true}) {
      if (synced ? !LyricsSearchTypeHasSyncedLyrics(search_type_) : !LyricsSearchTypeHasLyrics(search_type_)) continue;
      if (!Text(song, synced).isEmpty() || !IsLyricsSupported(song, synced)) continue;
      const quint64 id = lyrics_fetcher_->Search(song.effective_albumartist(), song.artist(), song.album(), song.title(), song.length_nanosec() / kNsecPerSec, synced);
      requests_.insert(id, Request{row, synced});
      rows_searched_.insert(row);
    }
  }
  requests_count_ = static_cast<int>(requests_.count());
  SetStatus(requests_count_ == 0 ? rows_.count() == 1 ? tr("The song already has lyrics.") : tr("The selected songs already have lyrics.") : tr("loading..."));

}

void TagLyricsPanel::LyricsFetched(const quint64 id, const LyricsSearchResult &result) {

  if (!requests_.contains(id)) return;
  const Request request = requests_.take(id);
  const QString lyrics = request.synced ? result.synced_lyrics : result.lyrics;
  // Lyrics typed while searching are not replaced.
  const bool typed = typed_[request.synced ? 1 : 0] && rows_.contains(request.row);
  if (!lyrics.isEmpty() && !typed && request.row < model_->rowCount() && Text(model_->entry(request.row).current, request.synced).isEmpty()) {
    rows_found_.insert(request.row);
    // Adding the change shows the lyrics of the rows again.
    Commit();
    SetLyrics(QList<int>() << request.row, request.synced, lyrics, tr("Complete lyrics automatically"));
  }
  UpdateFetchStatus();

}

void TagLyricsPanel::UpdateFetchStatus() {

  if (!requests_.isEmpty()) {
    SetStatus(tr("loading... (%1 of %2)").arg(requests_count_ - requests_.count()).arg(requests_count_));
  }
  else if (rows_searched_.count() == 1) {
    SetStatus(rows_found_.isEmpty() ? tr("Not found.") : QString());
  }
  else {
    SetStatus(tr("Found lyrics for %1 of %2 songs.").arg(rows_found_.count()).arg(rows_searched_.count()));
  }

}

void TagLyricsPanel::SearchLyrics() {

  if (rows_.count() != 1 || !lyrics_providers_) return;

  Commit();
  const QList<int> rows = rows_;
  const Song song = model_->entry(rows.first()).current;
  if (!lyrics_search_dialog_) lyrics_search_dialog_ = new LyricsSearchDialog(lyrics_providers_, this);
  const std::optional<LyricsSearchResult> result = lyrics_search_dialog_->Exec(song, search_type_);
  // Other files can be open now.
  if (!result.has_value() || rows != rows_ || rows.first() >= model_->rowCount() || model_->entry(rows.first()).original.url() != song.url()) return;

  if (LyricsSearchTypeHasLyrics(search_type_) && !result->lyrics.isEmpty()) SetLyrics(rows, false, result->lyrics, tr("Search for lyrics"));
  if (LyricsSearchTypeHasSyncedLyrics(search_type_) && !result->synced_lyrics.isEmpty()) SetLyrics(rows, true, result->synced_lyrics, tr("Search for lyrics"));

}

bool TagLyricsPanel::eventFilter(QObject *o, QEvent *e) {

  if (o == lyrics_tab_->lyrics() || o == synced_lyrics_tab_->lyrics()) {
    const TextEdit *lyrics = o == lyrics_tab_->lyrics() ? lyrics_tab_->lyrics() : synced_lyrics_tab_->lyrics();
    if (e->type() == QEvent::FocusOut) {
      // Not when only another window or the menu of the text is opened.
      const Qt::FocusReason reason = static_cast<QFocusEvent*>(e)->reason();
      if (HasTypedText() && reason != Qt::ActiveWindowFocusReason && reason != Qt::PopupFocusReason && reason != Qt::MenuBarFocusReason) {
        // After the text has handled the event.
        QMetaObject::invokeMethod(this, [this]() { if (HasTypedText()) Commit(); }, Qt::QueuedConnection);
      }
    }
    else if (e->type() == QEvent::ShortcutOverride) {
      // The text takes the shortcuts also when it has nothing to undo, then they are for the changes of the table.
      QKeyEvent *key_event = static_cast<QKeyEvent*>(e);
      if ((key_event->matches(QKeySequence::Undo) && !lyrics->document()->isUndoAvailable()) || (key_event->matches(QKeySequence::Redo) && !lyrics->document()->isRedoAvailable())) {
        key_event->ignore();
        return true;
      }
    }
  }
  return QWidget::eventFilter(o, e);

}
