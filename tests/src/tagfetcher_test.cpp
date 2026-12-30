/*
 * Strawberry Music Player
 * Copyright 2026, Jonas Kvinge <jonas@jkvinge.net>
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

#include <algorithm>
#include <cstring>
#include <functional>
#include <memory>

#include "gtest_include.h"

#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSignalSpy>
#include <QSortFilterProxyModel>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimer>
#include <QTreeWidget>
#include <QUndoStack>

#include "includes/shared_ptr.h"
#include "constants/acoustidsettings.h"
#include "core/networkaccessmanager.h"
#include "core/settings.h"
#include "core/song.h"
#include "songeditor/trackselectiondialog.h"
#include "tagfetcher/acoustidclient.h"
#include "tagfetcher/tagfetcher.h"
#include "tagger/taggerclient.h"
#include "tagtable/tagtableeditor.h"
#include "tagtable/tagtablemodel.h"
#include "gststartup_test_utils.h"

using namespace Qt::Literals::StringLiterals;
using std::make_shared;

// clazy:excludeall=non-pod-global-static,returning-void-expression

namespace {

constexpr char kAcoustidMatch[] = R"({"status":"ok","results":[{"id":"a","score":0.9,"recordings":[{"id":"recording-few","sources":1},{"id":"recording-many","sources":50}]}]})";
constexpr char kAcoustidNoMatch[] = R"({"status":"ok","results":[]})";
constexpr char kAcoustidInvalidKey[] = R"({"error":{"code":4,"message":"invalid API key"},"status":"error"})";
constexpr char kMusicBrainzBusy[] = R"({"error":"The MusicBrainz web server is currently busy. Please try again later."})";

// Like the replies of MusicBrainz, with one track per release.
QByteArray Recording(const QByteArray &title) {
  return R"({"title":")" + title + R"(","releases":[{"title":"Album","date":"2001-03-12","status":"Official","artist-credit":[{"name":"Various Artists","artist":{"name":"Various Artists","sort-name":"Various Artists"}}],"media":[{"position":1,"tracks":[{"position":13,"title":")" + title + R"(","length":231471,"artist-credit":[{"name":"The Artist","joinphrase":"","artist":{"name":"The Artist","sort-name":"Artist, The"}}]}]}]}]})";
}

struct FakeAnswer {
  int http_status;
  QByteArray data;
  // The server replies 503 to a request for a cached URL, Qt gives the status and the data from the cache, followed by the data of the error, with the error.
  bool busy_with_cached_data = false;
};

class FakeReply : public QNetworkReply {
 public:
  FakeReply(const QNetworkRequest &request, const FakeAnswer &answer, QObject *parent) : QNetworkReply(parent), data_(answer.data), position_(0) {
    setRequest(request);
    setUrl(request.url());
    if (answer.http_status > 0) setAttribute(QNetworkRequest::HttpStatusCodeAttribute, answer.http_status);
    // Opening it clears the error text.
    open(QIODevice::ReadOnly);
    if (answer.http_status == 0) setError(QNetworkReply::HostNotFoundError, u"Host not found"_s);
    else if (answer.http_status == 503 || answer.busy_with_cached_data) setError(QNetworkReply::ServiceUnavailableError, u"Busy"_s);
    else if (answer.http_status >= 400) setError(QNetworkReply::ProtocolInvalidOperationError, u"Bad request"_s);
    QTimer::singleShot(0, this, [this]() {
      if (isFinished()) return;
      setFinished(true);
      Q_EMIT finished();
    });
  }
  void abort() override { setFinished(true); }
  qint64 bytesAvailable() const override { return data_.size() - position_ + QIODevice::bytesAvailable(); }

 protected:
  qint64 readData(char *data, const qint64 max_size) override {
    const qint64 size = std::min(max_size, static_cast<qint64>(data_.size()) - position_);
    if (size <= 0) return -1;
    memcpy(data, data_.constData() + position_, static_cast<size_t>(size));
    position_ += size;
    return size;
  }

 private:
  const QByteArray data_;
  qint64 position_;
};

// Answers the requests instead of AcoustID and MusicBrainz, nothing is sent.
class FakeNetworkAccessManager : public NetworkAccessManager {
 public:
  FakeNetworkAccessManager() { elapsed_timer_.start(); }
  FakeAnswer acoustid_ = {200, kAcoustidMatch};
  std::function<FakeAnswer(const QString &mbid)> musicbrainz_ = [](const QString &mbid) { return FakeAnswer{200, Recording(mbid.toUtf8())}; };
  QList<QByteArray> acoustid_requests_;
  QStringList musicbrainz_requests_;
  QList<qint64> musicbrainz_times_;

 protected:
  QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *outgoing_data) override {
    Q_UNUSED(op)
    if (request.url().host() == "api.acoustid.org"_L1) {
      acoustid_requests_ << outgoing_data->readAll();
      return new FakeReply(request, acoustid_, this);
    }
    EXPECT_EQ(u"musicbrainz.org"_s, request.url().host());
    const QString mbid = request.url().path().section(u'/', -1);
    musicbrainz_requests_ << mbid;
    musicbrainz_times_ << elapsed_timer_.elapsed();
    return new FakeReply(request, musicbrainz_(mbid), this);
  }

 private:
  QElapsedTimer elapsed_timer_;
};

class TagFetcherTest : public ::testing::Test {
 protected:
  void SetUp() override {
    InitializeGStreamer();
    ASSERT_TRUE(dir_.isValid());
    // Settings without an organization name always have an access error.
    organization_name_ = QCoreApplication::organizationName();
    QCoreApplication::setOrganizationName(u"Strawberry"_s);
    SetApiKey(u"testkey"_s);
    network_ = make_shared<FakeNetworkAccessManager>();
    tagger_client_ = make_shared<TaggerClient>();
    thread_ = new QThread();
    tagger_client_->moveToThread(thread_);
    thread_->start();
  }

  void TearDown() override {
    if (thread_) {
      thread_->exit();
      thread_->wait(5000);
      delete thread_;
    }
    SetApiKey(QString());
    QCoreApplication::setOrganizationName(organization_name_);
  }

  static void SetApiKey(const QString &api_key) {
    Settings s;
    s.remove(QLatin1String(AcoustidSettings::kSettingsGroup));
    if (api_key.isEmpty()) return;
    s.beginGroup(QLatin1String(AcoustidSettings::kSettingsGroup));
    s.setValue(AcoustidSettings::kUseCustomApiKey, true);
    s.setValue(AcoustidSettings::kApiKey, api_key);
    s.endGroup();
  }

  // The file is long enough for a fingerprint.
  Song CreateFile(const QString &name) const {
    constexpr int kRate = 11025;
    constexpr int kSeconds = 12;
    QByteArray samples;
    samples.reserve(kRate * kSeconds * 2);
    quint32 random = 1;
    for (int i = 0; i < kRate * kSeconds; ++i) {
      // Tones which change each half second.
      const int period = 20 + (i / (kRate / 2) * 7) % 60;
      random = random * 1103515245U + 12345U;
      const qint16 value = static_cast<qint16>((i % period < period / 2 ? 8000 : -8000) + static_cast<int>((random >> 16) % 500));
      samples += static_cast<char>(value & 0xFF);
      samples += static_cast<char>((value >> 8) & 0xFF);
    }
    const auto number = [](const quint32 value, const int size) {
      QByteArray data;
      for (int i = 0; i < size; ++i) data += static_cast<char>((value >> (8 * i)) & 0xFF);
      return data;
    };
    const QString filename = dir_.filePath(name);
    QFile file(filename);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("RIFF" + number(static_cast<quint32>(36 + samples.size()), 4) + "WAVEfmt " + number(16, 4) + number(1, 2) + number(1, 2) + number(kRate, 4) + number(kRate * 2, 4) + number(2, 2) + number(16, 2) + "data" + number(static_cast<quint32>(samples.size()), 4) + samples);
    file.close();
    Song song;
    EXPECT_TRUE(tagger_client_->ReadFileBlocking(filename, song).success());
    return song;
  }

  // Fetches the tags, returns the results and the error for the file.
  std::pair<SongList, QString> Fetch(const Song &song, QStringList *progress = nullptr) {
    TagFetcher tag_fetcher(network_, nullptr);
    std::pair<SongList, QString> result;
    bool finished = false;
    QObject::connect(&tag_fetcher, &TagFetcher::ResultAvailable, &tag_fetcher, [&result, &finished](const Song &original_song, const SongList &songs, const QString &error) {
      Q_UNUSED(original_song)
      EXPECT_FALSE(finished);
      result = std::make_pair(songs, error);
      finished = true;
    });
    if (progress) QObject::connect(&tag_fetcher, &TagFetcher::Progress, &tag_fetcher, [progress](const Song &original_song, const QString &stage) { Q_UNUSED(original_song) *progress << stage; });
    tag_fetcher.StartFetch(SongList() << song);
    EXPECT_TRUE(QTest::qWaitFor([&finished]() { return finished; }, 30000));
    return result;
  }

  static TrackSelectionDialog *Dialog() { return qobject_cast<TrackSelectionDialog*>(QApplication::activeModalWidget()); }

  static bool DialogHasResults(const int suggestions) {
    TrackSelectionDialog *dialog = Dialog();
    QTreeWidget *results = dialog ? dialog->findChild<QTreeWidget*>(u"results"_s) : nullptr;
    // Two headers and the original tags.
    return results && results->isVisible() && results->topLevelItemCount() == 3 + suggestions;
  }

  static TagTableModel *Model(TagTableEditor *editor) {
    return qobject_cast<TagTableModel*>(qobject_cast<QSortFilterProxyModel*>(editor->findChild<QTableView*>()->model())->sourceModel());
  }

  // Opens the dialog, and calls the function when the condition is true.
  static void Identify(TagTableEditor *editor, const std::function<bool()> &condition, const std::function<void()> &function) {
    QTimer timer;
    QElapsedTimer elapsed_timer;
    elapsed_timer.start();
    bool done = false;
    QObject::connect(&timer, &QTimer::timeout, &timer, [&]() {
      if (!Dialog() || done) return;
      if (condition()) {
        done = true;
        function();
      }
      else if (elapsed_timer.elapsed() > 30000) {
        ADD_FAILURE() << "Timeout";
        Dialog()->reject();
      }
    });
    timer.start(20);
    editor->IdentifySongs();
    EXPECT_TRUE(done);
  }

  QTemporaryDir dir_;
  QString organization_name_;
  SharedPtr<FakeNetworkAccessManager> network_;
  SharedPtr<TaggerClient> tagger_client_;
  QThread *thread_ = nullptr;
};

TEST_F(TagFetcherTest, ResultsWithMostSourcesFirst) {

  const std::pair<SongList, QString> result = Fetch(CreateFile(u"a.wav"_s));
  EXPECT_EQ(QString(), result.second);
  ASSERT_EQ(2, result.first.count());
  const Song song = result.first.first();
  EXPECT_EQ(u"recording-many"_s, song.title());
  EXPECT_EQ(u"The Artist"_s, song.artist());
  EXPECT_EQ(u"Artist, The"_s, song.artistsort());
  EXPECT_EQ(u"Various Artists"_s, song.albumartist());
  EXPECT_EQ(u"Album"_s, song.album());
  EXPECT_EQ(13, song.track());
  EXPECT_EQ(2001, song.year());
  EXPECT_EQ(u"recording-few"_s, result.first.at(1).title());

  ASSERT_EQ(1, network_->acoustid_requests_.count());
  EXPECT_TRUE(network_->acoustid_requests_.first().contains("client=testkey"));
  EXPECT_TRUE(network_->acoustid_requests_.first().contains("duration=12"));

}

// Regression test: MusicBrainz often replies 503 for some seconds, the first one was shown as an error.
TEST_F(TagFetcherTest, BusyMusicBrainzIsAskedAgain) {

  int busy = 2;
  network_->musicbrainz_ = [&busy](const QString &mbid) {
    if (busy > 0) {
      --busy;
      return FakeAnswer{503, kMusicBrainzBusy};
    }
    return FakeAnswer{200, Recording(mbid.toUtf8())};
  };
  QStringList progress;
  const std::pair<SongList, QString> result = Fetch(CreateFile(u"a.wav"_s), &progress);
  EXPECT_EQ(QString(), result.second);
  EXPECT_EQ(2, result.first.count());
  EXPECT_EQ(4, network_->musicbrainz_requests_.count());
  EXPECT_TRUE(progress.contains(u"MusicBrainz is busy, trying again (try 2 of 13)"_s));
  EXPECT_TRUE(progress.contains(u"MusicBrainz is busy, trying again (try 3 of 13)"_s));
  // At most one request per second.
  for (qsizetype i = 1; i < network_->musicbrainz_times_.count(); ++i) {
    EXPECT_GE(network_->musicbrainz_times_.at(i) - network_->musicbrainz_times_.at(i - 1), 1000);
  }

}

// Regression test: when a reply was cached, the busy server was not noticed, as the status is the cached one.
TEST_F(TagFetcherTest, BusyMusicBrainzIsAskedAgainForCachedReply) {

  int busy = 2;
  network_->musicbrainz_ = [&busy](const QString &mbid) {
    if (busy > 0) {
      --busy;
      return FakeAnswer{200, Recording(mbid.toUtf8()) + kMusicBrainzBusy, true};
    }
    return FakeAnswer{200, Recording(mbid.toUtf8())};
  };
  const std::pair<SongList, QString> result = Fetch(CreateFile(u"a.wav"_s));
  EXPECT_EQ(QString(), result.second);
  EXPECT_EQ(2, result.first.count());
  EXPECT_EQ(4, network_->musicbrainz_requests_.count());

}

TEST_F(TagFetcherTest, Errors) {

  const Song song = CreateFile(u"a.wav"_s);

  // Not found is not an error.
  network_->acoustid_ = {200, kAcoustidNoMatch};
  std::pair<SongList, QString> result = Fetch(song);
  EXPECT_TRUE(result.first.isEmpty());
  EXPECT_EQ(QString(), result.second);

  network_->acoustid_ = {0, QByteArray()};
  result = Fetch(song);
  EXPECT_TRUE(result.second.contains(u"Host not found"_s)) << result.second.toStdString();

  // The message says where to enter the key.
  network_->acoustid_ = {400, kAcoustidInvalidKey};
  result = Fetch(song);
  EXPECT_EQ(u"AcoustID did not accept the API key. Enter your own key in the settings under AcoustID."_s, result.second);

  network_->acoustid_ = {200, kAcoustidMatch};
  network_->musicbrainz_ = [](const QString &mbid) { Q_UNUSED(mbid) return FakeAnswer{0, QByteArray()}; };
  result = Fetch(song);
  EXPECT_TRUE(result.first.isEmpty());
  EXPECT_TRUE(result.second.contains(u"Host not found"_s)) << result.second.toStdString();

  if (!AcoustidClient::HasCompiledApiKey()) {
    const qsizetype requests = network_->acoustid_requests_.count();
    SetApiKey(QString());
    result = Fetch(song);
    EXPECT_EQ(u"Missing AcoustID API key. Enter your own key in the settings under AcoustID."_s, result.second);
    EXPECT_EQ(requests, network_->acoustid_requests_.count());
  }

}

// From the menu to the saved file: the chosen result is a change in the table, which can be undone, and is written when saving.
TEST_F(TagFetcherTest, CompleteTagsInTagTable) {

  const SongList songs = SongList() << CreateFile(u"a.wav"_s) << CreateFile(u"b.wav"_s);
  TagTableEditor editor(network_, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  for (const SongList &files : {SongList() << songs.first(), songs}) {
    ASSERT_TRUE(editor.SetSongs(files));
    TagTableModel *model = Model(&editor);

    // Cancelled while the files are identified and with results.
    Identify(&editor, []() { return true; }, []() { Dialog()->reject(); });
    EXPECT_FALSE(model->HasChanges());
    Identify(&editor, []() { return DialogHasResults(2); }, []() { Dialog()->reject(); });
    EXPECT_FALSE(model->HasChanges());
    // Requests which were cancelled are not sent later.
    const qsizetype requests = network_->musicbrainz_requests_.count();
    QTest::qWait(1500);
    EXPECT_EQ(requests, network_->musicbrainz_requests_.count());

    // The last file is identified, the second result is chosen for the first file, the other file gets the first one.
    const qsizetype expected_requests = network_->musicbrainz_requests_.count() + 2 * files.count();
    Identify(&editor, [&]() {
      return network_->musicbrainz_requests_.count() >= expected_requests && DialogHasResults(2);
    }, [&]() {
      QTest::qWait(200);
      QTreeWidget *results = Dialog()->findChild<QTreeWidget*>(u"results"_s);
      results->setCurrentItem(results->topLevelItem(4));
      Dialog()->accept();
    });
    EXPECT_EQ(u"recording-few"_s, model->Value(0, u"title"_s));
    if (files.count() > 1) {
      EXPECT_EQ(u"recording-many"_s, model->Value(1, u"title"_s));
    }
    Song song;
    ASSERT_TRUE(tagger_client_->ReadFileBlocking(files.last().url().toLocalFile(), song).success());
    EXPECT_EQ(QString(), song.title());
    model->undo_stack()->undo();
    EXPECT_FALSE(model->HasChanges());
    model->undo_stack()->redo();

    QSignalSpy spy(&editor, &TagTableEditor::SongsSaved);
    for (QAction *action : editor.findChildren<QAction*>()) {
      if (action->shortcut() == QKeySequence(QKeySequence::Save)) {
        action->trigger();
        break;
      }
    }
    EXPECT_TRUE(QTest::qWaitFor([&]() { return spy.count() > 0 && !model->HasChanges(); }, 10000));
    ASSERT_TRUE(tagger_client_->ReadFileBlocking(files.first().url().toLocalFile(), song).success());
    EXPECT_EQ(u"recording-few"_s, song.title());
    EXPECT_EQ(u"The Artist"_s, song.artist());
    EXPECT_EQ(13, song.track());
    EXPECT_EQ(2001, song.year());

    // The file has no tags again for the next round.
    for (Song file : files) {
      const TaggerResult result = tagger_client_->WriteFileBlocking(file.url().toLocalFile(), file);
      EXPECT_TRUE(result.success());
    }
  }

}

// Without a result the dialog says so, and applying doesn't change anything.
TEST_F(TagFetcherTest, NoResultInTagTable) {

  network_->acoustid_ = {200, kAcoustidNoMatch};
  TagTableEditor editor(network_, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << CreateFile(u"a.wav"_s)));
  Identify(&editor, []() {
    QLabel *label = Dialog()->findChild<QLabel*>(u"label_error_title"_s);
    return label && label->isVisible();
  }, []() {
    EXPECT_EQ(u"No results"_s, Dialog()->findChild<QLabel*>(u"label_error_title"_s)->text());
    Dialog()->accept();
  });
  EXPECT_FALSE(Model(&editor)->HasChanges());

}

}  // namespace
