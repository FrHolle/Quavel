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
#include <vector>

#include "gtest_include.h"

#include <QObject>
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QList>
#include <QUrl>
#include <QEvent>
#include <QCoreApplication>

#include "replyforger.h"

#include "includes/shared_ptr.h"
#include "core/logging.h"
#include "core/settings.h"
#include "core/taskmanager.h"
#include "core/memorydatabase.h"
#include "core/urlhandlers.h"
#include "credentialsmanager/credentialsmanager.h"
#include "covermanager/albumcoverloader.h"

#ifdef HAVE_SUBSONIC
#  include "constants/subsonicsettings.h"
#  include "subsonic/subsonicservice.h"
#  include "subsonic/subsonicurlhandler.h"
#  include "subsonic/subsonicrequest.h"
#endif
#ifdef HAVE_PLEX
#  include "constants/plexsettings.h"
#  include "plex/plexservice.h"
#  include "plex/plexurlhandler.h"
#  include "plex/plexrequest.h"
#endif
#ifdef HAVE_JELLYFIN
#  include "constants/jellyfinsettings.h"
#  include "jellyfin/jellyfinservice.h"
#  include "jellyfin/jellyfinrequest.h"
#endif
#ifdef HAVE_TIDAL
#  include "constants/tidalsettings.h"
#  include "tidal/tidalservice.h"
#  include "tidal/tidalurlhandler.h"
#  include "tidal/tidalrequest.h"
#  include "tidal/tidalstreamurlrequest.h"
#endif
#ifdef HAVE_QOBUZ
#  include "constants/qobuzsettings.h"
#  include "qobuz/qobuzservice.h"
#  include "qobuz/qobuzurlhandler.h"
#  include "qobuz/qobuzrequest.h"
#  include "qobuz/qobuzstreamurlrequest.h"
#endif
#ifdef HAVE_SPOTIFY
#  include "constants/spotifysettings.h"
#  include "spotify/spotifyservice.h"
#  include "spotify/spotifyrequest.h"
#endif

using std::make_shared;
using namespace Qt::Literals::StringLiterals;

namespace {

// The many errors of the forged replies are not logged.
class ForgedStreamingRepliesTest : public ::testing::Test {
 protected:
  void SetUp() override {
    logging::SetLevels(u"*:0"_s);
    // Settings without an organization name always have an access error.
    organization_name_ = QCoreApplication::organizationName();
    QCoreApplication::setOrganizationName(u"Strawberry"_s);
    task_manager_ = make_shared<TaskManager>();
    database_ = make_shared<MemoryDatabase>(task_manager_);
  }

  void TearDown() override {
    database_.reset();
    task_manager_.reset();
    QCoreApplication::setOrganizationName(organization_name_);
    logging::SetLevels(u"*:4"_s);
  }

  // Keeps the objects of one run, they are deleted in the reverse order.
  class Objects {
   public:
    ~Objects() {
      while (!objects_.empty()) objects_.pop_back();
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    template<typename T>
    T *Add(T *object) {
      objects_.push_back(std::shared_ptr<T>(object));
      return object;
    }
    template<typename T>
    SharedPtr<T> Add(SharedPtr<T> object) {
      objects_.push_back(object);
      return object;
    }

   private:
    std::vector<std::shared_ptr<void>> objects_;
  };

  // Runs a request with forged replies for each seed, start() creates the objects and starts the request, it has to finish without crashing.
  void Run(const QStringList &keys, const std::function<void(ForgingNetworkAccessManager*)> &add_replies, const std::function<void(SharedPtr<NetworkAccessManager>, Objects*, bool*)> &start) {

    // The services are run for each type of request, so fewer are enough.
    const int iterations = ForgedReplyIterations(40);
    for (int seed = 0; seed < iterations; ++seed) {
      SCOPED_TRACE(QStringLiteral("seed %1").arg(seed).toStdString());
      SharedPtr<ForgingNetworkAccessManager> network = make_shared<ForgingNetworkAccessManager>(static_cast<quint32>(seed), keys);
      add_replies(&*network);
      bool finished = false;
      {
        Objects objects;
        start(network, &objects, &finished);
        EXPECT_TRUE(ProcessEventsUntil([&finished]() { return finished; }, 30000));
        EXPECT_LE(network->requests(), ForgingNetworkAccessManager::kMaxRequests);
      }
    }

  }

  QString organization_name_;
  SharedPtr<TaskManager> task_manager_;
  SharedPtr<MemoryDatabase> database_;
};

// Images, the covers are downloaded and saved too.
QStringList ImageTokens() {

  return QStringList() << QString::fromLatin1("\x89PNG\r\n\x1a\n") << u"GIF89a"_s << QString::fromLatin1("\xff\xd8\xff\xe0") << u"RIFF\x10\x00\x00\x00WEBPVP8 "_s << u"<svg xmlns=\"http://www.w3.org/2000/svg\"/>"_s << u"IHDR"_s << u"IEND"_s << u"\x00\x00\x00\x0d"_s;

}

}  // namespace

#ifdef HAVE_SUBSONIC

TEST_F(ForgedStreamingRepliesTest, SubsonicRequest) {

  {
    Settings s;
    s.beginGroup(CredentialsManager::kSettingsGroup);
    s.setValue(CredentialsManager::kBackend, CredentialsManager::BackendToString(CredentialsManager::BackendType::Settings));
    s.endGroup();
    s.beginGroup(SubsonicSettings::kSettingsGroup);
    s.setValue(SubsonicSettings::kEnabled, true);
    s.setValue(SubsonicSettings::kUrl, QUrl(u"https://127.0.0.1:4533"_s));
    s.setValue(SubsonicSettings::kUsername, u"user"_s);
    s.endGroup();
  }

  const QByteArray song = R"({"id": "s1", "parent": "al1", "title": "Title", "album": "Album", "artist": "Artist", "track": 1, "discNumber": 1, "year": 2001, "genre": "Rock", "coverArt": "al-1", "size": 1000, "contentType": "audio/mpeg", "suffix": "mp3", "duration": 200, "bitRate": 320, "path": "a/b.mp3", "created": "2020-01-01T00:00:00.000Z", "albumId": "al1", "artistId": "ar1", "type": "music", "musicBrainzId": "mb1"})";
  Run(QStringList() << u"album"_s << u"albumId"_s << u"albumList"_s << u"albumList2"_s << u"artist"_s << u"artistId"_s << u"bitRate"_s << u"contentType"_s << u"coverArt"_s << u"created"_s << u"discNumber"_s << u"duration"_s << u"genre"_s << u"id"_s << u"musicBrainzId"_s << u"name"_s << u"size"_s << u"song"_s << u"suffix"_s << u"title"_s << u"track"_s << u"type"_s << u"year"_s << u"subsonic-response"_s << u"status"_s << u"error"_s << u"code"_s << u"message"_s,
      [song](ForgingNetworkAccessManager *network) {
        network->AddTextReply(u"getCoverArt"_s, ImageTokens());
        network->AddJsonReply(u"getAlbumList2"_s, R"({"subsonic-response": {"status": "ok", "version": "1.16.1", "albumList2": {"album": [{"id": "al1", "name": "Album", "artist": "Artist", "artistId": "ar1", "coverArt": "al-1", "songCount": 1, "duration": 200, "year": 2001}, {"id": "al2", "name": "Album 2", "artist": "Artist"}]}}})");
        network->AddJsonReply(u"getAlbum"_s, R"({"subsonic-response": {"status": "ok", "version": "1.16.1", "album": {"id": "al1", "name": "Album", "artist": "Artist", "artistId": "ar1", "coverArt": "al-1", "song": [)" + song + "," + song + "]}}}");
      },
      [this](SharedPtr<NetworkAccessManager> network, Objects *objects, bool *finished) {
        SubsonicService *service = objects->Add(new SubsonicService(task_manager_, database_, network, make_shared<CredentialsManager>(), make_shared<UrlHandlers>(), make_shared<AlbumCoverLoader>(nullptr)));
        SubsonicUrlHandler *url_handler = objects->Add(new SubsonicUrlHandler(service));
        SubsonicRequest *request = objects->Add(new SubsonicRequest(service, url_handler, network));
        DontThrottle(request);
        QObject::connect(request, &SubsonicRequest::Results, request, [finished]() { *finished = true; });
        request->GetAlbums();
      });

}

#endif  // HAVE_SUBSONIC

#ifdef HAVE_PLEX

TEST_F(ForgedStreamingRepliesTest, PlexRequest) {

  {
    Settings s;
    s.remove(QLatin1String(PlexSettings::kSettingsGroup));
    s.beginGroup(QLatin1String(PlexSettings::kSettingsGroup));
    s.setValue(QLatin1String(PlexSettings::kServerUrl), QUrl(u"https://127.0.0.1:32400"_s));
    s.setValue(QLatin1String(PlexSettings::kServerToken), QByteArray("server-token").toBase64());
    s.setValue(QLatin1String(PlexSettings::kToken), QByteArray("token").toBase64());
    s.endGroup();
  }

  const QByteArray track = R"({"ratingKey": "5", "parentRatingKey": "4", "grandparentRatingKey": "3", "title": "Title", "parentTitle": "Album", "grandparentTitle": "Artist", "originalTitle": "Artist", "index": 1, "parentIndex": 1, "parentYear": 2001, "year": 2001, "duration": 200000, "addedAt": 1600000000, "updatedAt": 1600000001, "parentThumb": "/library/metadata/4/thumb/1600000000", "thumb": "/library/metadata/5/thumb/1", "Media": [{"bitrate": 320, "container": "flac", "Part": [{"key": "/library/parts/1/file.flac", "size": 1000, "container": "flac"}]}]})";
  Run(QStringList() << u"addedAt"_s << u"artist"_s << u"bitrate"_s << u"container"_s << u"Directory"_s << u"duration"_s << u"grandparentRatingKey"_s << u"grandparentTitle"_s << u"index"_s << u"key"_s << u"Media"_s << u"Metadata"_s << u"originalTitle"_s << u"parentIndex"_s << u"parentRatingKey"_s << u"parentThumb"_s << u"parentTitle"_s << u"parentYear"_s << u"Part"_s << u"ratingKey"_s << u"size"_s << u"thumb"_s << u"title"_s << u"totalSize"_s << u"type"_s << u"updatedAt"_s << u"year"_s << u"MediaContainer"_s << u"errors"_s,
      [track](ForgingNetworkAccessManager *network) {
        network->AddTextReply(u"/thumb/"_s, ImageTokens());
        network->AddJsonReply(u"/all"_s, R"({"MediaContainer": {"size": 2, "totalSize": 2, "offset": 0, "Metadata": [)" + track + "," + track + "]}}");
        network->AddJsonReply(u"/library/sections"_s, R"({"MediaContainer": {"size": 1, "Directory": [{"key": "1", "type": "artist", "title": "Music"}, {"key": "2", "type": "movie", "title": "Movies"}]}})");
      },
      [this](SharedPtr<NetworkAccessManager> network, Objects *objects, bool *finished) {
        PlexService *service = objects->Add(new PlexService(task_manager_, database_, network, make_shared<UrlHandlers>(), make_shared<AlbumCoverLoader>(nullptr)));
        PlexUrlHandler *url_handler = objects->Add(new PlexUrlHandler(service));
        PlexRequest *request = objects->Add(new PlexRequest(service, network, url_handler));
        DontThrottle(request);
        QObject::connect(request, &PlexRequest::Results, request, [finished]() { *finished = true; });
        request->GetLibrarySections();
      });

}

#endif  // HAVE_PLEX

#ifdef HAVE_JELLYFIN

TEST_F(ForgedStreamingRepliesTest, JellyfinRequest) {

  {
    Settings s;
    s.beginGroup(CredentialsManager::kSettingsGroup);
    s.setValue(CredentialsManager::kBackend, CredentialsManager::BackendToString(CredentialsManager::BackendType::Settings));
    s.endGroup();
    s.beginGroup(JellyfinSettings::kSettingsGroup);
    s.setValue(JellyfinSettings::kUrl, QUrl(u"https://127.0.0.1:8096"_s));
    s.setValue(JellyfinSettings::kUsername, u"user"_s);
    s.endGroup();
  }

  const QByteArray artist = R"({"Id": "ar1", "Name": "Artist", "Type": "MusicArtist"})";
  const QByteArray album = R"({"Id": "al1", "Name": "Album", "Type": "MusicAlbum", "AlbumArtist": "Artist", "ProductionYear": 2001, "ImageTags": {"Primary": "tag1"}})";
  const QByteArray song = R"({"Id": "s1", "Name": "Title", "Type": "Audio", "Album": "Album", "AlbumId": "al1", "AlbumArtist": "Artist", "AlbumArtistId": "ar1", "AlbumPrimaryImageTag": "tag1", "Artists": ["Artist"], "ArtistItems": [{"Name": "Artist", "Id": "ar1"}], "ArtistIds": ["ar1"], "IndexNumber": 1, "ParentIndexNumber": 1, "ProductionYear": 2001, "RunTimeTicks": 2000000000, "Container": "flac", "Genres": ["Rock"], "ImageTags": {"Primary": "tag2"}, "MediaStreams": [{"Type": "Audio", "BitRate": 320000, "SampleRate": 44100, "BitDepth": 16, "Codec": "flac"}], "BitRate": 320000})";
  const QList<JellyfinBaseRequest::Type> types = QList<JellyfinBaseRequest::Type>() << JellyfinBaseRequest::Type::FavouriteArtists << JellyfinBaseRequest::Type::FavouriteAlbums << JellyfinBaseRequest::Type::FavouriteSongs << JellyfinBaseRequest::Type::SearchArtists << JellyfinBaseRequest::Type::SearchAlbums << JellyfinBaseRequest::Type::SearchSongs;
  for (const JellyfinBaseRequest::Type type : types) {
    SCOPED_TRACE(QStringLiteral("type %1").arg(static_cast<int>(type)).toStdString());
    Run(QStringList() << u"Album"_s << u"AlbumArtist"_s << u"AlbumArtistId"_s << u"AlbumId"_s << u"AlbumPrimaryImageTag"_s << u"ArtistIds"_s << u"ArtistItems"_s << u"Artists"_s << u"BitRate"_s << u"Container"_s << u"Genres"_s << u"Id"_s << u"ImageTags"_s << u"IndexNumber"_s << u"Items"_s << u"MediaStreams"_s << u"Name"_s << u"ParentIndexNumber"_s << u"Primary"_s << u"ProductionYear"_s << u"RunTimeTicks"_s << u"TotalRecordCount"_s << u"Type"_s << u"StartIndex"_s,
        [artist, album, song](ForgingNetworkAccessManager *network) {
          network->AddTextReply(u"/Images/"_s, ImageTokens());
          network->AddJsonReply(u"/Items"_s, R"({"Items": [)" + artist + "," + album + "," + song + "," + song + R"(], "TotalRecordCount": 4, "StartIndex": 0})");
        },
        [this, type](SharedPtr<NetworkAccessManager> network, Objects *objects, bool *finished) {
          JellyfinService *service = objects->Add(new JellyfinService(task_manager_, database_, network, make_shared<CredentialsManager>(), make_shared<UrlHandlers>(), make_shared<AlbumCoverLoader>(nullptr)));
          JellyfinRequest *request = objects->Add(new JellyfinRequest(service, network, type, nullptr));
          DontThrottle(request);
          QObject::connect(request, &JellyfinRequest::Results, request, [finished]() { *finished = true; });
          if (type == JellyfinBaseRequest::Type::SearchArtists || type == JellyfinBaseRequest::Type::SearchAlbums || type == JellyfinBaseRequest::Type::SearchSongs) {
            request->Search(1, u"search"_s);
          }
          else {
            request->Process();
          }
        });
  }

}

#endif  // HAVE_JELLYFIN

#ifdef HAVE_TIDAL

namespace {

void SetForgedTidalSession() {

  Settings s;
  s.remove(QLatin1String(TidalSettings::kSettingsGroup));
  s.beginGroup(QLatin1String(TidalSettings::kSettingsGroup));
  s.setValue(QLatin1String(TidalSettings::kUseCustomClientId), true);
  s.setValue(QLatin1String(TidalSettings::kClientId), u"client_id"_s);
  s.setValue(u"token_type"_s, u"Bearer"_s);
  s.setValue(u"access_token"_s, u"token"_s);
  s.setValue(u"user_id"_s, 1);
  s.endGroup();

}

const QStringList kTidalKeys = QStringList() << u"album"_s << u"allowStreaming"_s << u"artist"_s << u"artists"_s << u"audioModes"_s << u"audioQuality"_s << u"copyright"_s << u"cover"_s << u"duration"_s << u"explicit"_s << u"genre"_s << u"id"_s << u"item"_s << u"items"_s << u"limit"_s << u"mediaMetadata"_s << u"name"_s << u"offset"_s << u"streamReady"_s << u"tags"_s << u"title"_s << u"totalNumberOfItems"_s << u"trackNumber"_s << u"type"_s << u"url"_s << u"volumeNumber"_s << u"status"_s << u"userMessage"_s << u"subStatus"_s;

}  // namespace

TEST_F(ForgedStreamingRepliesTest, TidalRequest) {

  SetForgedTidalSession();

  const QByteArray artist = R"({"id": 1, "name": "Artist", "type": "MAIN"})";
  const QByteArray album = R"({"id": 2, "title": "Album", "type": "ALBUM", "cover": "aaaa-bbbb-cccc", "explicit": false, "audioQuality": "LOSSLESS", "artist": )" + artist + R"(, "artists": [)" + artist + "]}";
  const QByteArray track = R"({"id": 3, "title": "Title", "duration": 200, "trackNumber": 1, "volumeNumber": 1, "streamReady": true, "allowStreaming": true, "audioQuality": "LOSSLESS", "copyright": "c", "url": "http://www.tidal.com/track/3", "artist": )" + artist + R"(, "artists": [)" + artist + R"(], "album": {"id": 2, "title": "Album", "cover": "aaaa-bbbb-cccc"}, "mediaMetadata": {"tags": ["LOSSLESS", "HIRES_LOSSLESS"]}, "audioModes": ["STEREO"]})";
  const auto page = [](const QByteArray &item) -> QByteArray { return R"({"limit": 100, "offset": 0, "totalNumberOfItems": 2, "items": [)" + item + R"(, {"item": )" + item + "}]}"; };

  const QList<TidalBaseRequest::Type> types = QList<TidalBaseRequest::Type>() << TidalBaseRequest::Type::FavouriteArtists << TidalBaseRequest::Type::FavouriteAlbums << TidalBaseRequest::Type::FavouriteSongs << TidalBaseRequest::Type::SearchArtists << TidalBaseRequest::Type::SearchAlbums << TidalBaseRequest::Type::SearchSongs;
  for (const TidalBaseRequest::Type type : types) {
    SCOPED_TRACE(QStringLiteral("type %1").arg(static_cast<int>(type)).toStdString());
    Run(kTidalKeys,
        [page, artist, album, track](ForgingNetworkAccessManager *network) {
          network->AddTextReply(u"/images/"_s, ImageTokens());
          network->AddJsonReply(u"/tracks"_s, page(track));
          network->AddJsonReply(u"/albums"_s, page(album));
          network->AddJsonReply(u"/artists"_s, page(artist));
        },
        [this, type](SharedPtr<NetworkAccessManager> network, Objects *objects, bool *finished) {
          TidalService *service = objects->Add(new TidalService(task_manager_, database_, network, make_shared<UrlHandlers>(), nullptr));
          TidalUrlHandler *url_handler = objects->Add(new TidalUrlHandler(task_manager_, service));
          TidalRequest *request = objects->Add(new TidalRequest(service, url_handler, network, type, nullptr));
          DontThrottle(request);
          QObject::connect(request, &TidalRequest::Results, request, [finished]() { *finished = true; });
          if (type == TidalBaseRequest::Type::SearchArtists || type == TidalBaseRequest::Type::SearchAlbums || type == TidalBaseRequest::Type::SearchSongs) {
            request->Search(1, u"search"_s);
          }
          request->Process();
        });
  }

}

TEST_F(ForgedStreamingRepliesTest, TidalStreamURLRequest) {

  SetForgedTidalSession();

  Run(kTidalKeys + (QStringList() << u"assetpresentation"_s << u"audioquality"_s << u"bitDepth"_s << u"codec"_s << u"codecs"_s << u"encryptionKey"_s << u"encryptionType"_s << u"manifest"_s << u"mimeType"_s << u"sampleRate"_s << u"securityToken"_s << u"securityType"_s << u"soundQuality"_s << u"trackId"_s << u"urls"_s << u"urlusagemode"_s),
      [](ForgingNetworkAccessManager *network) {
        network->AddJsonReply(u"playbackinfo"_s, R"({"trackId": 3, "assetPresentation": "FULL", "audioMode": "STEREO", "audioQuality": "LOSSLESS", "manifestMimeType": "application/vnd.tidal.bts", "manifest": "eyJtaW1lVHlwZSI6ImF1ZGlvL2ZsYWMiLCJjb2RlY3MiOiJmbGFjIiwiZW5jcnlwdGlvblR5cGUiOiJOT05FIiwidXJscyI6WyJodHRwczovLzEyNy4wLjAuMS90cmFjay5mbGFjIl19", "bitDepth": 16, "sampleRate": 44100})");
      },
      [this](SharedPtr<NetworkAccessManager> network, Objects *objects, bool *finished) {
        TidalService *service = objects->Add(new TidalService(task_manager_, database_, network, make_shared<UrlHandlers>(), nullptr));
        TidalStreamURLRequest *request = objects->Add(new TidalStreamURLRequest(service, network, QUrl(u"tidal:track:3"_s), 1));
        DontThrottle(request);
        QObject::connect(request, &TidalStreamURLRequest::StreamURLSuccess, request, [finished]() { *finished = true; });
        QObject::connect(request, &TidalStreamURLRequest::StreamURLFailure, request, [finished]() { *finished = true; });
        request->Process();
      });

}

#endif  // HAVE_TIDAL

#ifdef HAVE_QOBUZ

namespace {

void SetForgedQobuzSession() {

  Settings s;
  s.remove(QLatin1String(QobuzSettings::kSettingsGroup));
  s.beginGroup(QLatin1String(QobuzSettings::kSettingsGroup));
  s.setValue(QLatin1String(QobuzSettings::kAppId), u"app_id"_s);
  s.setValue(QLatin1String(QobuzSettings::kAppSecret), u"app_secret"_s);
  s.setValue(QLatin1String(QobuzSettings::kUserAuthToken), u"token"_s);
  s.endGroup();

}

const QStringList kQobuzKeys = QStringList() << u"album"_s << u"album_id"_s << u"albums"_s << u"artist"_s << u"artist_id"_s << u"artists"_s << u"composer"_s << u"copyright"_s << u"duration"_s << u"genre"_s << u"id"_s << u"image"_s << u"item"_s << u"items"_s << u"large"_s << u"limit"_s << u"maximum_bit_depth"_s << u"maximum_sampling_rate"_s << u"media_number"_s << u"name"_s << u"offset"_s << u"performer"_s << u"released_at"_s << u"streamable"_s << u"title"_s << u"total"_s << u"track_number"_s << u"tracks"_s << u"type"_s << u"version"_s << u"status"_s << u"code"_s << u"message"_s;

}  // namespace

TEST_F(ForgedStreamingRepliesTest, QobuzRequest) {

  SetForgedQobuzSession();

  const QByteArray artist = R"({"id": 1, "name": "Artist"})";
  const QByteArray album = R"({"id": "al2", "title": "Album", "version": "Deluxe", "released_at": 978307200, "artist": )" + artist + R"(, "image": {"large": "https://127.0.0.1/cover.jpg"}, "genre": {"name": "Rock"}, "streamable": true, "maximum_bit_depth": 16, "maximum_sampling_rate": 44.1})";
  const QByteArray track = R"({"id": 3, "title": "Title", "version": "Remaster", "duration": 200, "track_number": 1, "media_number": 1, "streamable": true, "copyright": "c", "performer": )" + artist + R"(, "composer": {"id": 5, "name": "Composer"}, "album": )" + album + R"(, "maximum_bit_depth": 24, "maximum_sampling_rate": 96})";
  const auto page = [](const QByteArray &item) -> QByteArray { return R"({"limit": 100, "offset": 0, "total": 2, "items": [)" + item + "," + item + "]}"; };

  const QList<QobuzBaseRequest::Type> types = QList<QobuzBaseRequest::Type>() << QobuzBaseRequest::Type::FavouriteArtists << QobuzBaseRequest::Type::FavouriteAlbums << QobuzBaseRequest::Type::FavouriteSongs << QobuzBaseRequest::Type::SearchArtists << QobuzBaseRequest::Type::SearchAlbums << QobuzBaseRequest::Type::SearchSongs;
  for (const QobuzBaseRequest::Type type : types) {
    SCOPED_TRACE(QStringLiteral("type %1").arg(static_cast<int>(type)).toStdString());
    Run(kQobuzKeys,
        [page, artist, album, track](ForgingNetworkAccessManager *network) {
          network->AddTextReply(u"cover.jpg"_s, ImageTokens());
          network->AddJsonReply(u"artist/get"_s, R"({"id": 1, "name": "Artist", "albums": )" + page(album) + "}");
          network->AddJsonReply(u"album/get"_s, album.chopped(1) + R"(, "tracks": )" + page(track) + "}");
          network->AddJsonReply(u"/qobuz"_s, R"({"artists": )" + page(artist) + R"(, "albums": )" + page(album) + R"(, "tracks": )" + page(track) + "}");
          network->AddJsonReply(u"search"_s, R"({"artists": )" + page(artist) + R"(, "albums": )" + page(album) + R"(, "tracks": )" + page(track) + "}");
          network->AddJsonReply(u"favorite"_s, R"({"artists": )" + page(artist) + R"(, "albums": )" + page(album) + R"(, "tracks": )" + page(track) + "}");
        },
        [this, type](SharedPtr<NetworkAccessManager> network, Objects *objects, bool *finished) {
          QobuzService *service = objects->Add(new QobuzService(task_manager_, database_, network, make_shared<UrlHandlers>(), nullptr));
          QobuzUrlHandler *url_handler = objects->Add(new QobuzUrlHandler(task_manager_, service));
          QobuzRequest *request = objects->Add(new QobuzRequest(service, url_handler, network, type, nullptr));
          DontThrottle(request);
          QObject::connect(request, &QobuzRequest::Results, request, [finished]() { *finished = true; });
          if (type == QobuzBaseRequest::Type::SearchArtists || type == QobuzBaseRequest::Type::SearchAlbums || type == QobuzBaseRequest::Type::SearchSongs) {
            request->Search(1, u"search"_s);
          }
          request->Process();
        });
  }

}

TEST_F(ForgedStreamingRepliesTest, QobuzStreamURLRequest) {

  SetForgedQobuzSession();

  Run(kQobuzKeys + (QStringList() << u"bit_depth"_s << u"format_id"_s << u"mime_type"_s << u"sampling_rate"_s << u"track_id"_s << u"url"_s),
      [](ForgingNetworkAccessManager *network) {
        network->AddJsonReply(u"getFileUrl"_s, R"({"track_id": 3, "format_id": 27, "mime_type": "audio/flac", "sampling_rate": 44.1, "bit_depth": 16, "duration": 200, "url": "https://127.0.0.1/track.flac"})");
      },
      [this](SharedPtr<NetworkAccessManager> network, Objects *objects, bool *finished) {
        QobuzService *service = objects->Add(new QobuzService(task_manager_, database_, network, make_shared<UrlHandlers>(), nullptr));
        QobuzStreamURLRequest *request = objects->Add(new QobuzStreamURLRequest(service, network, QUrl(u"qobuz:track:3"_s), 1));
        DontThrottle(request);
        QObject::connect(request, &QobuzStreamURLRequest::StreamURLSuccess, request, [finished]() { *finished = true; });
        QObject::connect(request, &QobuzStreamURLRequest::StreamURLFailure, request, [finished]() { *finished = true; });
        request->Process();
      });

}

#endif  // HAVE_QOBUZ

#ifdef HAVE_SPOTIFY

TEST_F(ForgedStreamingRepliesTest, SpotifyRequest) {

  {
    Settings s;
    s.remove(QLatin1String(SpotifySettings::kSettingsGroup));
    s.beginGroup(QLatin1String(SpotifySettings::kSettingsGroup));
    s.setValue(QLatin1String(SpotifySettings::kUseCustomApiCredentials), true);
    s.setValue(QLatin1String(SpotifySettings::kClientId), u"client_id"_s);
    s.setValue(QLatin1String(SpotifySettings::kClientSecret), u"client_secret"_s);
    s.setValue(u"token_type"_s, u"Bearer"_s);
    s.setValue(u"access_token"_s, u"token"_s);
    s.endGroup();
  }

  const QByteArray artist = R"({"id": "a1", "name": "Artist", "type": "artist", "genres": ["rock", "pop"], "images": [{"url": "https://127.0.0.1/a.jpg", "width": 640, "height": 640}], "uri": "spotify:artist:a1"})";
  const QByteArray album = R"({"id": "al1", "name": "Album", "type": "album", "album_type": "album", "artists": [)" + artist + R"(], "images": [{"url": "https://127.0.0.1/al.jpg", "width": 640, "height": 640}, {"url": "https://127.0.0.1/al2.jpg", "width": 64, "height": 64}], "release_date": "2001-01-01", "total_tracks": 1, "uri": "spotify:album:al1"})";
  const QByteArray track = R"({"id": "t1", "name": "Title", "type": "track", "uri": "spotify:track:t1", "duration_ms": 200000, "track_number": 1, "disc_number": 1, "artists": [)" + artist + R"(], "album": )" + album + "}";
  const auto page = [](const QByteArray &items) -> QByteArray { return R"({"items": [)" + items + R"(], "total": 2, "limit": 50, "offset": 0, "next": null, "cursors": {"after": null}})"; };

  const QList<SpotifyBaseRequest::Type> types = QList<SpotifyBaseRequest::Type>() << SpotifyBaseRequest::Type::FavouriteArtists << SpotifyBaseRequest::Type::FavouriteAlbums << SpotifyBaseRequest::Type::FavouriteSongs << SpotifyBaseRequest::Type::SearchArtists << SpotifyBaseRequest::Type::SearchAlbums << SpotifyBaseRequest::Type::SearchSongs;
  for (const SpotifyBaseRequest::Type type : types) {
    SCOPED_TRACE(QStringLiteral("type %1").arg(static_cast<int>(type)).toStdString());
    Run(QStringList() << u"after"_s << u"album"_s << u"albums"_s << u"artist"_s << u"artists"_s << u"cursors"_s << u"disc_number"_s << u"duration_ms"_s << u"genres"_s << u"height"_s << u"id"_s << u"images"_s << u"item"_s << u"items"_s << u"limit"_s << u"name"_s << u"next"_s << u"offset"_s << u"total"_s << u"track"_s << u"track_number"_s << u"tracks"_s << u"type"_s << u"uri"_s << u"url"_s << u"width"_s << u"error"_s << u"status"_s << u"message"_s,
        [page, artist, album, track](ForgingNetworkAccessManager *network) {
          network->AddTextReply(u".jpg"_s, ImageTokens());
          network->AddJsonReply(u"me/following"_s, R"({"artists": )" + page(artist + "," + artist) + "}");
          network->AddJsonReply(u"me/albums"_s, page(R"({"album": )" + album + "}," + album));
          network->AddJsonReply(u"me/tracks"_s, page(R"({"track": )" + track + "}," + track));
          network->AddJsonReply(u"/tracks"_s, page(track + "," + track));
          network->AddJsonReply(u"/albums"_s, page(album + "," + album));
          network->AddJsonReply(u"search"_s, R"({"artists": )" + page(artist) + R"(, "albums": )" + page(album) + R"(, "tracks": )" + page(track) + "}");
          network->AddJsonReply(u"/artists"_s, R"({"artists": [)" + artist + "]}");
        },
        [this, type](SharedPtr<NetworkAccessManager> network, Objects *objects, bool *finished) {
          SpotifyService *service = objects->Add(new SpotifyService(task_manager_, database_, network, nullptr));
          SpotifyRequest *request = objects->Add(new SpotifyRequest(service, network, type, nullptr));
          DontThrottle(request);
          QObject::connect(request, &SpotifyRequest::Results, request, [finished]() { *finished = true; });
          if (type == SpotifyBaseRequest::Type::SearchArtists || type == SpotifyBaseRequest::Type::SearchAlbums || type == SpotifyBaseRequest::Type::SearchSongs) {
            request->Search(1, u"search"_s);
          }
          request->Process();
        });
  }

}

#endif  // HAVE_SPOTIFY
