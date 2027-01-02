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

#include <QAbstractItemView>
#include <QDateTime>
#include <QDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QVBoxLayout>

#include "core/iconloader.h"
#include "core/song.h"
#include "tagtable/plaintextmessagebox.h"
#include "serversync.h"
#include "serversyncapi.h"
#include "serversynclists.h"

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr int kRoleKind = Qt::UserRole;
constexpr int kRoleIndex = Qt::UserRole + 1;
enum Kind { kFavorites, kPlaylist, kDeleted };
}  // namespace

ServerSyncLists::ServerSyncLists(ServerSync *sync, QWidget *parent)
    : QDialog(parent),
      sync_(sync),
      list_(new QListWidget(this)),
      label_(new QLabel(this)),
      button_open_(new QPushButton(this)),
      button_rename_(new QPushButton(tr("Rename..."), this)),
      button_delete_(new QPushButton(tr("Delete..."), this)) {

  setWindowTitle(tr("Playlists and favorites on %1").arg(sync->server_name()));
  resize(480, 420);
  label_->setTextFormat(Qt::PlainText);
  label_->setWordWrap(true);
  QPushButton *button_close = new QPushButton(tr("Close"), this);
  button_close->setAutoDefault(false);
  button_rename_->setAutoDefault(false);
  button_delete_->setAutoDefault(false);
  button_open_->setDefault(true);

  QHBoxLayout *buttons = new QHBoxLayout;
  buttons->addWidget(button_open_);
  buttons->addWidget(button_rename_);
  buttons->addWidget(button_delete_);
  buttons->addStretch();
  buttons->addWidget(button_close);
  QVBoxLayout *layout = new QVBoxLayout(this);
  layout->addWidget(list_, 1);
  layout->addWidget(label_);
  layout->addLayout(buttons);

  QObject::connect(list_, &QListWidget::currentItemChanged, this, &ServerSyncLists::UpdateButtons);
  QObject::connect(list_, &QListWidget::itemActivated, this, &ServerSyncLists::Open);
  QObject::connect(button_open_, &QPushButton::clicked, this, &ServerSyncLists::Open);
  QObject::connect(button_rename_, &QPushButton::clicked, this, &ServerSyncLists::Rename);
  QObject::connect(button_delete_, &QPushButton::clicked, this, &ServerSyncLists::Delete);
  QObject::connect(button_close, &QPushButton::clicked, this, &QDialog::close);

  Reload();

}

void ServerSyncLists::Reload() {

  list_->clear();
  playlists_.clear();
  deleted_.clear();
  label_->clear();
  UpdateButtons();
  if (!sync_) return;

  if (sync_->IsActive(ServerSync::Content::Favorites)) {
    QListWidgetItem *item = new QListWidgetItem(IconLoader::Load(u"love"_s), tr("Favorites"), list_);
    item->setData(kRoleKind, kFavorites);
  }
  if (!sync_->IsActive(ServerSync::Content::Playlists)) {
    label_->setText(sync_->IsActive(ServerSync::Content::Favorites) ? tr("Playlists of the server can be switched on in the settings of the server.") : tr("Playlists and favorites of the server can be switched on in the settings of the server."));
    return;
  }

  label_->setText(tr("Loading..."));
  QPointer<ServerSyncLists> self(this);
  sync_->LoadPlaylists([self](const ServerSyncApi::Result &result, const ServerSyncApi::PlaylistList &playlists) {
    if (!self) return;
    self->ShowResult(result);
    if (!result.ok || !self->sync_) return;
    self->playlists_ = playlists;
    for (int i = 0; i < playlists.count(); ++i) {
      const ServerSyncApi::Playlist &playlist = playlists[i];
      QString text = tr("%1 (%n song(s))", nullptr, playlist.song_count).arg(playlist.name);
      if (playlist.read_only) text += " - "_L1 + tr("read only");
      QListWidgetItem *item = new QListWidgetItem(IconLoader::Load(u"view-media-playlist"_s), text, self->list_);
      item->setData(kRoleKind, kPlaylist);
      item->setData(kRoleIndex, i);
    }
    self->deleted_ = self->sync_->DeletedPlaylists();
    for (int i = 0; i < self->deleted_.count(); ++i) {
      const ServerSyncState::PlaylistCopy &copy = self->deleted_[i];
      const QString until = QLocale().toString(QDateTime::fromMSecsSinceEpoch(copy.deleted_ms + ServerSyncState::kKeepDeletedMsec).date(), QLocale::ShortFormat);
      QListWidgetItem *item = new QListWidgetItem(IconLoader::Load(u"edit-delete"_s), tr("%1 - deleted, can be restored until %2").arg(copy.name, until), self->list_);
      item->setData(kRoleKind, kDeleted);
      item->setData(kRoleIndex, i);
    }
  });

}

void ServerSyncLists::ShowResult(const ServerSyncApi::Result &result) {
  label_->setText(result.ok ? QString() : result.error);
}

void ServerSyncLists::UpdateButtons() {

  const QListWidgetItem *item = list_->currentItem();
  const int kind = item ? item->data(kRoleKind).toInt() : -1;
  const bool own = kind == kPlaylist && !playlists_.value(item->data(kRoleIndex).toInt()).read_only;
  button_open_->setText(kind == kDeleted ? tr("Restore") : tr("Open"));
  button_open_->setEnabled(item);
  button_rename_->setEnabled(own);
  button_delete_->setEnabled(own);

}

void ServerSyncLists::Open() {

  const QListWidgetItem *item = list_->currentItem();
  if (!item || !sync_) return;
  const int index = item->data(kRoleIndex).toInt();

  QPointer<ServerSyncLists> self(this);
  const auto open = [self](const ServerSyncApi::Playlist &playlist) {
    return [self, playlist](const ServerSyncApi::Result &result, const SongList &songs) {
      if (!self) return;
      self->ShowResult(result);
      if (!result.ok) return;
      ServerSyncApi::Playlist opened = playlist;
      // Changing it here could change the wrong entries.
      opened.read_only = opened.read_only || result.incomplete;
      Q_EMIT self->OpenPlaylist(opened, songs);
    };
  };

  label_->setText(tr("Loading..."));
  switch (item->data(kRoleKind).toInt()) {
    case kFavorites:{
      ServerSyncApi::Playlist favorites;
      favorites.name = tr("Favorites on %1").arg(sync_->server_name());
      sync_->LoadFavorites(open(favorites));
      break;
    }
    case kPlaylist:
      sync_->LoadPlaylist(playlists_.value(index), open(playlists_.value(index)));
      break;
    case kDeleted:
      sync_->RestorePlaylist(deleted_.value(index), [self](const ServerSyncApi::Result &result) {
        if (!self) return;
        if (result.ok) self->Reload();
        else self->ShowResult(result);
      });
      break;
  }

}

void ServerSyncLists::Rename() {

  const QListWidgetItem *item = list_->currentItem();
  if (!item || !sync_ || item->data(kRoleKind).toInt() != kPlaylist) return;
  const ServerSyncApi::Playlist playlist = playlists_.value(item->data(kRoleIndex).toInt());

  QPointer<ServerSyncLists> self(this);
  bool ok = false;
  const QString name = QInputDialog::getText(this, tr("Rename playlist"), tr("New name of the playlist on the server:"), QLineEdit::Normal, playlist.name, &ok).trimmed();
  if (!self || !sync_ || !ok || name.isEmpty() || name == playlist.name) return;
  sync_->RenamePlaylist(playlist.id, name, [self](const ServerSyncApi::Result &result) {
    if (!self) return;
    if (result.ok) self->Reload();
    else self->ShowResult(result);
  });

}

void ServerSyncLists::Delete() {

  const QListWidgetItem *item = list_->currentItem();
  if (!item || !sync_ || item->data(kRoleKind).toInt() != kPlaylist) return;
  const ServerSyncApi::Playlist playlist = playlists_.value(item->data(kRoleIndex).toInt());

  QPointer<ServerSyncLists> self(this);
  const QMessageBox::StandardButton button = PlainTextMessageBox::Question(this, tr("Delete playlist"), tr("Delete the playlist \"%1\" on %2? It's deleted for all devices, and can be restored here for 30 days.").arg(playlist.name, sync_->server_name()), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
  if (!self || !sync_ || button != QMessageBox::Yes) return;
  sync_->DeletePlaylist(playlist, [self](const ServerSyncApi::Result &result) {
    if (!self) return;
    if (result.ok) self->Reload();
    else self->ShowResult(result);
  });

}
