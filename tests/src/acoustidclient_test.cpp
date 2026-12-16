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

#include "gtest_include.h"

#include <QList>
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QCoreApplication>
#include <QIODevice>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTest>
#include <QNetworkRequest>
#include <QNetworkReply>

#include "includes/shared_ptr.h"
#include "core/settings.h"
#include "core/networkaccessmanager.h"
#include "constants/acoustidsettings.h"
#include "credentialsmanager/credentialsmanager.h"
#include "credentialsmanager/credentialsresult.h"
#include "tagfetcher/acoustidapikey.h"
#include "tagfetcher/acoustidclient.h"
#include "fakekeyring.h"

using std::make_shared;
using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=non-pod-global-static,returning-void-expression

namespace {

// Records when the requests are sent, and sends them to a closed local port instead of AcoustID, so they fail right away.
class RecordingNetworkAccessManager : public NetworkAccessManager {
 public:
  explicit RecordingNetworkAccessManager() { elapsed_timer_.start(); }

  QList<qint64> request_times_;
  QList<QByteArray> request_data_;

 protected:
  QNetworkReply *createRequest(Operation op, const QNetworkRequest &network_request, QIODevice *outgoing_data) override {
    Q_UNUSED(network_request)
    request_times_ << elapsed_timer_.elapsed();
    request_data_ << outgoing_data->peek(outgoing_data->size());
    return NetworkAccessManager::createRequest(op, QNetworkRequest(QUrl(u"http://127.0.0.1:9/"_s)), outgoing_data);
  }

 private:
  QElapsedTimer elapsed_timer_;
};

class AcoustidClientTest : public ::testing::Test {
 protected:
  void SetUp() override {
    // Settings without an organization name always have an access error.
    organization_name_ = QCoreApplication::organizationName();
    QCoreApplication::setOrganizationName(u"Strawberry"_s);
    Settings s;
    s.remove(QLatin1String(CredentialsManager::kSettingsGroup));
    s.beginGroup(QLatin1String(AcoustidSettings::kSettingsGroup));
    s.setValue(AcoustidSettings::kUseCustomApiKey, true);
    s.setValue(AcoustidSettings::kApiKey, u"testkey"_s);
    s.endGroup();
    network_ = make_shared<RecordingNetworkAccessManager>();
    credentials_manager_ = make_shared<FakeCredentialsManager>(&keyring_);
  }

  void TearDown() override {
    Settings s;
    s.remove(QLatin1String(AcoustidSettings::kSettingsGroup));
    s.remove(QLatin1String(CredentialsManager::kSettingsGroup));
    QCoreApplication::setOrganizationName(organization_name_);
  }

  static void RemovePlainTextApiKey() {
    Settings s;
    s.beginGroup(QLatin1String(AcoustidSettings::kSettingsGroup));
    s.remove(AcoustidSettings::kApiKey);
    s.endGroup();
  }

  static bool WaitForFinished(QSignalSpy *spy, const int count) {
    QElapsedTimer timer;
    timer.start();
    while (spy->count() < count) {
      if (timer.elapsed() > 10000) return false;
      spy->wait(100);
    }
    return true;
  }

  SharedPtr<RecordingNetworkAccessManager> network_;
  FakeKeyring keyring_;
  SharedPtr<CredentialsManager> credentials_manager_;
  QString organization_name_;
};

TEST_F(AcoustidClientTest, RequestsAreRateLimited) {

  AcoustidClient client(network_, credentials_manager_);
  QSignalSpy spy(&client, &AcoustidClient::Finished);

  for (int i = 0; i < 4; ++i) {
    QString error;
    ASSERT_TRUE(client.Start(i, u"fingerprint"_s, 180000, error)) << error.toStdString();
  }

  // Only the first request is sent right away.
  ASSERT_EQ(1, network_->request_times_.count());

  ASSERT_TRUE(WaitForFinished(&spy, 4));
  ASSERT_EQ(4, network_->request_times_.count());

  // AcoustID allows 3 requests per second, timers can fire a little early.
  for (qsizetype i = 1; i < network_->request_times_.count(); ++i) {
    EXPECT_GE(network_->request_times_.at(i) - network_->request_times_.at(i - 1), 330) << "request " << i;
  }

}

TEST_F(AcoustidClientTest, CancelRemovesQueuedRequest) {

  AcoustidClient client(network_, credentials_manager_);
  QSignalSpy spy(&client, &AcoustidClient::Finished);

  for (int i = 0; i < 3; ++i) {
    QString error;
    ASSERT_TRUE(client.Start(i, u"fingerprint"_s, 180000, error)) << error.toStdString();
  }
  client.Cancel(1);

  ASSERT_TRUE(WaitForFinished(&spy, 2));
  // Wait for the time the cancelled request would have been sent.
  spy.wait(1000);

  EXPECT_EQ(2, network_->request_times_.count());
  ASSERT_EQ(2, spy.count());
  EXPECT_EQ(0, spy.at(0).at(0).toInt());
  EXPECT_EQ(2, spy.at(1).at(0).toInt());

}

TEST_F(AcoustidClientTest, PlainTextApiKeyIsMovedToKeyring) {

  AcoustidClient client(network_, credentials_manager_);
  QSignalSpy spy(&client, &AcoustidClient::Finished);

  QString error;
  ASSERT_TRUE(client.Start(1, u"fingerprint"_s, 180000, error)) << error.toStdString();
  ASSERT_TRUE(WaitForFinished(&spy, 1));
  ASSERT_TRUE(QTest::qWaitFor([]() { return AcoustidApiKey::PlainTextApiKey().isEmpty(); }));
  EXPECT_EQ(u"testkey"_s, keyring_.passwords.value(QLatin1String(AcoustidApiKey::kCredentialsService)));

  // The next fetch uses the API key in the keyring.
  client.CancelAll();
  ASSERT_TRUE(client.Start(2, u"fingerprint"_s, 180000, error)) << error.toStdString();
  ASSERT_TRUE(WaitForFinished(&spy, 2));
  EXPECT_EQ(1, keyring_.reads);
  ASSERT_EQ(2, network_->request_data_.count());
  EXPECT_TRUE(network_->request_data_.at(0).contains("client=testkey&"));
  EXPECT_EQ(network_->request_data_.at(0), network_->request_data_.at(1));

}

TEST_F(AcoustidClientTest, PlainTextApiKeyIsKeptWhenMovingItFails) {

  keyring_.fail = true;
  const CredentialsReplyPtr reply = AcoustidApiKey::Save(credentials_manager_, u"testkey"_s);
  ASSERT_TRUE(QTest::qWaitFor([&reply]() { return reply->finished(); }));
  EXPECT_FALSE(reply->success());
  EXPECT_EQ(u"testkey"_s, AcoustidApiKey::PlainTextApiKey());

}

TEST_F(AcoustidClientTest, DeletingApiKeyRemovesPlainTextApiKey) {

  keyring_.passwords.insert(QLatin1String(AcoustidApiKey::kCredentialsService), u"oldkey"_s);
  const CredentialsReplyPtr reply = AcoustidApiKey::Save(credentials_manager_, QString());
  ASSERT_TRUE(QTest::qWaitFor([&reply]() { return reply->finished(); }));
  EXPECT_TRUE(reply->success());
  EXPECT_TRUE(AcoustidApiKey::PlainTextApiKey().isEmpty());
  EXPECT_TRUE(keyring_.passwords.isEmpty());

}

TEST_F(AcoustidClientTest, RequestsFinishWithErrorWithoutApiKey) {

  RemovePlainTextApiKey();

  for (const bool fail : {false, true}) {
    keyring_.fail = fail;
    keyring_.reads = 0;
    AcoustidClient client(network_, credentials_manager_);
    QSignalSpy spy(&client, &AcoustidClient::Finished);
    QString error;
    ASSERT_TRUE(client.Start(1, u"fingerprint"_s, 180000, error));
    ASSERT_TRUE(client.Start(2, u"fingerprint"_s, 180000, error));
    ASSERT_TRUE(WaitForFinished(&spy, 2));
    EXPECT_FALSE(spy.at(0).at(2).toString().isEmpty());
    // The keyring is not asked again for the next song.
    EXPECT_FALSE(client.Start(3, u"fingerprint"_s, 180000, error));
    EXPECT_EQ(spy.at(0).at(2).toString(), error);
    EXPECT_EQ(1, keyring_.reads);
  }
  EXPECT_EQ(0, network_->request_times_.count());

}

TEST_F(AcoustidClientTest, CancelWhileApiKeyIsRead) {

  RemovePlainTextApiKey();
  keyring_.passwords.insert(QLatin1String(AcoustidApiKey::kCredentialsService), u"testkey"_s);

  AcoustidClient client(network_, credentials_manager_);
  QSignalSpy spy(&client, &AcoustidClient::Finished);
  QString error;
  ASSERT_TRUE(client.Start(1, u"fingerprint"_s, 180000, error));
  client.CancelAll();
  spy.wait(500);
  EXPECT_EQ(0, spy.count());
  EXPECT_EQ(0, network_->request_times_.count());

}

}  // namespace
