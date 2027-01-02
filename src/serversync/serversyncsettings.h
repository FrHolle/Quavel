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

#ifndef SERVERSYNCSETTINGS_H
#define SERVERSYNCSETTINGS_H

#include <QGroupBox>
#include <QList>
#include <QPair>
#include <QString>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "serversync.h"

class QCheckBox;
class QLabel;
class QShowEvent;
class StreamingServices;
class ServerSyncState;

// A switch for each content of the sync with the server. They act right away, after a preview was confirmed.
class ServerSyncSettings : public QGroupBox {
  Q_OBJECT

 public:
  explicit ServerSyncSettings(const SharedPtr<StreamingServices> streaming_services, const Song::Source source, QWidget *parent = nullptr);

  static QString PreviewText(const ServerSync::Content content, const ServerSync::Preview &preview, const QString &server_name);

 protected:
  void showEvent(QShowEvent *e) override;

 private Q_SLOTS:
  void Refresh();

 private:
  ServerSync *sync() const;
  void Clicked(const ServerSync::Content content, const bool checked);

 private:
  const SharedPtr<StreamingServices> streaming_services_;
  const Song::Source source_;
  QList<QPair<ServerSync::Content, QCheckBox*>> checkboxes_;
  QLabel *label_status_;
  bool loading_;
  // Only compared.
  const ServerSyncState *loading_state_;
};

#endif  // SERVERSYNCSETTINGS_H
