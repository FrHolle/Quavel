/*
 * Strawberry Music Player
 * This file is part of Strawberry.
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

#ifndef REPLYFORGER_H
#define REPLYFORGER_H

#include <algorithm>
#include <cstring>
#include <functional>
#include <limits>

#include <QtGlobal>
#include <QObject>
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QList>
#include <QPair>
#include <QUrl>
#include <QTimer>
#include <QElapsedTimer>
#include <QEvent>
#include <QCoreApplication>
#include <QRandomGenerator>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>

#include "core/networkaccessmanager.h"

// Forges broken and malicious replies, to test that the parsers of the replies from servers don't crash and don't hang.
// The replies are valid replies with random parts replaced by values of the wrong type, missing or extra keys, empty or long arrays, extreme numbers and strange strings, or garbage.
// The same seed gives the same replies, so a failure can be reproduced with the seed in the failure message.

// A finished reply with the given status and data, finished() is emitted from the event loop like for a real reply.
class ForgedReply : public QNetworkReply {
 public:
  explicit ForgedReply(const QNetworkRequest &network_request, const QNetworkAccessManager::Operation operation, const int http_status_code, const QNetworkReply::NetworkError network_error, const QByteArray &data, QObject *parent = nullptr) : QNetworkReply(parent), data_(data), pos_(0) {

    setRequest(network_request);
    setUrl(network_request.url());
    setOperation(operation);
    if (http_status_code > 0) {
      setAttribute(QNetworkRequest::HttpStatusCodeAttribute, http_status_code);
    }
    setHeader(QNetworkRequest::ContentLengthHeader, data_.size());
    if (network_error != QNetworkReply::NoError) {
      setError(network_error, QStringLiteral("Forged network error"));
    }
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    setFinished(true);
    QTimer::singleShot(0, this, [this, network_error]() {
      if (network_error != QNetworkReply::NoError) Q_EMIT errorOccurred(network_error);
      Q_EMIT finished();
    });

  }

  void abort() override {}
  qint64 bytesAvailable() const override { return data_.size() - pos_ + QNetworkReply::bytesAvailable(); }

 protected:
  qint64 readData(char *data, const qint64 maxlen) override {
    const qint64 len = std::min(maxlen, data_.size() - pos_);
    if (len <= 0) return -1;
    memcpy(data, data_.constData() + pos_, static_cast<size_t>(len));
    pos_ += len;
    return len;
  }

 private:
  const QByteArray data_;
  qint64 pos_;
};

class ReplyForger {
 public:
  // The keys are the keys the parsers look for, objects in random values get these keys.
  explicit ReplyForger(const quint32 seed, const QStringList &keys) : random_(seed), keys_(keys) {}

  int Bounded(const int highest) { return highest <= 0 ? 0 : static_cast<int>(random_.bounded(highest)); }
  bool Chance(const int percent) { return Bounded(100) < percent; }

  QString RandomKey() {
    return keys_.isEmpty() ? QStringLiteral("key") : keys_.at(Bounded(static_cast<int>(keys_.size())));
  }

  QJsonValue RandomNumber() {
    static const QList<double> numbers = { 0, 1, 2, 3, -1, -2, 0.5, -0.5, 1e-300, 255, 256, 65535, 65536,
                                           static_cast<double>(std::numeric_limits<int>::max()),
                                           static_cast<double>(std::numeric_limits<int>::min()),
                                           2147483648.0, -2147483649.0, 4294967295.0, 4294967296.0,
                                           9.3e18, -9.3e18, 1.9e19, 1e300, -1e300 };
    return numbers.at(Bounded(static_cast<int>(numbers.size())));
  }

  QString RandomString() {
    switch (Bounded(22)) {
      case 0: return QString();
      case 1: return QStringLiteral("0");
      case 2: return QStringLiteral("-1");
      case 3: return QStringLiteral("1");
      case 4: return QStringLiteral("abc");
      case 5: return QStringLiteral("https://127.0.0.1/image.jpg");
      case 6: return QStringLiteral("http://[::1]:0/");
      case 7: return QStringLiteral("file:///etc/passwd");
      case 8: return QStringLiteral("/etc/passwd");
      case 9: return QStringLiteral("../../../../file");
      case 10: return QStringLiteral("99999999999999999999999999");
      case 11: return QStringLiteral("-9223372036854775809");
      case 12: return QStringLiteral("1e400");
      case 13: return QStringLiteral("NaN");
      case 14: return QStringLiteral("2020-13-45T99:99:99Z");
      case 15: return QStringLiteral("%s%n%x");
      case 16: return QString(4096, u'a');
      case 17: return QString::fromUtf8("\xF0\x9F\x98\x80 \xC3\xA4");
      case 18: return QStringLiteral("<b>bold</b><script>x</script>&amp;&#0;&#xFFFFFFFF;");
      case 19: return QString(QChar(0)) + QStringLiteral("null");
      case 20: return QStringLiteral("javascript:alert(1)");
      default: return RandomKey();
    }
  }

  QJsonValue RandomValue(const int depth = 0) {

    const int type = depth > 5 ? Bounded(65) : Bounded(100);
    if (type < 8) return QJsonValue(QJsonValue::Null);
    if (type < 15) return QJsonValue(Chance(50));
    if (type < 40) return RandomNumber();
    if (type < 65) return RandomString();
    if (type < 80) {
      QJsonArray array;
      const int count = Bounded(5);
      for (int i = 0; i < count; ++i) array << RandomValue(depth + 1);
      return array;
    }
    QJsonObject object;
    const int count = Bounded(7);
    for (int i = 0; i < count; ++i) object[RandomKey()] = RandomValue(depth + 1);
    return object;

  }

  QJsonValue Mutate(const QJsonValue &value, const int depth = 0) {

    if (Chance(depth == 0 ? 3 : 6)) return RandomValue(depth);

    if (value.isObject()) {
      QJsonObject object = value.toObject();
      const QStringList keys = object.keys();
      for (const QString &key : keys) {
        if (Chance(5)) object.remove(key);
        else if (Chance(7)) object[key] = RandomValue(depth + 1);
        else object[key] = Mutate(object[key], depth + 1);
      }
      if (Chance(10)) object[RandomKey()] = RandomValue(depth + 1);
      return object;
    }

    if (value.isArray()) {
      const QJsonArray array = value.toArray();
      if (Chance(5)) return QJsonArray();
      QJsonArray mutated;
      for (const QJsonValue &item : array) {
        if (Chance(5)) continue;
        mutated << Mutate(item, depth + 1);
      }
      if (Chance(10)) mutated << (array.isEmpty() || Chance(30) ? RandomValue(depth + 1) : Mutate(array.at(Bounded(static_cast<int>(array.size()))), depth + 1));
      // Many items, some parsers have limits.
      if (Chance(2) && !mutated.isEmpty()) {
        const QJsonArray items = mutated;
        for (int i = 0; i < 200; ++i) mutated << items.at(i % items.size());
      }
      return mutated;
    }

    if (Chance(12)) return RandomValue(depth + 1);

    return value;

  }

  QByteArray Garbage() {

    switch (Bounded(18)) {
      case 0: return QByteArray();
      case 1: return " \r\n";
      case 2: return "null";
      case 3: return "true";
      case 4: return "-1";
      case 5: return "\"string\"";
      case 6: return "[]";
      case 7: return "{}";
      case 8: return "[{}, [], null, 1e999, -1e999]";
      case 9: return "{\"";
      case 10: return QByteArray("\xFF\xFE\x00\x01", 4);
      case 11: return "<html><body><h1>Error</h1></body></html>";
      case 12: return "<?xml version=\"1.0\"?><!DOCTYPE a [<!ENTITY b \"bbbbbbbb\">]><a>&b;&b;&b;</a>";
      case 13: return QByteArray(5000, '[');
      case 14: return QByteArray(1000, '[') + QByteArray(1000, ']');
      case 15: {
        // Deeply nested objects with a key the parsers look for.
        const QByteArray key = RandomKey().toUtf8();
        QByteArray data;
        for (int i = 0; i < 1000; ++i) data += "{\"" + key + "\":";
        data += "1";
        for (int i = 0; i < 1000; ++i) data += "}";
        return data;
      }
      case 16: return "{\"" + RandomKey().toUtf8() + "\": 1e999}";
      default: return QJsonDocument(QJsonObject{ { RandomKey(), RandomValue() } }).toJson(QJsonDocument::Compact);
    }

  }

  QByteArray ToJson(const QJsonValue &value) {

    if (value.isObject()) return QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
    if (value.isArray()) return QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact);
    // A JSON document can only be an object or an array, but servers can send other values.
    return QJsonDocument(QJsonArray() << value).toJson(QJsonDocument::Compact).mid(1).chopped(1);

  }

  // A mutated version of the valid reply, or garbage.
  QByteArray ForgeJson(const QJsonValue &valid_reply) {

    if (Chance(10)) return Garbage();
    if (valid_reply.isUndefined() || valid_reply.isNull()) {
      return ToJson(Chance(50) ? RandomValue() : QJsonValue(QJsonObject{ { RandomKey(), RandomValue() }, { RandomKey(), RandomValue() } }));
    }
    return ToJson(Mutate(valid_reply));

  }

  // Text made of the tokens, like HTML made of tags the parsers look for.
  QByteArray ForgeText(const QStringList &tokens) {

    if (Chance(5)) return Garbage();
    QString text;
    const int count = Chance(5) ? 5000 : Bounded(200);
    for (int i = 0; i < count; ++i) {
      text += Chance(85) && !tokens.isEmpty() ? tokens.at(Bounded(static_cast<int>(tokens.size()))) : RandomString();
    }
    return text.toUtf8();

  }

 private:
  QRandomGenerator random_;
  const QStringList keys_;
};

// Answers all requests with forged replies, the reply for a URL is forged from the valid reply for the first path the URL contains.
class ForgingNetworkAccessManager : public NetworkAccessManager {
 public:
  // More requests than this are answered with an error, more requests than expected show that a parser requests the same data again, maybe forever.
  static constexpr int kMaxRequests = 500;

  explicit ForgingNetworkAccessManager(const quint32 seed, const QStringList &keys) : forger_(seed, keys), requests_(0) {}

  ReplyForger &forger() { return forger_; }
  int requests() const { return requests_; }

  // The replies are forged from the valid JSON reply.
  void AddJsonReply(const QString &path, const QByteArray &valid_reply) {
    const QJsonDocument json_document = QJsonDocument::fromJson(valid_reply);
    json_replies_ << qMakePair(path, json_document.isArray() ? QJsonValue(json_document.array()) : QJsonValue(json_document.object()));
  }

  // The replies are text made of the tokens.
  void AddTextReply(const QString &path, const QStringList &tokens) {
    text_replies_ << qMakePair(path, tokens);
  }

 protected:
  QNetworkReply *createRequest(const Operation operation, const QNetworkRequest &network_request, QIODevice *outgoing_data) override {

    Q_UNUSED(outgoing_data)

    ++requests_;
    if (requests_ > kMaxRequests) {
      return new ForgedReply(network_request, operation, 0, QNetworkReply::ConnectionRefusedError, QByteArray(), this);
    }

    const QString url = network_request.url().toString();

    int http_status_code = 200;
    QNetworkReply::NetworkError network_error = QNetworkReply::NoError;
    if (forger_.Chance(10)) {
      static const QList<int> http_status_codes = { 0, 204, 301, 400, 401, 403, 404, 429, 500, 503 };
      http_status_code = http_status_codes.at(forger_.Bounded(static_cast<int>(http_status_codes.size())));
      if (http_status_code == 0) network_error = QNetworkReply::RemoteHostClosedError;
      else if (http_status_code >= 400) network_error = http_status_code >= 500 ? QNetworkReply::InternalServerError : QNetworkReply::ContentNotFoundError;
    }

    QByteArray data;
    bool found = false;
    for (const QPair<QString, QStringList> &text_reply : std::as_const(text_replies_)) {
      if (url.contains(text_reply.first)) {
        data = forger_.ForgeText(text_reply.second);
        found = true;
        break;
      }
    }
    if (!found) {
      QJsonValue valid_reply;
      for (const QPair<QString, QJsonValue> &json_reply : std::as_const(json_replies_)) {
        if (url.contains(json_reply.first)) {
          valid_reply = json_reply.second;
          break;
        }
      }
      data = forger_.ForgeJson(valid_reply);
    }

    return new ForgedReply(network_request, operation, http_status_code, network_error, data, this);

  }

 private:
  ReplyForger forger_;
  int requests_;
  QList<QPair<QString, QJsonValue>> json_replies_;
  QList<QPair<QString, QStringList>> text_replies_;
};

// Processes the events until the condition is true, returns false after the timeout.
inline bool ProcessEventsUntil(const std::function<bool()> &condition, const int timeout_msec = 10000) {

  QElapsedTimer timer;
  timer.start();
  while (!condition()) {
    if (timer.elapsed() > timeout_msec) return false;
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }

  return true;

}

// Throttled clients send the requests from a timer, it's not waited for in the tests.
inline void DontThrottle(QObject *object) {

  const QList<QTimer*> timers = object->findChildren<QTimer*>();
  for (QTimer *timer : timers) {
    timer->setInterval(0);
  }

}

// The number of forged replies for each parser, the environment variable can set more for a longer run.
inline int ForgedReplyIterations(const int default_iterations = 150) {

  bool ok = false;
  const int iterations = qEnvironmentVariableIntValue("STRAWBERRY_FORGED_REPLY_ITERATIONS", &ok);
  return ok && iterations > 0 ? iterations : default_iterations;

}

#endif  // REPLYFORGER_H
