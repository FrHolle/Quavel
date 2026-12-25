/*
 * Strawberry Music Player
 * This file was part of Clementine.
 * Copyright 2010, David Sansome <me@davidsansome.com>
 * Copyright 2019-2026, Jonas Kvinge <jonas@jkvinge.net>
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

#include "config.h"

#include <QtGlobal>
#include <QDialog>
#include <QWidget>
#include <QMainWindow>
#include <QScreen>
#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QTreeWidget>
#include <QList>
#include <QString>
#include <QPainter>
#include <QFrame>
#include <QKeySequence>
#include <QRect>
#include <QSize>
#include <QDialogButtonBox>
#include <QScrollArea>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QLayout>
#include <QStackedWidget>
#include <QSettings>
#include <QShowEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPoint>
#include <QScrollBar>
#include <QShortcut>

#include "core/settings.h"
#include "core/player.h"
#include "core/appearance.h"
#include "utilities/screenutils.h"
#include "widgets/groupediconview.h"
#include "collection/collectionmanager.h"
#include "collection/collectionmodel.h"
#include "streaming/streamingservices.h"

#include "settingsdialog.h"
#include "settingspage.h"
#include "settingsitemdelegate.h"
#include "settingssearch.h"
#include "behavioursettingspage.h"
#include "collectionsettingspage.h"
#include "backendsettingspage.h"
#include "playlistsettingspage.h"
#include "scrobblersettingspage.h"
#include "coverssettingspage.h"
#include "lyricssettingspage.h"
#include "transcodersettingspage.h"
#include "networkproxysettingspage.h"
#include "appearancesettingspage.h"
#include "contextsettingspage.h"
#include "notificationssettingspage.h"
#include "globalshortcutssettingspage.h"
#ifdef HAVE_TAGFETCHER
#  include "acoustidsettingspage.h"
#endif
#ifdef HAVE_MOODBAR
#  include "moodbarsettingspage.h"
#endif
#ifdef HAVE_WAVEFORM
#  include "waveformsettingspage.h"
#endif
#ifdef HAVE_SUBSONIC
#  include "subsonic/subsonicservice.h"
#  include "subsonicsettingspage.h"
#endif
#ifdef HAVE_TIDAL
#  include "tidal/tidalservice.h"
#  include "tidalsettingspage.h"
#endif
#ifdef HAVE_SPOTIFY
#  include "spotify/spotifyservice.h"
#  include "spotifysettingspage.h"
#endif
#ifdef HAVE_QOBUZ
#  include "qobuz/qobuzservice.h"
#  include "qobuzsettingspage.h"
#endif
#ifdef HAVE_PLEX
#  include "plex/plexservice.h"
#  include "plexsettingspage.h"
#endif
#ifdef HAVE_JELLYFIN
#  include "jellyfin/jellyfinservice.h"
#  include "jellyfinsettingspage.h"
#endif

#include "radiosettingspage.h"
#include "sync/syncsettingspage.h"
#include "resume/spokenworkssettingspage.h"

#include "ui_settingsdialog.h"

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr char kSettingsGroup[] = "SettingsDialog";
constexpr char kGeometry[] = "geometry";
}

SettingsDialog::SettingsDialog(const SharedPtr<Player> player,
                               const SharedPtr<AudioDeviceListers> audio_device_listers,
                               const SharedPtr<CollectionManager> collection,
                               const SharedPtr<CoverProviders> cover_providers,
                               const SharedPtr<LyricsProviders> lyrics_providers,
                               const SharedPtr<AudioScrobbler> scrobbler,
                               const SharedPtr<StreamingServices> streaming_services,
                               const SharedPtr<NetworkAccessManager> network,
                               const SharedPtr<CredentialsManager> credentials_manager,
                               const SharedPtr<ResumeSync> resume_sync,
                               const SharedPtr<Appearance> appearance,
#ifdef HAVE_GLOBALSHORTCUTS
                               GlobalShortcutsManager *global_shortcuts_manager,
#endif
                               OSDBase *osd,
                               QMainWindow *mainwindow,
                               QWidget *parent)
    : QDialog(parent),
      mainwindow_(mainwindow),
      ui_(new Ui_SettingsDialog),
      loading_settings_(false),
      exiting_(false),
      search_highlight_(new SettingsSearchHighlight(this)) {

  ui_->setupUi(this);
  ui_->list->setItemDelegate(new SettingsItemDelegate(this));

  QTreeWidgetItem *general = AddCategory(tr("General"));
  AddPage(Page::Behaviour, new BehaviourSettingsPage(this, this), general);
  AddPage(Page::Collection, new CollectionSettingsPage(this, collection, collection->backend(), collection->model(), collection->model()->directory_model(), this), general);
  AddPage(Page::Backend, new BackendSettingsPage(this, player, audio_device_listers, this), general);
  AddPage(Page::Playlist, new PlaylistSettingsPage(this, this), general);
  AddPage(Page::Scrobbler, new ScrobblerSettingsPage(this, scrobbler, this), general);
  AddPage(Page::Covers, new CoversSettingsPage(this, cover_providers, this), general);
  AddPage(Page::Lyrics, new LyricsSettingsPage(this, lyrics_providers, this), general);
#ifdef HAVE_TAGFETCHER
  AddPage(Page::Acoustid, new AcoustidSettingsPage(this, credentials_manager, this), general);
#endif
  AddPage(Page::Transcoding, new TranscoderSettingsPage(this, this), general);
  AddPage(Page::Proxy, new NetworkProxySettingsPage(this, this), general);
  AddPage(Page::SpokenWorks, new SpokenWorksSettingsPage(this, this), general);
  AddPage(Page::Sync, new SyncSettingsPage(this, resume_sync, this), general);

  QTreeWidgetItem *iface = AddCategory(tr("User interface"));
  AddPage(Page::Appearance, new AppearanceSettingsPage(this, appearance, this), iface);
  AddPage(Page::Context, new ContextSettingsPage(this, this), iface);
  AddPage(Page::Notifications, new NotificationsSettingsPage(this, osd, this), iface);

#ifdef HAVE_GLOBALSHORTCUTS
  AddPage(Page::GlobalShortcuts, new GlobalShortcutsSettingsPage(this, global_shortcuts_manager, this), iface);
#endif

#ifdef HAVE_MOODBAR
  AddPage(Page::Moodbar, new MoodbarSettingsPage(this, this), iface);
#endif
#ifdef HAVE_WAVEFORM
  AddPage(Page::Waveform, new WaveformSettingsPage(this, this), iface);
#endif

  QTreeWidgetItem *streaming = AddCategory(tr("Streaming"));

  Q_UNUSED(streaming_services)
  Q_UNUSED(network)
  Q_UNUSED(credentials_manager)
#ifdef HAVE_SUBSONIC
  AddPage(Page::Subsonic, new SubsonicSettingsPage(this, streaming_services, credentials_manager, this), streaming);
#endif
#ifdef HAVE_TIDAL
  AddPage(Page::Tidal, new TidalSettingsPage(this, streaming_services, this), streaming);
#endif
#ifdef HAVE_SPOTIFY
  AddPage(Page::Spotify, new SpotifySettingsPage(this, streaming_services, this), streaming);
#endif
#ifdef HAVE_QOBUZ
  AddPage(Page::Qobuz, new QobuzSettingsPage(this, streaming_services, network, this), streaming);
#endif
#ifdef HAVE_PLEX
  AddPage(Page::Plex, new PlexSettingsPage(this, streaming_services, this), streaming);
#endif
#ifdef HAVE_JELLYFIN
  AddPage(Page::Jellyfin, new JellyfinSettingsPage(this, streaming_services, credentials_manager, this), streaming);
#endif

  AddPage(Page::Radio, new RadioSettingsPage(this, this), streaming);

  // List box
  QObject::connect(ui_->list, &QTreeWidget::currentItemChanged, this, &SettingsDialog::CurrentItemChanged);
  ui_->list->setCurrentItem(pages_.value(Page::Behaviour).item_);

  // Search
  ui_->label_no_match->hide();
  QObject::connect(ui_->search, &QLineEdit::textChanged, this, &SettingsDialog::SearchTextChanged);
  QShortcut *shortcut_search = new QShortcut(QKeySequence::Find, this);
  QObject::connect(shortcut_search, &QShortcut::activated, this, [this]() {
    ui_->search->setFocus(Qt::ShortcutFocusReason);
    ui_->search->selectAll();
  });

  // Make sure the list is big enough to show all the items
  ui_->list->setMinimumWidth(qobject_cast<QAbstractItemView*>(ui_->list)->sizeHintForColumn(0));  // clazy:exclude=unneeded-cast

  ui_->buttonBox->button(QDialogButtonBox::Cancel)->setShortcut(QKeySequence::Close);

  QObject::connect(ui_->buttonBox, &QDialogButtonBox::clicked, this, &SettingsDialog::DialogButtonClicked);

}

SettingsDialog::~SettingsDialog() {
  delete ui_;
}

void SettingsDialog::showEvent(QShowEvent *e) {

  if (!e->spontaneous()) {
    LoadGeometry();
    ui_->search->clear();
    ui_->list->setFocus();
    // Load settings
    loading_settings_ = true;
    const QList<PageData> pages = pages_.values();
    for (const PageData &page : pages) {
      page.page_->Load();
    }
    loading_settings_ = false;
  }

  QDialog::showEvent(e);

}

void SettingsDialog::keyPressEvent(QKeyEvent *e) {

  // The first escape leaves the search, the next one closes the dialog.
  if (e->matches(QKeySequence::Cancel) && !ui_->search->text().isEmpty()) {
    ui_->search->clear();
    return;
  }

  // Return would press OK and close the dialog.
  if (ui_->search->hasFocus() && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter || e->key() == Qt::Key_Down)) {
    ui_->list->setFocus();
    return;
  }

  QDialog::keyPressEvent(e);

}

void SettingsDialog::Exit() {

  exiting_ = true;
  hide();

}

void SettingsDialog::accept() {

  const QList<PageData> pages = pages_.values();
  for (const PageData &page : pages) {
    page.page_->Accept();
  }
  Q_EMIT ReloadSettings();

  SaveGeometry();

  QDialog::accept();

}

void SettingsDialog::reject() {

  // Notify each page that user clicks on Cancel
  const QList<PageData> pages = pages_.values();
  for (const PageData &page : pages) {
    page.page_->Reject();
  }
  SaveGeometry();

  QDialog::reject();

}

void SettingsDialog::LoadGeometry() {

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  if (s.contains(kGeometry)) {
    restoreGeometry(s.value(kGeometry).toByteArray());
  }
  s.endGroup();

  // Center the dialog on the same screen as mainwindow.
  Utilities::CenterWidgetOnScreen(mainwindow_->screen(), this);

}

void SettingsDialog::SaveGeometry() {

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  s.setValue(kGeometry, saveGeometry());
  s.endGroup();

}

QTreeWidgetItem *SettingsDialog::AddCategory(const QString &name) {

  QTreeWidgetItem *item = new QTreeWidgetItem;
  item->setText(0, name);
  item->setData(0, Role_IsSeparator, true);
  item->setFlags(Qt::ItemIsEnabled);

  ui_->list->invisibleRootItem()->addChild(item);
  item->setExpanded(true);

  return item;

}

void SettingsDialog::AddPage(const Page id, SettingsPage *page, QTreeWidgetItem *parent) {

  if (!parent) parent = ui_->list->invisibleRootItem();

  // Connect page's signals to the settings dialog's signals
  QObject::connect(page, &SettingsPage::NotificationPreview, this, &SettingsDialog::NotificationPreview);

  // Create the list item
  QTreeWidgetItem *item = new QTreeWidgetItem;
  item->setText(0, page->windowTitle());
  item->setIcon(0, page->windowIcon());
  item->setData(0, Role_IsSeparator, false);

  if (!page->IsEnabled()) {
    item->setFlags(Qt::NoItemFlags);
  }

  parent->addChild(item);

  // Create a scroll area containing the page
  QScrollArea *area = new QScrollArea;
  area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  area->setWidget(page);
  area->setWidgetResizable(true);
  area->setFrameShape(QFrame::NoFrame);
  area->setMinimumWidth(page->layout()->minimumSize().width());

  // Add the page to the stack
  ui_->stacked_widget->addWidget(area);

  // Remember where the page is
  PageData page_data;
  page_data.item_ = item;
  page_data.scroll_area_ = area;
  page_data.page_ = page;
  page_data.search_entries_ = SettingsSearch::Index(page);
  page_data.search_keywords_ = SettingsSearch::Keywords(SearchKeywords(id));
  pages_[id] = page_data;

}

QString SettingsDialog::SearchKeywords(const Page id) {

  // The translations are the words someone would look for in that language, not a word by word translation.
  switch (id) {
    case Page::Collection:
      return tr("library", "Search words for a settings page, separated by commas");
    case Page::Backend:
      return tr("sound, speakers, crossfade", "Search words for a settings page, separated by commas");
    case Page::Playlist:
      return tr("playlists", "Search words for a settings page, separated by commas");
    case Page::Covers:
      return tr("album art, cover art, artwork", "Search words for a settings page, separated by commas");
    case Page::Lyrics:
      return tr("song texts", "Search words for a settings page, separated by commas");
    case Page::Transcoding:
      return tr("conversion, encoder", "Search words for a settings page, separated by commas");
    case Page::Appearance:
      return tr("theme, look", "Search words for a settings page, separated by commas");
    case Page::GlobalShortcuts:
      return tr("hotkeys, keyboard shortcuts", "Search words for a settings page, separated by commas");
    case Page::Moodbar:
      return tr("mood bar", "Search words for a settings page, separated by commas");
    default:
      return QString();
  }

}

void SettingsDialog::Save() {

  const QList<PageData> pages = pages_.values();
  for (const PageData &page : pages) {
    page.page_->Apply();
  }
  Q_EMIT ReloadSettings();

}


void SettingsDialog::DialogButtonClicked(QAbstractButton *button) {

  // While we only connect Apply at the moment, this might change in the future
  if (ui_->buttonBox->button(QDialogButtonBox::Apply) == button) {
    const QList<PageData> pages = pages_.values();
    for (const PageData &page : pages) {
      page.page_->Apply();
    }
    Q_EMIT ReloadSettings();
  }

}

void SettingsDialog::OpenAtPage(const Page page) {

  if (!pages_.contains(page)) {
    return;
  }

  // The page could be hidden by the search.
  ui_->search->clear();
  ui_->list->setCurrentItem(pages_.value(page).item_);
  show();

}

void SettingsDialog::CurrentItemChanged(QTreeWidgetItem *item) {

  if (!item) return;

  if (!(item->flags() & Qt::ItemIsSelectable)) {
    return;
  }

  // Set the title
  ui_->title->setText(QStringLiteral("<b>") + item->text(0) + u"</b>"_s);

  // Display the right page
  const QList<PageData> pages = pages_.values();
  for (const PageData &page : pages) {
    if (page.item_ == item) {
      ui_->stacked_widget->setCurrentWidget(page.scroll_area_);
      break;
    }
  }

  ShowSearchMatch();

}

void SettingsDialog::SearchTextChanged() {

  const QString query = ui_->search->text().simplified();

  // Hide the pages without a match.
  const QList<PageData> pages = pages_.values();
  QList<QTreeWidgetItem*> named_items;
  for (const PageData &page : pages) {
    const bool named = SettingsSearch::Matches(page.item_->text(0), query) || SettingsSearch::MatchesAny(page.search_keywords_, query);
    if (named) named_items << page.item_;
    page.item_->setHidden(!query.isEmpty() && !named && SettingsSearch::Find(page.search_entries_, page.page_, query).isEmpty());
  }

  // Hide the categories without a page, and select the first page which is found, preferably one found by its name instead of by a text on it.
  QTreeWidgetItem *first_item = nullptr;
  bool first_item_named = false;
  bool found = false;
  for (int i = 0; i < ui_->list->topLevelItemCount(); ++i) {
    QTreeWidgetItem *category = ui_->list->topLevelItem(i);
    bool category_found = false;
    for (int j = 0; j < category->childCount(); ++j) {
      QTreeWidgetItem *item = category->child(j);
      if (item->isHidden()) continue;
      category_found = true;
      if (!(item->flags() & Qt::ItemIsSelectable)) continue;
      const bool named = named_items.contains(item);
      if (!first_item || (named && !first_item_named)) {
        first_item = item;
        first_item_named = named;
      }
    }
    category->setHidden(!query.isEmpty() && !category_found);
    if (category_found) found = true;
  }
  ui_->label_no_match->setVisible(!found);

  if (!query.isEmpty() && first_item) ui_->list->setCurrentItem(first_item);
  if (ui_->list->currentItem()) ui_->list->scrollToItem(ui_->list->currentItem());

  ShowSearchMatch();

}

void SettingsDialog::ShowSearchMatch() {

  search_highlight_->setWidget(nullptr);

  const QString query = ui_->search->text().simplified();
  if (query.isEmpty()) return;

  const QList<PageData> pages = pages_.values();
  for (const PageData &page : pages) {
    if (page.scroll_area_ != ui_->stacked_widget->currentWidget()) continue;

    const QList<QWidget*> widgets = SettingsSearch::Find(page.search_entries_, page.page_, query);
    if (widgets.isEmpty()) {
      page.scroll_area_->verticalScrollBar()->setValue(0);
      return;
    }

    // The topmost widget, unless all are in another tab.
    QWidget *match = nullptr;
    QPoint match_pos;
    for (QWidget *widget : widgets) {
      if (!widget->isVisibleTo(page.page_)) continue;
      const QPoint pos = widget->mapTo(page.page_, QPoint(0, 0));
      if (match && (pos.y() > match_pos.y() || (pos.y() == match_pos.y() && pos.x() >= match_pos.x()))) continue;
      match = widget;
      match_pos = pos;
    }
    if (!match) {
      match = widgets.first();
      SettingsSearch::ShowTabs(match, page.page_);
      match_pos = match->mapTo(page.page_, QPoint(0, 0));
    }

    // The top of a large group is more important than its bottom, so it's made visible last.
    page.scroll_area_->ensureVisible(0, match_pos.y() + match->height(), 0, 20);
    page.scroll_area_->ensureVisible(0, match_pos.y(), 0, 20);
    search_highlight_->setWidget(match);
    return;
  }

}
