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

#include "config.h"

#include <memory>
#include <functional>

#include "gtest_include.h"

#include <QObject>
#include <QByteArray>
#include <QTimer>
#include <QUrl>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QList>
#include <QEvent>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkRequest>
#include <QNetworkReply>

#include "replychanger.h"

#include "includes/shared_ptr.h"
#include "core/logging.h"
#include "core/settings.h"
#include "core/song.h"
#include "core/taskmanager.h"
#include "lyrics/lyricsprovider.h"
#include "lyrics/lyricssearchrequest.h"
#include "lyrics/lyricssearchresult.h"
#include "lyrics/lrcliblyricsprovider.h"
#include "lyrics/ovhlyricsprovider.h"
#include "lyrics/letraslyricsprovider.h"
#include "lyrics/azlyricscomlyricsprovider.h"
#include "lyrics/elyricsnetlyricsprovider.h"
#include "lyrics/songlyricscomlyricsprovider.h"
#include "covermanager/coverprovider.h"
#include "covermanager/albumcoverfetcher.h"
#include "covermanager/deezercoverprovider.h"
#include "covermanager/discogscoverprovider.h"
#include "covermanager/lastfmcoverprovider.h"
#include "covermanager/musicbrainzcoverprovider.h"
#include "constants/lastfmsettings.h"
#include "constants/listenbrainzsettings.h"
#include "constants/scrobblersettings.h"
#include "scrobbler/lastfmscrobbler.h"
#include "scrobbler/listenbrainzscrobbler.h"
#include "scrobbler/scrobblersettingsservice.h"
#include "constants/discogssettings.h"
#ifdef HAVE_TAGFETCHER
#  include "tagfetcher/musicbrainzclient.h"
#endif
#include "radios/radiochannel.h"
#include "radios/radiobrowserservice.h"
#include "radios/somafmservice.h"
#include "radios/radioparadiseservice.h"

using std::make_shared;
using namespace Qt::Literals::StringLiterals;

namespace {

// The many errors of the changed replies are not logged.
class ChangedRepliesTest : public ::testing::Test {
 protected:
  void SetUp() override { logging::SetLevels(u"*:0"_s); }
  void TearDown() override { logging::SetLevels(u"*:4"_s); }
};

// The providers which need API credentials use these, builds without compiled credentials would skip them otherwise.
void SetApiCredentials(const QString &settings_group, const char *use_custom_api_credentials, const char *client_id, const char *client_secret) {

  Settings s;
  s.beginGroup(settings_group);
  s.setValue(use_custom_api_credentials, true);
  s.setValue(client_id, u"client_id"_s);
  s.setValue(client_secret, u"client_secret"_s);
  s.endGroup();

}

// The tags the HTML lyrics providers look for, and other HTML.
QStringList HtmlTokens() {

  return QStringList() << u"<div>"_s << u"</div>"_s << u"<div class=\"x\">"_s << u"<div id='inlyr' class='x'>"_s << u"<div class=\"lyric-original\">"_s << u"<div id=\"songLyricsDiv\" class=\"x\">"_s
                       << u"<!-- Usage of azlyrics.com content by any third-party lyrics provider is prohibited by our licensing agreement. Sorry about that. -->"_s
                       << u"<br>"_s << u"<br />"_s << u"<p>"_s << u"</p>"_s << u"<a href=\"x\">link</a>"_s << u"<script>"_s << u"</script>"_s << u"<div class=\"x\">×</div>"_s
                       << u"&amp;"_s << u"&lt;"_s << u"&#39;"_s << u"&#99999999;"_s << u"&"_s << u"<"_s << u">"_s << u"\n"_s << u"\r\n"_s << u"\t"_s << u"la la la "_s
                       << u"\"track_name\": \""_s << u"\""_s << u"\\\""_s << u"\\u0000"_s << u"\\uD800"_s << u"\\"_s << u"there are no lyrics to"_s;

}

// Runs the lyrics provider with changed replies for each seed, it has to finish the search.
void RunLyricsProvider(const std::function<LyricsProvider*(SharedPtr<NetworkAccessManager>)> &create_provider, const std::function<void(ChangingNetworkAccessManager*)> &add_replies, const QStringList &keys) {

  const int iterations = ChangedReplyIterations();
  for (int seed = 0; seed < iterations; ++seed) {
    SCOPED_TRACE(QStringLiteral("seed %1").arg(seed).toStdString());
    SharedPtr<ChangingNetworkAccessManager> network = make_shared<ChangingNetworkAccessManager>(static_cast<quint32>(seed), keys);
    add_replies(&*network);
    std::unique_ptr<LyricsProvider> provider(create_provider(network));
    bool finished = false;
    QObject::connect(&*provider, &LyricsProvider::SearchFinished, &*provider, [&finished]() { finished = true; });
    LyricsSearchRequest request;
    request.artist = u"Artist"_s;
    request.albumartist = u"Artist"_s;
    request.album = u"Album"_s;
    request.title = u"Title"_s;
    request.duration = 200000;
    ASSERT_TRUE(provider->StartSearchAsync(1, request));
    EXPECT_TRUE(ProcessEventsUntil([&finished]() { return finished; }));
    EXPECT_LE(network->requests(), ChangingNetworkAccessManager::kMaxRequests);
    provider.reset();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }

}

// Runs the cover provider with changed replies for each seed, it has to finish the search.
void RunCoverProvider(const std::function<CoverProvider*(SharedPtr<NetworkAccessManager>)> &create_provider, const std::function<void(ChangingNetworkAccessManager*)> &add_replies, const QStringList &keys) {

  const int iterations = ChangedReplyIterations();
  for (int seed = 0; seed < iterations; ++seed) {
    SCOPED_TRACE(QStringLiteral("seed %1").arg(seed).toStdString());
    SharedPtr<ChangingNetworkAccessManager> network = make_shared<ChangingNetworkAccessManager>(static_cast<quint32>(seed), keys);
    add_replies(&*network);
    std::unique_ptr<CoverProvider> provider(create_provider(network));
    DontThrottle(&*provider);
    bool finished = false;
    QObject::connect(&*provider, &CoverProvider::SearchFinished, &*provider, [&finished]() { finished = true; });
    if (!provider->StartSearch(u"Artist"_s, u"Album"_s, u"Title"_s, 1)) {
      GTEST_SKIP() << "The provider has no API key in this build.";
    }
    EXPECT_TRUE(ProcessEventsUntil([&finished]() { return finished; }));
    EXPECT_LE(network->requests(), ChangingNetworkAccessManager::kMaxRequests);
    provider.reset();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }

}

// Runs the radio service with changed replies for each seed, it has to finish getting the channels.
template<typename T>
void RunRadioService(const std::function<void(ChangingNetworkAccessManager*)> &add_replies, const QStringList &keys) {

  const int iterations = ChangedReplyIterations();
  for (int seed = 0; seed < iterations; ++seed) {
    SCOPED_TRACE(QStringLiteral("seed %1").arg(seed).toStdString());
    SharedPtr<TaskManager> task_manager = make_shared<TaskManager>();
    SharedPtr<ChangingNetworkAccessManager> network = make_shared<ChangingNetworkAccessManager>(static_cast<quint32>(seed), keys);
    add_replies(&*network);
    std::unique_ptr<T> service = std::make_unique<T>(task_manager, network);
    bool finished = false;
    QObject::connect(&*service, &RadioService::NewChannels, &*service, [&finished]() { finished = true; });
    service->GetChannels();
    EXPECT_TRUE(ProcessEventsUntil([&finished]() { return finished; }));
    EXPECT_LE(network->requests(), ChangingNetworkAccessManager::kMaxRequests);
    service.reset();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }

}

}  // namespace

TEST_F(ChangedRepliesTest, LrcLibLyricsProvider) {

  RunLyricsProvider([](SharedPtr<NetworkAccessManager> network) { return new LrcLibLyricsProvider(network); },
                    [](ChangingNetworkAccessManager *network) {
                      network->AddJsonReply(u"lrclib.net"_s, R"({"id": 1, "trackName": "Title", "artistName": "Artist", "albumName": "Album", "duration": 200, "instrumental": false, "plainLyrics": "la la", "syncedLyrics": "[00:01.00] la\n[00:02.50] la"})");
                    },
                    QStringList() << u"albumName"_s << u"artistName"_s << u"duration"_s << u"message"_s << u"name"_s << u"plainLyrics"_s << u"statusCode"_s << u"syncedLyrics"_s << u"trackName"_s << u"error"_s);

}

TEST_F(ChangedRepliesTest, OVHLyricsProvider) {

  RunLyricsProvider([](SharedPtr<NetworkAccessManager> network) { return new OVHLyricsProvider(network); },
                    [](ChangingNetworkAccessManager *network) {
                      network->AddJsonReply(u"lyrics.ovh"_s, R"({"lyrics": "la la\nla la"})");
                    },
                    QStringList() << u"error"_s << u"lyrics"_s);

}

TEST_F(ChangedRepliesTest, HtmlLyricsProviders) {

  const QList<std::function<LyricsProvider*(SharedPtr<NetworkAccessManager>)>> providers = {
    [](SharedPtr<NetworkAccessManager> network) { return new LetrasLyricsProvider(network); },
    [](SharedPtr<NetworkAccessManager> network) { return new AzLyricsComLyricsProvider(network); },
    [](SharedPtr<NetworkAccessManager> network) { return new ElyricsNetLyricsProvider(network); },
    [](SharedPtr<NetworkAccessManager> network) { return new SongLyricsComLyricsProvider(network); },
  };
  for (const std::function<LyricsProvider*(SharedPtr<NetworkAccessManager>)> &create_provider : providers) {
    RunLyricsProvider(create_provider, [](ChangingNetworkAccessManager *network) { network->AddTextReply(u"http"_s, HtmlTokens()); }, QStringList());
  }

}

TEST_F(ChangedRepliesTest, DeezerCoverProvider) {

  RunCoverProvider([](SharedPtr<NetworkAccessManager> network) { return new DeezerCoverProvider(network); },
                   [](ChangingNetworkAccessManager *network) {
                     network->AddJsonReply(u"deezer"_s, R"({"data": [{"id": 1, "title": "Album", "type": "album", "cover_big": "https://127.0.0.1/big.jpg", "cover_xl": "https://127.0.0.1/xl.jpg", "artist": {"id": 2, "name": "Artist"}, "album": {"id": 1, "title": "Album", "cover_big": "https://127.0.0.1/big.jpg", "cover_xl": "https://127.0.0.1/xl.jpg"}}], "total": 1})");
                   },
                   QStringList() << u"album"_s << u"artist"_s << u"code"_s << u"cover_big"_s << u"cover_xl"_s << u"data"_s << u"DATA"_s << u"error"_s << u"id"_s << u"message"_s << u"name"_s << u"title"_s << u"type"_s);

}

TEST_F(ChangedRepliesTest, DiscogsCoverProvider) {

  SetApiCredentials(u"Discogs"_s, DiscogsSettings::kUseCustomApiCredentials, DiscogsSettings::kClientId, DiscogsSettings::kClientSecret);

  RunCoverProvider([](SharedPtr<NetworkAccessManager> network) { return new DiscogsCoverProvider(network); },
                   [](ChangingNetworkAccessManager *network) {
                     network->AddJsonReply(u"/database/search"_s, R"({"results": [{"id": 1, "type": "master", "title": "Artist - Album", "resource_url": "https://api.discogs.com/masters/1"}, {"id": 2, "type": "release", "title": "Album", "resource_url": "https://api.discogs.com/releases/2"}]})");
                     network->AddJsonReply(u"api.discogs.com/"_s, R"({"id": 1, "title": "Album", "artists": [{"name": "Artist"}], "images": [{"type": "primary", "resource_url": "https://127.0.0.1/1.jpg", "width": 600, "height": 600}, {"type": "secondary", "resource_url": "https://127.0.0.1/2.jpg", "width": 0, "height": 0}]})");
                   },
                   QStringList() << u"artists"_s << u"height"_s << u"id"_s << u"images"_s << u"message"_s << u"name"_s << u"resource_url"_s << u"results"_s << u"title"_s << u"type"_s << u"width"_s << u"primary"_s << u"master"_s << u"release"_s);

}

TEST_F(ChangedRepliesTest, LastFmCoverProvider) {

  SetApiCredentials(QLatin1String(LastFMScrobbler::kSettingsGroup), LastFMSettings::kUseCustomApiCredentials, LastFMSettings::kClientId, LastFMSettings::kClientSecret);

  RunCoverProvider([](SharedPtr<NetworkAccessManager> network) { return new LastFmCoverProvider(network); },
                   [](ChangingNetworkAccessManager *network) {
                     network->AddJsonReply(u"audioscrobbler"_s, R"({"results": {"albummatches": {"album": [{"name": "Album", "artist": "Artist", "image": [{"#text": "https://127.0.0.1/s.png", "size": "small"}, {"#text": "https://127.0.0.1/xl.png", "size": "extralarge"}]}]}, "trackmatches": {"track": [{"name": "Title", "artist": "Artist", "image": [{"#text": "https://127.0.0.1/l.png", "size": "large"}]}]}}})");
                   },
                   QStringList() << u"album"_s << u"albummatches"_s << u"artist"_s << u"error"_s << u"extralarge"_s << u"image"_s << u"large"_s << u"medium"_s << u"message"_s << u"name"_s << u"results"_s << u"size"_s << u"small"_s << u"track"_s << u"trackmatches"_s << u"#text"_s);

}

TEST_F(ChangedRepliesTest, MusicbrainzCoverProvider) {

  RunCoverProvider([](SharedPtr<NetworkAccessManager> network) { return new MusicbrainzCoverProvider(network); },
                   [](ChangingNetworkAccessManager *network) {
                     network->AddJsonReply(u"musicbrainz"_s, R"({"releases": [{"id": "0a1b2c3d-0000-0000-0000-000000000000", "title": "Album", "artist-credit": [{"name": "Artist", "artist": {"id": "1", "name": "Artist"}}]}]})");
                   },
                   QStringList() << u"artist"_s << u"artist-credit"_s << u"error"_s << u"help"_s << u"id"_s << u"name"_s << u"releases"_s << u"title"_s);

}

#ifdef HAVE_TAGFETCHER
TEST_F(ChangedRepliesTest, MusicBrainzClient) {

  const QStringList keys = QStringList() << u"artist"_s << u"artist-credit"_s << u"date"_s << u"discs"_s << u"error"_s << u"id"_s << u"joinphrase"_s << u"length"_s << u"media"_s << u"name"_s << u"position"_s << u"releases"_s << u"sort-name"_s << u"status"_s << u"title"_s << u"tracks"_s << u"recording"_s;
  const QByteArray release = R"({"id": "r1", "title": "Album", "status": "Official", "date": "2001-02-03", "artist-credit": [{"name": "Artist", "joinphrase": " & ", "artist": {"id": "a1", "name": "Artist", "sort-name": "Artist, The"}}], "media": [{"position": 1, "discs": [{"id": "disc"}], "tracks": [{"id": "t1", "position": 1, "title": "Title", "length": 200000, "artist-credit": [{"name": "Artist", "artist": {"id": "a1", "name": "Artist", "sort-name": "Artist"}}]}]}]})";

  const int iterations = ChangedReplyIterations();
  for (int seed = 0; seed < iterations; ++seed) {
    SCOPED_TRACE(QStringLiteral("seed %1").arg(seed).toStdString());
    SharedPtr<ChangingNetworkAccessManager> network = make_shared<ChangingNetworkAccessManager>(static_cast<quint32>(seed), keys);
    network->AddJsonReply(u"/recording/"_s, R"({"id": "rec", "title": "Title", "length": 200000, "artist-credit": [{"name": "Artist", "artist": {"id": "a1", "name": "Artist", "sort-name": "Artist"}}], "releases": [)" + release + "]}");
    network->AddJsonReply(u"/discid/"_s, R"({"id": "disc", "releases": [)" + release + "]}");
    MusicBrainzClient client(network);
    DontThrottle(&client);
    int finished = 0;
    QObject::connect(&client, &MusicBrainzClient::MbIdFinished, &client, [&finished]() { ++finished; });
    QObject::connect(&client, &MusicBrainzClient::DiscIdFinished, &client, [&finished]() { ++finished; });
    client.StartMbIdRequest(1, QStringList() << u"mbid1"_s << u"mbid2"_s);
    client.StartDiscIdRequest(u"disc"_s);
    EXPECT_TRUE(ProcessEventsUntil([&client, &finished]() {
      // The client starts its timer with a delay of its own for each request, and a longer one when MusicBrainz is busy.
      const QList<QTimer*> timers = client.findChildren<QTimer*>(Qt::FindDirectChildrenOnly);
      for (QTimer *timer : timers) {
        if (timer->isActive() && timer->interval() > 0) timer->setInterval(0);
      }
      return finished == 2;
    }));
    EXPECT_LE(network->requests(), ChangingNetworkAccessManager::kMaxRequests);
  }

}

#endif  // HAVE_TAGFETCHER

TEST_F(ChangedRepliesTest, RadioBrowserService) {

  const QStringList keys = QStringList() << u"codec"_s << u"country"_s << u"countrycode"_s << u"favicon"_s << u"language"_s << u"name"_s << u"stationcount"_s << u"tags"_s << u"url"_s << u"url_resolved"_s << u"votes"_s << u"stationuuid"_s << u"bitrate"_s;

  const int iterations = ChangedReplyIterations();
  for (int seed = 0; seed < iterations; ++seed) {
    SCOPED_TRACE(QStringLiteral("seed %1").arg(seed).toStdString());
    SharedPtr<TaskManager> task_manager = make_shared<TaskManager>();
    SharedPtr<ChangingNetworkAccessManager> network = make_shared<ChangingNetworkAccessManager>(static_cast<quint32>(seed), keys);
    network->AddJsonReply(u"/json/stats"_s, R"({"supported_version": 1, "software_version": "0.7", "status": "OK", "stations": 10, "stations_broken": 0, "tags": 5, "clicks_last_hour": 1, "clicks_last_day": 1, "languages": 1, "countries": 1})");
    network->AddJsonReply(u"/json/stations/search"_s, R"([{"stationuuid": "1", "name": "Station", "url": "https://127.0.0.1/stream", "url_resolved": "https://127.0.0.1/stream.mp3", "favicon": "https://127.0.0.1/icon.png", "tags": "rock,pop", "country": "Germany", "countrycode": "DE", "language": "german", "votes": 10, "codec": "MP3", "bitrate": 128}])");
    network->AddJsonReply(u"/json/countries"_s, R"([{"name": "Germany", "iso_3166_1": "DE", "stationcount": 10}])");
    RadioBrowserService service(task_manager, network);
    bool finished = false;
    QObject::connect(&service, &RadioBrowserService::SearchFinished, &service, [&finished]() { finished = true; });
    QObject::connect(&service, &RadioBrowserService::SearchError, &service, [&finished]() { finished = true; });
    service.Search(u"query"_s);
    EXPECT_TRUE(ProcessEventsUntil([&finished]() { return finished; }));
    EXPECT_LE(network->requests(), ChangingNetworkAccessManager::kMaxRequests);
  }

}

TEST_F(ChangedRepliesTest, SomaFMService) {

  RunRadioService<SomaFMService>([](ChangingNetworkAccessManager *network) {
                                   network->AddTextReply(u".pls"_s, QStringList() << u"[playlist]\n"_s << u"File1=https://127.0.0.1/stream\n"_s << u"Title1=Channel\n"_s << u"Length1=-1\n"_s << u"NumberOfEntries=99999999\n"_s << u"File99999999999999999999=https://127.0.0.1/x\n"_s << u"File-1=file:///etc/passwd\n"_s << u"File0=\n"_s << u"Version=2\n"_s << u"="_s << u"\n"_s);
                                   network->AddJsonReply(u"somafm.com"_s, R"({"channels": [{"id": "groovesalad", "title": "Groove Salad", "image": "https://127.0.0.1/image.png", "playlists": [{"url": "https://somafm.com/groovesalad.pls", "format": "mp3", "quality": "highest"}, {"url": "https://somafm.com/groovesalad130.pls", "format": "aac", "quality": "high"}]}]})");
                                 },
                                 QStringList() << u"channels"_s << u"format"_s << u"image"_s << u"playlists"_s << u"quality"_s << u"title"_s << u"url"_s);

}

namespace {

// Answers the SomaFM channels request with many channels, and the playlist requests with a playlist, and counts the requests.
class ManyChannelsNetworkAccessManager : public NetworkAccessManager {
 public:
  int requests = 0;

 protected:
  QNetworkReply *createRequest(const Operation operation, const QNetworkRequest &network_request, QIODevice *outgoing_data) override {
    Q_UNUSED(outgoing_data)
    ++requests;
    if (network_request.url().path().endsWith(u".pls"_s)) {
      return new ChangedReply(network_request, operation, 200, QNetworkReply::NoError, "[playlist]\nFile1=https://127.0.0.1/stream\nNumberOfEntries=1\n", this);
    }
    QJsonArray channels;
    for (int i = 0; i < 1000; ++i) {
      QJsonArray playlists;
      // Each channel has its own playlist, and one which is the same for all channels.
      playlists << QJsonObject{ { u"url"_s, QStringLiteral("https://127.0.0.1/channel%1.pls").arg(i) }, { u"format"_s, u"mp3"_s }, { u"quality"_s, u"highest"_s } };
      playlists << QJsonObject{ { u"url"_s, u"https://127.0.0.1/same.pls"_s }, { u"format"_s, u"aac"_s }, { u"quality"_s, u"highest"_s } };
      channels << QJsonObject{ { u"title"_s, QStringLiteral("Channel %1").arg(i) }, { u"image"_s, u"https://127.0.0.1/image.png"_s }, { u"playlists"_s, playlists } };
    }
    return new ChangedReply(network_request, operation, 200, QNetworkReply::NoError, QJsonDocument(QJsonObject{ { u"channels"_s, channels } }).toJson(QJsonDocument::Compact), this);
  }
};

}  // namespace

// Regression test: the playlist of each channel in the reply was requested at once.
TEST_F(ChangedRepliesTest, SomaFMServiceRequestsLimitedNumberOfPlaylists) {

  SharedPtr<TaskManager> task_manager = make_shared<TaskManager>();
  SharedPtr<ManyChannelsNetworkAccessManager> network = make_shared<ManyChannelsNetworkAccessManager>();
  SomaFMService service(task_manager, network);
  RadioChannelList channels;
  bool finished = false;
  QObject::connect(&service, &RadioService::NewChannels, &service, [&channels, &finished](const RadioChannelList &new_channels) {
    channels = new_channels;
    finished = true;
  });
  service.GetChannels();
  ASSERT_TRUE(ProcessEventsUntil([&finished]() { return finished; }));

  EXPECT_LE(network->requests, 201);
  EXPECT_GE(channels.count(), 100);
  EXPECT_LE(channels.count(), 200);

}

TEST_F(ChangedRepliesTest, RadioParadiseService) {

  RunRadioService<RadioParadiseService>([](ChangingNetworkAccessManager *network) {
                                          network->AddJsonReply(u"radioparadise"_s, R"({"channels": [{"chan_name": "Main Mix", "streams": [{"label": "FLAC", "url": "https://127.0.0.1/flac"}, {"label": "MP3", "url": "https://127.0.0.1/mp3"}]}]})");
                                        },
                                        QStringList() << u"chan_name"_s << u"channels"_s << u"label"_s << u"streams"_s << u"url"_s);

}

namespace {

// Settings of a scrobbler which is logged in and sends the scrobbles without a delay.
void SetChangedScrobblerSession() {

  Settings s;
  s.remove(QLatin1String(ScrobblerSettings::kSettingsGroup));
  s.beginGroup(ScrobblerSettings::kSettingsGroup);
  s.setValue(ScrobblerSettings::kEnabled, true);
  s.setValue(ScrobblerSettings::kOffline, false);
  s.setValue(ScrobblerSettings::kSubmit, 0);
  s.endGroup();

  s.remove(QLatin1String(LastFMScrobbler::kSettingsGroup));
  s.beginGroup(LastFMScrobbler::kSettingsGroup);
  s.setValue(ScrobblerSettings::kEnabled, true);
  s.setValue(LastFMSettings::kUseCustomApiCredentials, true);
  s.setValue(LastFMSettings::kClientId, u"api_key"_s);
  s.setValue(LastFMSettings::kClientSecret, u"api_secret"_s);
  s.setValue("username", u"user"_s);
  s.setValue("session_key", u"session_key"_s);
  s.endGroup();

  s.remove(QLatin1String(ListenBrainzScrobbler::kSettingsGroup));
  s.beginGroup(ListenBrainzScrobbler::kSettingsGroup);
  s.setValue(ScrobblerSettings::kEnabled, true);
  s.setValue(ScrobblerSettings::kUserToken, u"user_token"_s);
  s.setValue(ListenBrainzSettings::kUseCustomApiCredentials, true);
  s.setValue(ListenBrainzSettings::kClientId, u"client_id"_s);
  s.setValue(ListenBrainzSettings::kClientSecret, u"client_secret"_s);
  s.setValue("token_type", u"Bearer"_s);
  s.setValue("access_token", u"access_token"_s);
  s.setValue("expires_in", 3600);
  s.setValue("login_time", QDateTime::currentSecsSinceEpoch());
  s.endGroup();

}

Song MakeScrobbleSong() {

  Song song(Song::Source::LocalFile);
  song.Init(u"Title"_s, u"Artist"_s, u"Album"_s, 180000000000LL);
  song.set_url(QUrl(u"file:///music/title.mp3"_s));
  return song;

}

}  // namespace

TEST_F(ChangedRepliesTest, LastFMScrobbler) {

  const QByteArray scrobble = R"({"artist": {"#text": "Artist"}, "album": {"#text": "Album"}, "albumArtist": {"#text": ""}, "track": {"#text": "Title"}, "timestamp": "1", "ignoredMessage": {"code": "0", "#text": ""}})";
  const QStringList keys = QStringList() << u"scrobbles"_s << u"scrobble"_s << u"@attr"_s << u"accepted"_s << u"ignored"_s << u"artist"_s << u"album"_s << u"albumArtist"_s << u"track"_s << u"timestamp"_s << u"ignoredMessage"_s << u"#text"_s << u"code"_s << u"nowplaying"_s << u"error"_s << u"message"_s << u"lfm"_s << u"status"_s;

  const int iterations = ChangedReplyIterations();
  for (int seed = 0; seed < iterations; ++seed) {
    SCOPED_TRACE(QStringLiteral("seed %1").arg(seed).toStdString());
    // An error in a changed reply can clear the session.
    SetChangedScrobblerSession();
    SharedPtr<ChangingNetworkAccessManager> network = make_shared<ChangingNetworkAccessManager>(static_cast<quint32>(seed), keys);
    // All requests have the same URL, the scrobble is one object or an array.
    network->AddJsonReply(u"audioscrobbler"_s, R"({"nowplaying": {}, "lfm": {"status": "ok"}, "scrobbles": {"@attr": {"accepted": 1, "ignored": 0}, "scrobble": )" + (seed % 2 == 0 ? scrobble : QByteArray("[" + scrobble + "," + scrobble + "]")) + "}}");
    LastFMScrobbler scrobbler(make_shared<ScrobblerSettingsService>(), network);
    ASSERT_TRUE(scrobbler.authenticated());
    const Song song = MakeScrobbleSong();
    scrobbler.UpdateNowPlaying(song);
    scrobbler.Scrobble(song);
    scrobbler.Love();
    EXPECT_TRUE(ProcessEventsUntil([network, &scrobbler]() { return network->requests() >= 3 && !scrobbler.submitted() && network->findChildren<QNetworkReply*>().isEmpty(); }));
    EXPECT_LE(network->requests(), ChangingNetworkAccessManager::kMaxRequests);
  }

}

TEST_F(ChangedRepliesTest, ListenBrainzScrobbler) {

  const int iterations = ChangedReplyIterations();
  for (int seed = 0; seed < iterations; ++seed) {
    SCOPED_TRACE(QStringLiteral("seed %1").arg(seed).toStdString());
    // An error in a changed reply can clear the session.
    SetChangedScrobblerSession();
    SharedPtr<ChangingNetworkAccessManager> network = make_shared<ChangingNetworkAccessManager>(static_cast<quint32>(seed), QStringList() << u"status"_s << u"code"_s << u"error"_s << u"error_description"_s);
    network->AddJsonReply(u"submit-listens"_s, R"({"status": "ok"})");
    ListenBrainzScrobbler scrobbler(make_shared<ScrobblerSettingsService>(), network);
    ASSERT_TRUE(scrobbler.authenticated());
    // The scrobbles and loves are rate limited, their replies are parsed by the same function.
    scrobbler.UpdateNowPlaying(MakeScrobbleSong());
    EXPECT_TRUE(ProcessEventsUntil([network]() { return network->requests() >= 1 && network->findChildren<QNetworkReply*>().isEmpty(); }));
  }

}
