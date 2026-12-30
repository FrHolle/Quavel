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

#include "tagsourcesearch.h"

#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QMap>
#include <QTimer>
#include <QCryptographicHash>

#include "utilities/mimeutils.h"
#include "utilities/timeutils.h"
#include "core/logging.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr char kMusicBrainzUrl[] = "https://musicbrainz.org/ws/2";
constexpr char kCoverArtArchiveUrl[] = "https://coverartarchive.org/release";
constexpr char kDiscogsUrl[] = "https://api.discogs.com";
constexpr int kSearchLimit = 25;
constexpr qint64 kMusicBrainzIntervalMsec = 1100;

QJsonObject ParseObject(const QByteArray &data, QString *error) {

  QJsonParseError json_error;
  const QJsonDocument document = QJsonDocument::fromJson(data, &json_error);
  if (json_error.error != QJsonParseError::NoError || !document.isObject()) {
    if (error) *error = json_error.error != QJsonParseError::NoError ? json_error.errorString() : u"Reply is not a JSON object"_s;
    return QJsonObject();
  }
  return document.object();

}

// Joins the artist credits of MusicBrainz, like "Artist A feat. Artist B".
QString MusicBrainzArtistCredit(const QJsonArray &credits) {

  QString artist;
  for (const QJsonValue &value : credits) {
    const QJsonObject credit = value.toObject();
    artist += credit.value("name"_L1).toString() + credit.value("joinphrase"_L1).toString();
  }
  return artist.trimmed();

}

int YearFromDate(const QString &date) {

  bool ok = false;
  const int year = date.left(4).toInt(&ok);
  return ok && year > 0 ? year : -1;

}

QString DiscogsArtists(const QJsonArray &artists) {

  QString result;
  for (const QJsonValue &value : artists) {
    const QJsonObject artist = value.toObject();
    QString name = artist.value("anv"_L1).toString();
    if (name.isEmpty()) name = artist.value("name"_L1).toString();
    result += TagSourceSearch::CleanDiscogsArtist(name);
    const QString join = artist.value("join"_L1).toString();
    if (!join.isEmpty()) {
      result += join == ","_L1 ? u", "_s : u' ' + join + u' ';
    }
  }
  return result.trimmed();

}

}  // namespace

TagSourceSearch::TagSourceSearch(QNetworkAccessManager *network, QObject *parent) : QObject(parent), network_(network), token_error_(TokenError::None), generation_(0) {}

TagSourceSearch::~TagSourceSearch() {
  CancelAll();
}

QString TagSourceSearch::SourceName(const Source source) {

  switch (source) {
    case Source::MusicBrainz: return u"MusicBrainz"_s;
    case Source::Discogs: return u"Discogs"_s;
  }
  return QString();

}

bool TagSourceSearch::SendsDiscogsToken(const QUrl &url) {

  return url.isValid() && url.scheme() == "https"_L1 && url.host() == "api.discogs.com"_L1;

}

QString TagSourceSearch::CleanDiscogsToken(const QString &token) {

  QString result;
  result.reserve(token.size());
  for (const QChar c : token) {
    // Spaces and line breaks, and invisible characters like the zero width space or the byte order mark, which can come with copying from a web page.
    if (c.isSpace() || c.category() == QChar::Other_Format || c.category() == QChar::Other_Control) continue;
    result += c;
  }

  // Quotes around the token, also typographic ones.
  static const QString quotes = u"\"'\u201C\u201D\u201E\u2018\u2019\u201A\u00AB\u00BB`"_s;
  while (result.size() >= 2 && quotes.contains(result.front()) && quotes.contains(result.back())) {
    result = result.mid(1, result.size() - 2);
  }

  // The whole header value, like it is in the documentation of Discogs, or a query parameter of an URL.
  for (const QString &prefix : {u"Authorization:"_s, u"Discogstoken="_s, u"token="_s, u"&token="_s, u"?token="_s}) {
    if (result.startsWith(prefix, Qt::CaseInsensitive)) result = result.mid(prefix.size());
  }
  while (result.size() >= 2 && quotes.contains(result.front()) && quotes.contains(result.back())) {
    result = result.mid(1, result.size() - 2);
  }

  return result;

}

bool TagSourceSearch::ValidDiscogsToken(const QString &token) {

  if (token.isEmpty()) return false;
  for (const QChar c : token) {
    const char16_t u = c.unicode();
    const bool valid = (u >= u'a' && u <= u'z') || (u >= u'A' && u <= u'Z') || (u >= u'0' && u <= u'9') || u == u'-' || u == u'.' || u == u'_' || u == u'~' || u == u'+' || u == u'/' || u == u'=';
    if (!valid) return false;
  }
  return true;

}

TagSourceSearch::TokenError TagSourceSearch::DiscogsTokenError(const int http_status, const QByteArray &data) {

  if (http_status != 401) return TokenError::None;
  const QString message = ParseObject(data, nullptr).value("message"_L1).toString();
  if (message.contains("must authenticate"_L1, Qt::CaseInsensitive)) return TokenError::Missing;
  return TokenError::Rejected;

}

QString TagSourceSearch::TokenFingerprint(const QString &token) {

  return QString::fromLatin1(QCryptographicHash::hash(token.toUtf8(), QCryptographicHash::Sha256).toHex().left(8));

}

void TagSourceSearch::LogTokenError() const {

  if (token_error_ == TokenError::None) return;
  // Never the token itself, only what shows whether the sent token is the expected one: the length, whether it has only valid characters, and the start of its SHA-256 hash, which can be compared with "printf %s TOKEN | sha256sum".
  qLog(Info) << "Discogs did not accept the token:" << (token_error_ == TokenError::Missing ? "no token received" : "token rejected") << "- sent token length" << discogs_token_.size() << "valid characters" << ValidDiscogsToken(discogs_token_) << "SHA-256 starts with" << TokenFingerprint(discogs_token_);

}

QNetworkReply *TagSourceSearch::Get(const QUrl &url, const Source source, const bool authenticate) {

  QNetworkRequest request(url);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  request.setRawHeader("Accept", "application/json");
  if (authenticate && source == Source::Discogs && !discogs_token_.isEmpty() && SendsDiscogsToken(url)) {
    request.setRawHeader("Authorization", "Discogs token=" + discogs_token_.trimmed().toUtf8());
    // Qt keeps the headers when following a redirect, also to another server, so the token is only sent to the same server.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    // The replies to authenticated requests are not stored in the disk cache.
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
  }
  QNetworkReply *reply = network_->get(request);
  replies_ << reply;
  return reply;

}

void TagSourceSearch::Request(const QUrl &url, const Source source, const bool authenticate, const bool throttle, const qint64 max_size, const std::function<void(QNetworkReply *reply, const QByteArray &data)> &handler, const int retries) {

  const int generation = generation_;
  const auto send = [this, url, source, authenticate, throttle, max_size, handler, generation, retries]() {
    if (generation != generation_) return;
    if (throttle) musicbrainz_timer_.restart();
    QNetworkReply *reply = Get(url, source, authenticate);
    // A reply which is larger than the limit is aborted, it finishes with an error then.
    QObject::connect(reply, &QNetworkReply::downloadProgress, this, [reply, max_size](const qint64 received, const qint64 total) {
      if (received > max_size || total > max_size) {
        reply->setProperty("strawberrytag_too_large", true);
        reply->abort();
      }
    });
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, url, source, authenticate, throttle, handler, max_size, retries]() {
      replies_.removeAll(reply);
      reply->deleteLater();
      const int http_status = HttpStatus(reply);
      if (RetryRequest(source, http_status, retries)) {
        const int generation_retry = generation_;
        Q_EMIT Retrying(source, retries + 2, kMaxRetries + 1);
        QTimer::singleShot(static_cast<int>(RetryDelayMsec(reply->rawHeader("Retry-After"))), this, [this, url, source, authenticate, throttle, max_size, handler, retries, generation_retry]() {
          if (generation_retry != generation_) return;
          Request(url, source, authenticate, throttle, max_size, handler, retries + 1);
        });
        return;
      }
      const QByteArray data = reply->read(max_size + 1);
      if (data.size() > max_size) reply->setProperty("strawberrytag_too_large", true);
      handler(reply, reply->property("strawberrytag_too_large").toBool() ? QByteArray() : data);
    });
  };

  qint64 delay = 0;
  if (throttle && musicbrainz_timer_.isValid()) {
    delay = std::max(0LL, kMusicBrainzIntervalMsec - musicbrainz_timer_.elapsed());
  }
  if (delay > 0) {
    QTimer::singleShot(static_cast<int>(delay), this, send);
  }
  else {
    send();
  }

}

int TagSourceSearch::HttpStatus(const QNetworkReply *reply) {

  const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (status >= 400) return status;

  switch (reply->error()) {
    case QNetworkReply::InternalServerError:
      return 500;
    case QNetworkReply::ServiceUnavailableError:
      return 503;
    default:
      return status;
  }

}

bool TagSourceSearch::RetryRequest(const Source source, const int http_status, const int retries) {

  // MusicBrainz replies 503 when it's busy or the rate limit is reached, 429 is the usual status for too many requests.
  return source == Source::MusicBrainz && (http_status == 503 || http_status == 429) && retries < kMaxRetries;

}

qint64 TagSourceSearch::RetryDelayMsec(const QByteArray &retry_after) {

  // MusicBrainz accepts requests again for a moment every few seconds, so the requests are sent at a steady rate, with longer waits these moments would be missed.
  bool ok = false;
  const qint64 seconds = retry_after.trimmed().toLongLong(&ok);
  const qint64 delay = ok && seconds > 0 ? std::min(seconds, 30LL) * 1000 : kMusicBrainzIntervalMsec;
  return std::max(delay, kMusicBrainzIntervalMsec);

}

void TagSourceSearch::CancelAll() {

  ++generation_;

  for (const QPointer<QNetworkReply> &reply : std::as_const(replies_)) {
    if (!reply) continue;
    QObject::disconnect(reply, nullptr, this, nullptr);
    reply->abort();
    reply->deleteLater();
  }
  replies_.clear();

}

QString TagSourceSearch::ReplyError(QNetworkReply *reply, const QByteArray &data) {

  if (reply->property("strawberrytag_too_large").toBool()) return u"The reply is too large"_s;
  if (reply->error() == QNetworkReply::NoError) return QString();
  // The APIs return the error in a JSON object.
  QString error;
  const QJsonObject object = ParseObject(data, &error);
  QString message = object.value("message"_L1).toString();
  if (message.isEmpty()) message = object.value("error"_L1).toString();
  const int status = HttpStatus(reply);
  if (!message.isEmpty()) return status > 0 ? u"%1 (HTTP %2)"_s.arg(message).arg(status) : message;
  // A request which got no reply in time is aborted by the network access manager, requests cancelled by this class don't get here.
  if (reply->error() == QNetworkReply::OperationCanceledError) return u"The server did not reply in time"_s;
  // Qt's error string is like "Error transferring <URL> - server replied: <reason>", which is long and without reason for HTTP/2.
  if (status >= 400) {
    const QString reason = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString().trimmed();
    return reason.isEmpty() ? u"The server replied with HTTP status %1"_s.arg(status) : u"The server replied with HTTP status %1 (%2)"_s.arg(status).arg(reason);
  }
  return reply->errorString();

}

void TagSourceSearch::SearchReleases(const Source source, const QString &artist, const QString &album, const QString &title) {

  CancelAll();

  QUrl url;
  QUrlQuery query;
  switch (source) {
    case Source::MusicBrainz:{
      // Lucene query syntax, the values are quoted, quotes and backslashes in them are escaped.
      const auto quote = [](QString value) -> QString {
        value.replace(u'\\', u"\\\\"_s).replace(u'"', u"\\\""_s);
        return u'"' + value + u'"';
      };
      QStringList terms;
      if (!artist.isEmpty()) terms << u"artist:"_s + quote(artist);
      if (!album.isEmpty()) terms << u"release:"_s + quote(album);
      // With a title the recordings are searched, their releases are the result.
      if (!title.isEmpty()) terms << u"recording:"_s + quote(title);
      url = QUrl(QLatin1String(kMusicBrainzUrl) + (title.isEmpty() ? u"/release/"_s : u"/recording/"_s));
      query.addQueryItem(u"query"_s, terms.join(u" AND "_s));
      query.addQueryItem(u"fmt"_s, u"json"_s);
      query.addQueryItem(u"limit"_s, QString::number(kSearchLimit));
      break;
    }
    case Source::Discogs:{
      url = QUrl(QLatin1String(kDiscogsUrl) + u"/database/search"_s);
      query.addQueryItem(u"type"_s, u"release"_s);
      if (!artist.isEmpty()) query.addQueryItem(u"artist"_s, artist);
      if (!album.isEmpty()) query.addQueryItem(u"release_title"_s, album);
      if (!title.isEmpty()) query.addQueryItem(u"track"_s, title);
      query.addQueryItem(u"per_page"_s, QString::number(kSearchLimit));
      break;
    }
  }
  url.setQuery(query);

  qLog(Debug) << "Tag source search" << url;

  const bool recordings = source == Source::MusicBrainz && !title.isEmpty();
  token_error_ = TokenError::None;
  Request(url, source, true, source == Source::MusicBrainz, kMaxApiReplySize, [this, source, recordings](QNetworkReply *reply, const QByteArray &data) {
    QString error = ReplyError(reply, data);
    if (!error.isEmpty() && source == Source::Discogs) {
      token_error_ = DiscogsTokenError(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), data);
      LogTokenError();
    }
    ReleaseList releases;
    if (error.isEmpty()) {
      if (recordings) releases = ParseMusicBrainzRecordingSearch(data, &error);
      else releases = source == Source::MusicBrainz ? ParseMusicBrainzSearch(data, &error) : ParseDiscogsSearch(data, &error);
    }
    Q_EMIT ReleasesFound(releases, error);
  });

}

void TagSourceSearch::LoadRelease(const Release &release) {

  CancelAll();

  QUrl url;
  if (release.source == Source::MusicBrainz) {
    url = QUrl(QLatin1String(kMusicBrainzUrl) + u"/release/"_s + release.id);
    QUrlQuery query;
    query.addQueryItem(u"inc"_s, u"recordings+artist-credits+labels+genres+release-groups"_s);
    query.addQueryItem(u"fmt"_s, u"json"_s);
    url.setQuery(query);
  }
  else {
    url = QUrl(QLatin1String(kDiscogsUrl) + u"/releases/"_s + release.id);
  }

  token_error_ = TokenError::None;
  Request(url, release.source, true, release.source == Source::MusicBrainz, kMaxApiReplySize, [this, release](QNetworkReply *reply, const QByteArray &data) {
    QString error = ReplyError(reply, data);
    if (!error.isEmpty() && release.source == Source::Discogs) {
      token_error_ = DiscogsTokenError(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), data);
      LogTokenError();
    }
    Release loaded = release;
    if (error.isEmpty()) {
      const bool success = release.source == Source::MusicBrainz ? ParseMusicBrainzRelease(data, &loaded, &error) : ParseDiscogsRelease(data, &loaded, &error);
      if (!success && error.isEmpty()) error = u"Could not parse the release"_s;
    }
    Q_EMIT ReleaseLoaded(loaded, error);
  });

}

void TagSourceSearch::LoadCover(const QUrl &url) {

  // The cover URL comes from the reply of the API, only web URLs are loaded, not local files.
  if (!url.isValid() || (url.scheme() != "https"_L1 && url.scheme() != "http"_L1)) {
    Q_EMIT CoverLoaded(url, QByteArray(), QString(), u"No cover"_s);
    return;
  }

  // The cover is loaded without the Discogs token, the image servers don't need it.
  Request(url, url.host().contains("discogs"_L1) ? Source::Discogs : Source::MusicBrainz, false, false, kMaxCoverReplySize, [this, url](QNetworkReply *reply, const QByteArray &data) {
    if (reply->property("strawberrytag_too_large").toBool()) {
      Q_EMIT CoverLoaded(url, QByteArray(), QString(), u"The cover is too large"_s);
      return;
    }
    if (reply->error() != QNetworkReply::NoError) {
      Q_EMIT CoverLoaded(url, QByteArray(), QString(), reply->errorString());
      return;
    }
    // The type is taken from the data, the header of the server can be wrong, covers can be JPEG, PNG, WebP, AVIF or JPEG XL images.
    const QString mimetype = Utilities::MimeTypeFromData(data);
    Q_EMIT CoverLoaded(url, data, mimetype, QString());
  });

}

namespace {

TagSourceSearch::Release MusicBrainzRelease(const QJsonObject &json_release) {

  TagSourceSearch::Release release;
  release.source = TagSourceSearch::Source::MusicBrainz;
  release.id = json_release.value("id"_L1).toString();
  release.title = json_release.value("title"_L1).toString();
  release.artist = MusicBrainzArtistCredit(json_release.value("artist-credit"_L1).toArray());
  release.year = YearFromDate(json_release.value("date"_L1).toString());
  release.country = json_release.value("country"_L1).toString();
  release.track_count = json_release.value("track-count"_L1).toInt();
  QStringList formats;
  const QJsonArray media = json_release.value("media"_L1).toArray();
  for (const QJsonValue &medium : media) {
    const QString format = medium.toObject().value("format"_L1).toString();
    if (!format.isEmpty() && !formats.contains(format)) formats << format;
  }
  release.format = formats.join(u", "_s);
  release.disc_count = std::max(1, static_cast<int>(media.count()));
  const QJsonArray label_info = json_release.value("label-info"_L1).toArray();
  if (!label_info.isEmpty()) {
    release.label = label_info.first().toObject().value("label"_L1).toObject().value("name"_L1).toString();
  }
  release.cover_url = QUrl(QLatin1String(kCoverArtArchiveUrl) + u'/' + release.id + u"/front-500"_s);
  return release;

}

}  // namespace

QString TagSourceSearch::NormalizedTitle(const QString &title) {

  QString normalized;
  for (const QChar c : title) {
    if (c.isLetterOrNumber()) normalized += c.toCaseFolded();
  }
  return normalized;

}

TagSourceSearch::ReleaseList TagSourceSearch::ParseMusicBrainzSearch(const QByteArray &data, QString *error) {

  ReleaseList releases;
  const QJsonObject object = ParseObject(data, error);
  const QJsonArray array = object.value("releases"_L1).toArray();
  for (const QJsonValue &value : array) {
    const Release release = MusicBrainzRelease(value.toObject());
    if (!release.id.isEmpty()) releases << release;
  }
  return releases;

}

TagSourceSearch::ReleaseList TagSourceSearch::ParseMusicBrainzRecordingSearch(const QByteArray &data, QString *error) {

  ReleaseList releases;
  QStringList ids;
  const QJsonObject object = ParseObject(data, error);
  const QJsonArray recordings = object.value("recordings"_L1).toArray();
  for (const QJsonValue &recording_value : recordings) {
    const QJsonObject recording = recording_value.toObject();
    const QString recording_title = recording.value("title"_L1).toString();
    const QString recording_artist = MusicBrainzArtistCredit(recording.value("artist-credit"_L1).toArray());
    const QJsonArray json_releases = recording.value("releases"_L1).toArray();
    for (const QJsonValue &release_value : json_releases) {
      const QJsonObject json_release = release_value.toObject();
      Release release = MusicBrainzRelease(json_release);
      if (release.id.isEmpty() || ids.contains(release.id)) continue;
      ids << release.id;
      if (release.artist.isEmpty()) release.artist = recording_artist;
      // The releases of a recording only have the medium with the track, the number of discs is known when the release is loaded.
      release.format.clear();
      release.disc_count = 1;
      QString position;
      const QJsonArray media = json_release.value("media"_L1).toArray();
      if (!media.isEmpty()) {
        const QJsonObject medium = media.first().toObject();
        release.format = medium.value("format"_L1).toString();
        const QJsonArray tracks = medium.value("track"_L1).toArray();
        const QString number = tracks.isEmpty() ? QString() : tracks.first().toObject().value("number"_L1).toString();
        const int disc = medium.value("position"_L1).toInt();
        if (!number.isEmpty()) position = disc > 1 ? u"%1-%2"_s.arg(disc).arg(number) : number;
      }
      release.found_track = position.isEmpty() ? recording_title : position + u' ' + recording_title;
      releases << release;
    }
  }
  return releases;

}

int TagSourceSearch::FindTrackByTitle(const Release &release, const QString &title) {

  const QString normalized = NormalizedTitle(title);
  if (normalized.isEmpty()) return -1;

  int containing = -1;
  for (int i = 0; i < release.tracks.count(); ++i) {
    const QString track_title = NormalizedTitle(release.tracks.at(i).title);
    if (track_title.isEmpty()) continue;
    if (track_title == normalized) return i;
    if (containing < 0 && (track_title.contains(normalized) || normalized.contains(track_title))) containing = i;
  }
  return containing;

}

bool TagSourceSearch::ParseMusicBrainzRelease(const QByteArray &data, Release *release, QString *error) {

  const QJsonObject object = ParseObject(data, error);
  if (object.isEmpty() || !object.contains("media"_L1)) return false;

  release->title = object.value("title"_L1).toString(release->title);
  const QString artist = MusicBrainzArtistCredit(object.value("artist-credit"_L1).toArray());
  if (!artist.isEmpty()) release->artist = artist;
  const int year = YearFromDate(object.value("date"_L1).toString());
  if (year > 0) release->year = year;

  // The genre with the most votes, of the release, or of the release group when the release has none.
  const auto best_genre = [](const QJsonArray &genres) {
    QString best;
    int best_count = -1;
    for (const QJsonValue &value : genres) {
      const QJsonObject genre = value.toObject();
      const int count = genre.value("count"_L1).toInt();
      if (count > best_count) {
        best_count = count;
        best = genre.value("name"_L1).toString();
      }
    }
    if (!best.isEmpty()) best[0] = best[0].toUpper();
    return best;
  };
  QString genre = best_genre(object.value("genres"_L1).toArray());
  if (genre.isEmpty()) genre = best_genre(object.value("release-group"_L1).toObject().value("genres"_L1).toArray());
  if (!genre.isEmpty()) release->genre = genre;

  const QJsonObject cover_art_archive = object.value("cover-art-archive"_L1).toObject();
  if (cover_art_archive.contains("front"_L1) && !cover_art_archive.value("front"_L1).toBool()) {
    release->cover_url = QUrl();
  }

  release->tracks.clear();
  const QJsonArray media = object.value("media"_L1).toArray();
  release->disc_count = std::max(1, static_cast<int>(media.count()));
  for (const QJsonValue &medium_value : media) {
    const QJsonObject medium = medium_value.toObject();
    const int disc = medium.value("position"_L1).toInt(-1);
    const QJsonArray tracks = medium.value("tracks"_L1).toArray();
    for (const QJsonValue &track_value : tracks) {
      const QJsonObject json_track = track_value.toObject();
      Track track;
      track.disc = disc;
      track.track = json_track.value("position"_L1).toInt(-1);
      track.title = json_track.value("title"_L1).toString();
      track.artist = MusicBrainzArtistCredit(json_track.value("artist-credit"_L1).toArray());
      if (track.artist.isEmpty()) track.artist = release->artist;
      track.length_msec = Utilities::DurationToNanosec(json_track.value("length"_L1).toDouble(), 1);
      release->tracks << track;
    }
  }
  release->track_count = static_cast<int>(release->tracks.count());

  return !release->tracks.isEmpty();

}

TagSourceSearch::ReleaseList TagSourceSearch::ParseDiscogsSearch(const QByteArray &data, QString *error) {

  ReleaseList releases;
  const QJsonObject object = ParseObject(data, error);
  const QJsonArray results = object.value("results"_L1).toArray();
  for (const QJsonValue &value : results) {
    const QJsonObject result = value.toObject();
    Release release;
    release.source = Source::Discogs;
    release.id = QString::number(result.value("id"_L1).toVariant().toLongLong());
    // The title of a search result is "Artist - Title".
    const QString title = result.value("title"_L1).toString();
    const qsizetype separator = title.indexOf(" - "_L1);
    if (separator > 0) {
      release.artist = CleanDiscogsArtist(title.left(separator));
      release.title = title.mid(separator + 3);
    }
    else {
      release.title = title;
    }
    release.year = result.value("year"_L1).toString().toInt();
    if (release.year <= 0) release.year = -1;
    release.country = result.value("country"_L1).toString();
    QStringList formats;
    for (const QJsonValue &format : result.value("format"_L1).toArray()) formats << format.toString();
    release.format = formats.join(u", "_s);
    const QJsonArray labels = result.value("label"_L1).toArray();
    if (!labels.isEmpty()) release.label = labels.first().toString();
    const QJsonArray genres = result.value("genre"_L1).toArray();
    if (!genres.isEmpty()) release.genre = genres.first().toString();
    release.cover_url = QUrl(result.value("cover_image"_L1).toString());
    if (release.id != "0"_L1) releases << release;
  }
  return releases;

}

bool TagSourceSearch::ParseDiscogsRelease(const QByteArray &data, Release *release, QString *error) {

  const QJsonObject object = ParseObject(data, error);
  if (object.isEmpty() || !object.contains("tracklist"_L1)) return false;

  release->title = object.value("title"_L1).toString(release->title);
  const QString artist = DiscogsArtists(object.value("artists"_L1).toArray());
  if (!artist.isEmpty()) release->artist = artist;
  const int year = object.value("year"_L1).toInt();
  if (year > 0) release->year = year;
  const QJsonArray genres = object.value("genres"_L1).toArray();
  if (!genres.isEmpty()) release->genre = genres.first().toString();
  const QJsonArray labels = object.value("labels"_L1).toArray();
  if (!labels.isEmpty()) release->label = CleanDiscogsArtist(labels.first().toObject().value("name"_L1).toString());

  // The primary image, or the first one.
  const QJsonArray images = object.value("images"_L1).toArray();
  QUrl first_image;
  QUrl primary_image;
  for (const QJsonValue &value : images) {
    const QJsonObject image = value.toObject();
    const QUrl url(image.value("uri"_L1).toString());
    if (!url.isValid() || url.isEmpty()) continue;
    if (first_image.isEmpty()) first_image = url;
    if (primary_image.isEmpty() && image.value("type"_L1).toString() == "primary"_L1) primary_image = url;
  }
  if (!primary_image.isEmpty()) release->cover_url = primary_image;
  else if (!first_image.isEmpty()) release->cover_url = first_image;

  // The positions are like "1", "A1" for vinyl, or "1-3" and "CD1-3" for releases with several discs.
  static const QRegularExpression disc_position(u"^(?:CD|DVD|Disc)?\\s*(\\d+)\\s*[-.]\\s*(\\d+)$"_s, QRegularExpression::CaseInsensitiveOption);
  release->tracks.clear();
  QMap<int, int> track_counter;
  int max_disc = 1;
  // The tracks below an index track, like the movements of a work, are in its sub tracks. An index track with a position is one track, and its sub tracks are only parts of it.
  QJsonArray tracklist;
  const QJsonArray json_tracklist = object.value("tracklist"_L1).toArray();
  for (const QJsonValue &value : json_tracklist) {
    QJsonObject json_track = value.toObject();
    if (json_track.value("type_"_L1).toString() == "index"_L1) {
      if (json_track.value("position"_L1).toString().trimmed().isEmpty()) {
        const QJsonArray sub_tracks = json_track.value("sub_tracks"_L1).toArray();
        for (const QJsonValue &sub_track : sub_tracks) tracklist.append(sub_track);
        continue;
      }
      json_track.insert("type_"_L1, "track"_L1);
    }
    tracklist.append(json_track);
  }
  for (const QJsonValue &value : std::as_const(tracklist)) {
    const QJsonObject json_track = value.toObject();
    const QString type = json_track.value("type_"_L1).toString(u"track"_s);
    if (type != "track"_L1) continue;
    Track track;
    const QString position = json_track.value("position"_L1).toString().trimmed();
    const QRegularExpressionMatch match = disc_position.match(position);
    if (match.hasMatch()) {
      track.disc = match.captured(1).toInt();
      track.track = match.captured(2).toInt();
    }
    else {
      track.disc = 1;
      track.track = ++track_counter[1];
    }
    max_disc = std::max(max_disc, track.disc);
    track.title = json_track.value("title"_L1).toString();
    track.artist = DiscogsArtists(json_track.value("artists"_L1).toArray());
    if (track.artist.isEmpty()) track.artist = release->artist;
    track.length_msec = ParseDuration(json_track.value("duration"_L1).toString());
    release->tracks << track;
  }
  release->disc_count = max_disc;
  release->track_count = static_cast<int>(release->tracks.count());

  return !release->tracks.isEmpty();

}

QString TagSourceSearch::CleanDiscogsArtist(const QString &artist) {

  static const QRegularExpression number_suffix(u"\\s+\\(\\d+\\)$"_s);
  QString result = artist;
  result.remove(number_suffix);
  // Discogs puts the article at the end, like "Beatles, The", it's kept as Discogs has it.
  return result.trimmed();

}

qint64 TagSourceSearch::ParseDuration(const QString &duration) {

  const QStringList parts = duration.trimmed().split(u':');
  if (parts.isEmpty() || parts.count() > 3) return 0;
  qint64 seconds = 0;
  for (const QString &part : parts) {
    bool ok = false;
    const int value = part.toInt(&ok);
    if (!ok) return 0;
    seconds = seconds * 60 + value;
  }
  return seconds * 1000;

}
