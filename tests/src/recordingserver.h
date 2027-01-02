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

#ifndef RECORDINGSERVER_H
#define RECORDINGSERVER_H

#include <functional>
#include <utility>

#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QString>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

// A local HTTP server which keeps the requests and answers with what the handler returns. Without an answer (status 0) the connection is closed.
class RecordingServer : public QTcpServer {
 public:
  struct Request {
    QString method;
    QString path;
    QUrlQuery query;
    QByteArray body;
  };
  using Handler = std::function<std::pair<int, QByteArray>(const Request &request)>;

  explicit RecordingServer(const Handler &handler) : handler_(handler) {
    QObject::connect(this, &QTcpServer::newConnection, this, [this]() {
      while (QTcpSocket *socket = nextPendingConnection()) {
        QObject::connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { Read(socket); });
        QObject::connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
          buffers_.remove(socket);
          socket->deleteLater();
        });
      }
    });
    listen(QHostAddress::LocalHost);
  }

  QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(serverPort())); }

  // Method and path of all requests.
  QStringList requests() const {
    QStringList list;
    for (const Request &request : requests_) list << request.method + QLatin1Char(' ') + request.path;
    return list;
  }
  const QList<Request> &all() const { return requests_; }
  void clear() { requests_.clear(); }

 private:
  void Read(QTcpSocket *socket) {
    QByteArray &buffer = buffers_[socket];
    buffer += socket->readAll();
    while (true) {
      const qsizetype header_end = buffer.indexOf("\r\n\r\n");
      if (header_end < 0) return;
      const QList<QByteArray> lines = buffer.first(header_end).split('\n');
      qsizetype length = 0;
      for (const QByteArray &line : lines) {
        if (line.toLower().startsWith("content-length:")) length = line.sliced(15).trimmed().toLongLong();
      }
      if (buffer.length() < header_end + 4 + length) return;
      const QList<QByteArray> first = lines.first().trimmed().split(' ');
      const QUrl url = QUrl::fromEncoded(first.value(1));
      const Request request{QString::fromLatin1(first.value(0)), url.path(), QUrlQuery(url.query(QUrl::FullyEncoded)), buffer.sliced(header_end + 4, length)};
      buffer = buffer.sliced(header_end + 4 + length);
      requests_ << request;
      const std::pair<int, QByteArray> answer = handler_(request);
      if (answer.first == 0) {
        socket->abort();
        return;
      }
      socket->write("HTTP/1.1 " + QByteArray::number(answer.first) + " X\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(answer.second.length()) + "\r\n\r\n" + answer.second);
    }
  }

  Handler handler_;
  QHash<QTcpSocket*, QByteArray> buffers_;
  QList<Request> requests_;
};

#endif  // RECORDINGSERVER_H
