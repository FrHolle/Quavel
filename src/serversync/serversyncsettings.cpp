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

#include <QCheckBox>
#include <QDateTime>
#include <QGroupBox>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QSignalBlocker>
#include <QString>
#include <QVBoxLayout>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "streaming/streamingservice.h"
#include "streaming/streamingservices.h"
#include "tagtable/plaintextmessagebox.h"
#include "serversync.h"
#include "serversyncapi.h"
#include "serversyncsettings.h"

using namespace Qt::Literals::StringLiterals;

ServerSyncSettings::ServerSyncSettings(const SharedPtr<StreamingServices> streaming_services, const Song::Source source, QWidget *parent)
    : QGroupBox(tr("Sync with the server"), parent),
      streaming_services_(streaming_services),
      source_(source),
      label_status_(new QLabel(this)),
      loading_(false),
      loading_state_(nullptr) {

  QVBoxLayout *layout = new QVBoxLayout(this);

  QLabel *label_intro = new QLabel(tr("Only for songs of this server. Each switch shows a preview first and works right away, switching it off keeps everything on both sides."), this);
  label_intro->setWordWrap(true);
  layout->addWidget(label_intro);

  const auto add = [this, layout](const ServerSync::Content content, const QString &text, const QString &tooltip) {
    QCheckBox *checkbox = new QCheckBox(text, this);
    checkbox->setToolTip(tooltip);
    layout->addWidget(checkbox);
    checkboxes_ << qMakePair(content, checkbox);
    QObject::connect(checkbox, &QCheckBox::clicked, this, [this, content](const bool checked) { Clicked(content, checked); });
  };
  add(ServerSync::Content::Positions, tr("Listening positions of audiobooks, audio dramas and podcasts"), tr("The position that was listened to later counts."));
  add(ServerSync::Content::Ratings, tr("Ratings"), tr("Songs of the server can be rated in the playlist."));
  if (source == Song::Source::Subsonic) {
    add(ServerSync::Content::Favorites, tr("Favorites"), tr("Adds the favorites of the server to the menu of the library and of the playlist."));
    add(ServerSync::Content::Queue, tr("Queue with its position"), tr("The queue of another device is only offered, never taken over by itself."));
  }
  add(ServerSync::Content::Playlists, tr("Playlists"), tr("Playlists of the server can be opened and changed in the menu of the library."));

  label_status_->setTextFormat(Qt::PlainText);
  label_status_->setWordWrap(true);
  layout->addWidget(label_status_);

  QLabel *label_scrobbling = new QLabel(tr("If the server itself passes played songs on to a scrobbling service which is also set up here, they are counted there twice."), this);
  label_scrobbling->setWordWrap(true);
  layout->addWidget(label_scrobbling);

}

void ServerSyncSettings::showEvent(QShowEvent *e) {

  Refresh();
  QGroupBox::showEvent(e);

}

ServerSync *ServerSyncSettings::sync() const {

  // The service only exists while it's enabled.
  const SharedPtr<StreamingService> service = streaming_services_ ? streaming_services_->ServiceBySource(source_) : SharedPtr<StreamingService>();
  return service ? service->server_sync() : nullptr;

}

void ServerSyncSettings::Refresh() {

  ServerSync *server_sync = sync();
  if (server_sync) QObject::connect(server_sync, &ServerSync::StatusChanged, this, &ServerSyncSettings::Refresh, Qt::UniqueConnection);

  // Another server was set up meanwhile, its answer doesn't arrive anymore.
  if (loading_ && (!server_sync || server_sync->state() != loading_state_)) loading_ = false;

  const bool usable = server_sync && server_sync->has_account() && !loading_;
  bool active = false;
  for (const QPair<ServerSync::Content, QCheckBox*> &checkbox : std::as_const(checkboxes_)) {
    const QSignalBlocker blocker(checkbox.second);
    checkbox.second->setEnabled(usable);
    checkbox.second->setChecked(server_sync && server_sync->IsActive(checkbox.first));
    active = active || checkbox.second->isChecked();
  }

  if (loading_) label_status_->setText(tr("Loading the preview..."));
  else if (!server_sync || !server_sync->has_account()) label_status_->setText(tr("The switches can be used when the server is enabled and its settings are applied."));
  else if (!active) label_status_->clear();
  else if (!server_sync->error().isEmpty()) label_status_->setText(tr("Last sync failed: %1").arg(server_sync->error()));
  else if (server_sync->last_sync_ms() > 0) label_status_->setText(tr("Last synced: %1").arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(server_sync->last_sync_ms()), QLocale::ShortFormat)));
  else label_status_->clear();
  label_status_->setVisible(!label_status_->text().isEmpty());

}

QString ServerSyncSettings::PreviewText(const ServerSync::Content content, const ServerSync::Preview &preview, const QString &server_name) {

  switch (content) {
    case ServerSync::Content::Positions:
      return tr("Listening positions taken over from %1: %2\nSent to it: %3\n\nIf both sides have a position, the one that was listened to later counts. The positions on this device are backed up first.").arg(server_name).arg(preview.take).arg(preview.send);
    case ServerSync::Content::Ratings:
      return tr("The ratings of %1 are shown for its songs, and ratings given here are sent to it. Ratings of other songs on this device are not touched.").arg(server_name);
    case ServerSync::Content::Favorites:
      return tr("Favorites on %1: %2\n\nSongs can be added to them and removed from them here.").arg(server_name).arg(preview.count);
    case ServerSync::Content::Queue:
      return tr("Songs in the queue on %1: %2\n\nThe server has one queue for each user. When a song of the server is played here, it's replaced with the queue of this device.").arg(server_name).arg(preview.count);
    case ServerSync::Content::Playlists:
      return tr("Playlists on %1: %2, %3 of them are read only\n\nNothing is changed until a playlist is opened and edited here. They stay playlists of the server and aren't mixed with the ones on this device.").arg(server_name).arg(preview.count).arg(preview.read_only);
  }
  return QString();

}

void ServerSyncSettings::Clicked(const ServerSync::Content content, const bool checked) {

  ServerSync *server_sync = sync();
  if (!server_sync) {
    Refresh();
    return;
  }

  if (!checked) {
    server_sync->TurnOff(content);
    Refresh();
    return;
  }

  // It's checked when the preview was confirmed.
  loading_ = true;
  loading_state_ = server_sync->state();
  Refresh();
  QPointer<ServerSyncSettings> self(this);
  QPointer<ServerSync> sync_pointer(server_sync);
  server_sync->LoadPreview(content, [self, sync_pointer, content, state = server_sync->state()](const ServerSyncApi::Result &result, const ServerSync::Preview &preview) {
    if (!self) return;
    self->loading_ = false;
    self->Refresh();
    if (!sync_pointer) return;
    const QString server_name = sync_pointer->server_name();
    if (!result.ok) {
      PlainTextMessageBox::Warning(self, tr("Sync with the server"), result.unsupported ? tr("%1 doesn't support this.").arg(server_name) : result.error);
      return;
    }
    const QMessageBox::StandardButton button = PlainTextMessageBox::Question(self, tr("Sync with the server"), PreviewText(content, preview, server_name), QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Ok);
    if (button == QMessageBox::Ok && sync_pointer && sync_pointer->state() == state) sync_pointer->TurnOn(content);
    if (self) self->Refresh();
  });

}
