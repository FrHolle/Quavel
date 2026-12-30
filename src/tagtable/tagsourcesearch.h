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

#ifndef TAGSOURCESEARCH_H
#define TAGSOURCESEARCH_H

#include <QObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QByteArray>
#include <QUrl>
#include <QPointer>
#include <QElapsedTimer>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

// Searches releases (albums) by artist and album at MusicBrainz or Discogs, and loads their track lists, like the tag sources of Mp3tag.
class TagSourceSearch : public QObject {
  Q_OBJECT

 public:
  enum class Source {
    MusicBrainz,
    Discogs
  };

  struct Track {
    int disc = -1;
    int track = -1;
    QString title;
    QString artist;
    qint64 length_msec = 0;
  };

  struct Release {
    Source source = Source::MusicBrainz;
    QString id;
    QString title;
    QString artist;
    int year = -1;
    QString country;
    QString format;
    QString label;
    QString genre;
    int track_count = 0;
    // The number of discs, the disc number is only set in the tags for releases with more than one disc.
    int disc_count = 1;
    QUrl cover_url;
    QList<Track> tracks;
    // For a search by title: the position and title of the found track, like "2-5 Title".
    QString found_track;
  };
  using ReleaseList = QList<Release>;

  // What was wrong with the Discogs token when a request failed.
  enum class TokenError {
    None,
    // Discogs got no token, it replies "You must authenticate to access this resource".
    Missing,
    // Discogs doesn't know the token, it replies "Invalid consumer token", also for a token which was replaced by a new one.
    Rejected
  };

  explicit TagSourceSearch(QNetworkAccessManager *network, QObject *parent = nullptr);
  ~TagSourceSearch() override;

  static QString SourceName(const Source source);

  // The personal access token for Discogs, which needs authentication for searching.
  void set_discogs_token(const QString &token) { discogs_token_ = token; }
  QString discogs_token() const { return discogs_token_; }
  // What was wrong with the token in the last failed Discogs request, read when ReleasesFound or ReleaseLoaded has an error.
  TokenError token_error() const { return token_error_; }

  // The token as Discogs needs it, without what is often copied with it: spaces and line breaks, invisible characters, quotes or a "Discogs token=" prefix.
  static QString CleanDiscogsToken(const QString &token);
  // Whether the token only has characters a token can have, the ones of the token68 syntax of the Authorization header.
  static bool ValidDiscogsToken(const QString &token);
  // The token error of a reply of the Discogs API, only HTTP status 401 is one.
  static TokenError DiscogsTokenError(const int http_status, const QByteArray &data);
  // The first 8 hex digits of the SHA-256 hash of the token, logged instead of the token, to compare it with the expected one.
  static QString TokenFingerprint(const QString &token);

  // Searches releases by artist and album, with a title only the releases containing a track with that title.
  void SearchReleases(const Source source, const QString &artist, const QString &album, const QString &title = QString());
  void LoadRelease(const Release &release);
  void LoadCover(const QUrl &url);
  void CancelAll();

  // The parsers of the replies, public for the tests.
  static ReleaseList ParseMusicBrainzSearch(const QByteArray &data, QString *error = nullptr);
  // The releases of the recordings found by a recording search, each release once.
  static ReleaseList ParseMusicBrainzRecordingSearch(const QByteArray &data, QString *error = nullptr);
  static bool ParseMusicBrainzRelease(const QByteArray &data, Release *release, QString *error = nullptr);
  static ReleaseList ParseDiscogsSearch(const QByteArray &data, QString *error = nullptr);
  static bool ParseDiscogsRelease(const QByteArray &data, Release *release, QString *error = nullptr);
  // Discogs adds a number in brackets to artists with the same name, like "Air (2)".
  static QString CleanDiscogsArtist(const QString &artist);
  // Parses a duration like "3:45" or "1:02:03".
  static qint64 ParseDuration(const QString &duration);
  // Whether the Discogs token is sent with a request to the URL: only to the Discogs API over HTTPS, never to the image servers or over plain HTTP.
  static bool SendsDiscogsToken(const QUrl &url);
  // The largest reply which is read, larger replies are aborted, so a reply can't use up the memory.
  static constexpr qint64 kMaxApiReplySize = 16LL * 1024 * 1024;
  static constexpr qint64 kMaxCoverReplySize = 32LL * 1024 * 1024;
  // MusicBrainz often replies "busy" (HTTP 503) for a moment when it has much load, the request is sent again a few times then.
  static constexpr int kMaxRetries = 12;
  // The HTTP status of the reply. When the server replies with an error to a request for a cached URL, Qt uses the status and the data from the cache, but keeps the error, the status is taken from the error then.
  static int HttpStatus(const QNetworkReply *reply);
  // Whether a request getting the HTTP status is sent again, only MusicBrainz requests are, after the given number of retries.
  static bool RetryRequest(const Source source, const int http_status, const int retries);
  // The time to wait before the next try, the Retry-After header in seconds is respected.
  static qint64 RetryDelayMsec(const QByteArray &retry_after);

  // The index of the track of the release with the given title, ignoring case, spaces and punctuation, or -1.
  // An equal title is preferred, otherwise a title containing the other one.
  static int FindTrackByTitle(const Release &release, const QString &title);
  // Lower case letters and digits only, so "The Wrong Door!" and "the wrong door" are equal.
  static QString NormalizedTitle(const QString &title);

 Q_SIGNALS:
  void ReleasesFound(const TagSourceSearch::ReleaseList &releases, const QString &error);
  void ReleaseLoaded(const TagSourceSearch::Release &release, const QString &error);
  void CoverLoaded(const QUrl &url, const QByteArray &data, const QString &mimetype, const QString &error);
  // The server is busy, the request is sent again, retry is the number of the next try.
  void Retrying(const TagSourceSearch::Source source, const int retry, const int max_retries);

 private:
  // The Discogs token is only sent with authenticate, which is only used for API requests.
  QNetworkReply *Get(const QUrl &url, const Source source, const bool authenticate);
  // Sends the request, MusicBrainz requests are delayed to send at most one per second, as MusicBrainz requires.
  // A reply larger than max_size is aborted, it finishes with an error then.
  // The handler is not called when the requests are cancelled before the reply.
  // A MusicBrainz request which gets a busy reply is sent again, the handler gets the last reply.
  void Request(const QUrl &url, const Source source, const bool authenticate, const bool throttle, const qint64 max_size, const std::function<void(QNetworkReply *reply, const QByteArray &data)> &handler, const int retries = 0);
  static QString ReplyError(QNetworkReply *reply, const QByteArray &data);
  void LogTokenError() const;

  QNetworkAccessManager *network_;
  QString discogs_token_;
  TokenError token_error_;
  QList<QPointer<QNetworkReply>> replies_;
  QElapsedTimer musicbrainz_timer_;
  // Incremented when the requests are cancelled, so delayed requests are not sent.
  int generation_;
};

#endif  // TAGSOURCESEARCH_H
