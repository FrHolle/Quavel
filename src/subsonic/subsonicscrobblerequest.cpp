/*
 * Strawberry Music Player
 * Copyright 2019-2025, Jonas Kvinge <jonas@jkvinge.net>
 * Copyright 2020-2021, Pascal Below <spezifisch@below.fr>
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

#include <QObject>
#include <QByteArray>
#include <QString>
#include <QDateTime>
#include <QNetworkReply>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include "includes/shared_ptr.h"
#include "core/logging.h"
#include "core/networkaccessmanager.h"
#include "serversync/serversync.h"
#include "serversync/serversyncplan.h"
#include "serversync/subsonicsyncapi.h"
#include "subsonicservice.h"
#include "subsonicbaserequest.h"
#include "subsonicscrobblerequest.h"

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr int kMaxConcurrentScrobbleRequests = 3;
constexpr int kRetryMsec = 60000;
constexpr int kMaxAttempts = 30;
}

SubsonicScrobbleRequest::SubsonicScrobbleRequest(SubsonicService *service, SubsonicUrlHandler *url_handler, const SharedPtr<NetworkAccessManager> network, QObject *parent)
    : SubsonicBaseRequest(service, network, parent),
      service_(service),
      url_handler_(url_handler),
      scrobble_requests_active_(0),
      timer_retry_(new QTimer(this)) {

  timer_retry_->setSingleShot(true);
  timer_retry_->setInterval(kRetryMsec);
  QObject::connect(timer_retry_, &QTimer::timeout, this, &SubsonicScrobbleRequest::SendRetries);

}

SubsonicScrobbleRequest::~SubsonicScrobbleRequest() {

  while (!replies_.isEmpty()) {
    QNetworkReply *reply = replies_.takeFirst();
    QObject::disconnect(reply, nullptr, this, nullptr);
    if (reply->isRunning()) reply->abort();
    reply->deleteLater();
  }

}

void SubsonicScrobbleRequest::CreateScrobbleRequest(const QString &song_id, const bool submission, const QDateTime &start_time) {

  Request request;
  request.song_id = song_id;
  request.submission = submission;
  request.time_ms = start_time.toMSecsSinceEpoch();
  request.account = service_->server_sync()->api()->account();
  scrobble_requests_queue_.enqueue(request);
  if (scrobble_requests_active_ < kMaxConcurrentScrobbleRequests) FlushScrobbleRequests();

}

void SubsonicScrobbleRequest::FlushScrobbleRequests() {

  while (!scrobble_requests_queue_.isEmpty() && scrobble_requests_active_ < kMaxConcurrentScrobbleRequests) {

    const Request request = scrobble_requests_queue_.dequeue();
    ++scrobble_requests_active_;

    ParamList params = ParamList() << Param(u"id"_s, request.song_id)
                                   << Param(u"submission"_s, QVariant(request.submission).toString())
                                   << Param(u"time"_s, QVariant(request.time_ms).toString());

    QNetworkReply *reply = CreateGetRequest(u"scrobble"_s, params);
    replies_ << reply;
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, request]() { ScrobbleReplyReceived(reply, request); });

  }

}

void SubsonicScrobbleRequest::ScrobbleReplyReceived(QNetworkReply *reply, const Request &request) {

  if (!replies_.contains(reply)) return;
  replies_.removeAll(reply);
  QObject::disconnect(reply, nullptr, this, nullptr);
  reply->deleteLater();

  --scrobble_requests_active_;

  QJsonObject json_object;
  const ServerSyncApi::Result result = SubsonicSyncApi::ParseReply(reply->error(), reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->readAll(), &json_object);
  if (result.ok) {
    FinishCheck();
    return;
  }

  Error(result.error);

  // What's playing now isn't interesting anymore later, and an answer with an error wouldn't be different the next time.
  if (!request.submission || (!result.unclear && result.code != -1)) return;

  if (!result.unclear) {
    Retry(request);
    return;
  }

  CheckAndSend(request);

}

void SubsonicScrobbleRequest::CheckAndSend(const Request &request) {

  // The server can have counted it without the answer arriving here, so it's only sent again if the server doesn't have the play.
  service_->server_sync()->api()->GetSong(request.song_id, [this, request](const ServerSyncApi::Result &result, const ServerSyncApi::SongInfo &info) {
    Request retry = request;
    retry.unclear = !result.ok;
    if (result.ok ? !ServerSyncPlan::WasCounted(info.played_ms, request.time_ms) : (result.code == -1 || result.unclear)) Retry(retry);
  });

}

void SubsonicScrobbleRequest::Retry(const Request &request) {

  if (request.attempts >= kMaxAttempts) return;
  Request retry = request;
  ++retry.attempts;
  retries_ << retry;
  if (!timer_retry_->isActive()) timer_retry_->start();

}

void SubsonicScrobbleRequest::SendRetries() {

  const QList<Request> retries = retries_;
  retries_.clear();
  for (const Request &request : retries) {
    // The song belongs to another server.
    if (request.account != service_->server_sync()->api()->account()) continue;
    if (request.unclear) CheckAndSend(request);
    else scrobble_requests_queue_.enqueue(request);
  }
  FinishCheck();

}

void SubsonicScrobbleRequest::FinishCheck() {

  if (!scrobble_requests_queue_.isEmpty() && scrobble_requests_active_ < kMaxConcurrentScrobbleRequests) FlushScrobbleRequests();

}

void SubsonicScrobbleRequest::Error(const QString &error, const QVariant &debug) {

  if (!error.isEmpty()) {
    qLog(Error) << "SubsonicScrobbleRequest:" << error;
    errors_ << error;
  }
  if (debug.isValid()) qLog(Debug) << debug;

  FinishCheck();

}
