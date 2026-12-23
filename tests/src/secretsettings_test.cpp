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

#include "config.h"

#include "gtest_include.h"

#include <QMap>
#include <QList>
#include <QString>
#include <QStringList>
#include <QByteArray>
#include <QFile>
#include <QSettings>
#include <QCoreApplication>
#include <QElapsedTimer>

#include "includes/scoped_ptr.h"
#include "includes/shared_ptr.h"
#include "core/settings.h"
#include "core/secretsettings.h"
#include "credentialsmanager/credentialsmanager.h"
#include "credentialsmanager/credentialsbackendinterface.h"
#include "credentialsmanager/credentialsresult.h"
#include "import/playerimporter.h"
#include "core/memorydatabase.h"
#include "core/networkaccessmanager.h"
#include "core/taskmanager.h"
#include "covermanager/opentidalcoverprovider.h"
#include "lyrics/geniuslyricsprovider.h"
#include "scrobbler/lastfmscrobbler.h"
#include "scrobbler/listenbrainzscrobbler.h"
#include "scrobbler/scrobblersettingsservice.h"
#ifdef HAVE_SPOTIFY
#include "spotify/spotifyservice.h"
#endif

using std::make_shared;
using namespace Qt::Literals::StringLiterals;

namespace {

using BackendType = CredentialsManager::BackendType;

struct FakeKeyring {
  QMap<QString, QString> passwords;
  int reads = 0;
  bool writes_fail = false;
  bool reads_fail = false;
};

// A system keyring which keeps the passwords in memory.
class FakeKeyringBackend : public CredentialsBackendInterface {
 public:
  explicit FakeKeyringBackend(const BackendType backend_type, FakeKeyring *keyring) : backend_type_(backend_type), keyring_(keyring) {}

  QString name() const override { return CredentialsManager::BackendToString(backend_type_); }

  void CheckAvailable(const AvailableCallback &available_callback) override { available_callback(true); }

  void ReadPassword(const QString &service, const ResultCallback &callback) override {
    ++keyring_->reads;
    if (keyring_->reads_fail) {
      callback(CredentialsResult::Error(u"Read failed."_s));
      return;
    }
    callback(keyring_->passwords.contains(service) ? CredentialsResult::Success(keyring_->passwords.value(service)) : CredentialsResult::NotFound());
  }

  void SavePassword(const QString &service, const QString &password, const ResultCallback &callback) override {
    if (keyring_->writes_fail) {
      callback(CredentialsResult::Error(u"Save failed."_s));
      return;
    }
    keyring_->passwords.insert(service, password);
    callback(CredentialsResult::Success());
  }

  void DeletePassword(const QString &service, const ResultCallback &callback) override {
    if (keyring_->writes_fail) {
      callback(CredentialsResult::Error(u"Delete failed."_s));
      return;
    }
    keyring_->passwords.remove(service);
    callback(CredentialsResult::Success());
  }

 private:
  const BackendType backend_type_;
  FakeKeyring *keyring_;
};

// Detects KWallet, LibSecret can be selected in the settings.
class FakeKeyringCredentialsManager : public CredentialsManager {
 public:
  explicit FakeKeyringCredentialsManager(FakeKeyring *keyring, FakeKeyring *other_keyring) : keyring_(keyring), other_keyring_(other_keyring) {}

 protected:
  QList<BackendType> AutoBackendTypes() const override { return QList<BackendType>() << BackendType::KWallet; }

  ScopedPtr<CredentialsBackendInterface> CreateBackend(const BackendType backend_type) override {
    if (backend_type == BackendType::KWallet) return ScopedPtr<CredentialsBackendInterface>(new FakeKeyringBackend(backend_type, keyring_));
    if (backend_type == BackendType::LibSecret) return ScopedPtr<CredentialsBackendInterface>(new FakeKeyringBackend(backend_type, other_keyring_));
    // The other backends are the real ones, the settings file backend is used when a password is moved or deleted.
    return CredentialsManager::CreateBackend(backend_type);
  }

 private:
  FakeKeyring *keyring_;
  FakeKeyring *other_keyring_;
};

// Lets the credentials manager run the requests which were made, the replies are queued.
// Waits until the requests of the active instance are finished, slow machines can need more than a moment for many requests.
void ProcessRequests() {

  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < 200 || (SecretSettings::Instance() && SecretSettings::Instance()->busy() && timer.elapsed() < 30000)) {
    QCoreApplication::processEvents();
  }

}

bool SettingsFileContains(const QString &text) {

  Settings s;
  s.sync();
  QFile file(s.fileName());
  if (!file.open(QIODevice::ReadOnly)) return false;
  return file.readAll().contains(text.toUtf8());

}

QVariant FileValue(const QString &key) {

  QSettings s(Settings().fileName(), Settings().format());
  return s.value(key);

}

void SetFileValue(const QString &key, const QVariant &value) {

  QSettings s(Settings().fileName(), Settings().format());
  s.setValue(key, value);
  s.sync();

}

QStringList StoredKeys() {

  QSettings s(Settings().fileName(), Settings().format());
  s.beginGroup(QLatin1String(SecretSettings::kSettingsGroup));
  const QStringList keys = s.value(QLatin1String(SecretSettings::kStoredKeys)).toStringList();
  s.endGroup();
  return keys;

}

QString SettingsValue(const char *group, const char *key) {

  Settings s;
  s.beginGroup(QLatin1String(group));
  const QString value = s.value(QLatin1String(key)).toString();
  s.endGroup();
  return value;

}

class SecretSettingsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    // Settings without an organization name always have an access error.
    organization_name_ = QCoreApplication::organizationName();
    QCoreApplication::setOrganizationName(u"Strawberry"_s);
    QSettings s(Settings().fileName(), Settings().format());
    s.clear();
    s.sync();
    credentials_manager_ = make_shared<FakeKeyringCredentialsManager>(&keyring_, &other_keyring_);
  }

  void TearDown() override {
    secret_settings_.reset();
    credentials_manager_.reset();
    ProcessRequests();
    QCoreApplication::setOrganizationName(organization_name_);
  }

  // Starts like the program does, and waits until the secrets are read and the secrets from the settings file are stored.
  void Start() {
    secret_settings_.reset(new SecretSettings(credentials_manager_));
    secret_settings_->Load();
    ASSERT_TRUE(secret_settings_->WaitForLoad(5000));
    ProcessRequests();
  }

  void Restart() {
    secret_settings_.reset();
    ProcessRequests();
    credentials_manager_ = make_shared<FakeKeyringCredentialsManager>(&keyring_, &other_keyring_);
    Start();
  }

  // Each secret is moved from the settings file to the keyring, and saving it through the settings doesn't write it to the settings file.
  void ExpectSecretsKeptInKeyring(const QStringList &keys) {
    for (const QString &key : keys) {
      EXPECT_TRUE(SecretSettings::IsSecretKey(key)) << key.toStdString();
      SetFileValue(key, QString(u"old-"_s + key));
    }
    Start();
    for (const QString &key : keys) {
      const QString group = key.section(u'/', 0, 0);
      const QString name = key.section(u'/', 1);
      Settings s;
      s.beginGroup(group);
      EXPECT_EQ(u"old-"_s + key, s.value(name).toString()) << key.toStdString();
      s.setValue(name, QString(u"new-"_s + key));
      s.endGroup();
    }
    ProcessRequests();
    for (const QString &key : keys) {
      EXPECT_EQ(u"new-"_s + key, keyring_.passwords.value(SecretSettings::CredentialsService(key))) << key.toStdString();
      EXPECT_FALSE(FileValue(key).isValid()) << key.toStdString();
      EXPECT_FALSE(SettingsFileContains(u"old-"_s + key)) << key.toStdString();
      EXPECT_FALSE(SettingsFileContains(u"new-"_s + key)) << key.toStdString();
    }
    Restart();
    for (const QString &key : keys) {
      Settings s;
      EXPECT_EQ(u"new-"_s + key, s.value(key).toString()) << key.toStdString();
    }
  }

  FakeKeyring keyring_;
  FakeKeyring other_keyring_;
  SharedPtr<CredentialsManager> credentials_manager_;
  ScopedPtr<SecretSettings> secret_settings_;
  QString organization_name_;
};

}  // namespace

// The secrets are not exported or kept when settings are imported, also when they are still in the settings file because storing them failed.
TEST_F(SecretSettingsTest, AllSecretsAreLeftOutOfSettingsTransfer) {

  for (const QString &key : SecretSettings::Keys()) {
    EXPECT_TRUE(PlayerImporter::IsSecretSettingKey(key)) << key.toStdString();
  }

}

TEST_F(SecretSettingsTest, ServiceNamesAreUnique) {

  QStringList services;
  for (const QString &key : SecretSettings::Keys()) {
    const QString service = SecretSettings::CredentialsService(key);
    EXPECT_FALSE(services.contains(service)) << service.toStdString();
    EXPECT_FALSE(service.contains(u'/')) << service.toStdString();
    services << service;
  }

}

TEST_F(SecretSettingsTest, NetworkProxyPasswordIsSecret) {

  EXPECT_TRUE(SecretSettings::IsSecretKey(u"NetworkProxy/password"_s));
  EXPECT_FALSE(SecretSettings::IsSecretKey(u"NetworkProxy/username"_s));

}

// An older version wrote the secret to the settings file, it's moved to the keyring and the login keeps working.
TEST_F(SecretSettingsTest, PlainTextSecretIsMovedToKeyring) {

  SetFileValue(u"NetworkProxy/password"_s, u"proxy-secret-1"_s);
  SetFileValue(u"NetworkProxy/username"_s, u"proxyuser"_s);

  Start();

  EXPECT_EQ(u"proxy-secret-1"_s, SettingsValue("NetworkProxy", "password"));
  EXPECT_EQ(u"proxy-secret-1"_s, keyring_.passwords.value(u"setting_networkproxy_password"_s));
  EXPECT_FALSE(FileValue(u"NetworkProxy/password"_s).isValid());
  EXPECT_FALSE(SettingsFileContains(u"proxy-secret-1"_s));
  EXPECT_TRUE(StoredKeys().contains(u"NetworkProxy/password"_s));
  // Other settings stay in the settings file.
  EXPECT_EQ(u"proxyuser"_s, FileValue(u"NetworkProxy/username"_s).toString());

  // On the next start the secret is read from the keyring.
  Restart();
  EXPECT_EQ(u"proxy-secret-1"_s, SettingsValue("NetworkProxy", "password"));
  EXPECT_FALSE(SettingsFileContains(u"proxy-secret-1"_s));

}

// When the keyring can't store the secret, it stays in the settings file, so the login keeps working, and it's moved on the next start.
TEST_F(SecretSettingsTest, SecretStaysInSettingsFileWhenStoringFails) {

  SetFileValue(u"NetworkProxy/password"_s, u"proxy-secret-2"_s);
  keyring_.writes_fail = true;

  Start();

  EXPECT_EQ(u"proxy-secret-2"_s, SettingsValue("NetworkProxy", "password"));
  EXPECT_EQ(u"proxy-secret-2"_s, FileValue(u"NetworkProxy/password"_s).toString());
  EXPECT_TRUE(keyring_.passwords.isEmpty());

  keyring_.writes_fail = false;
  Restart();

  EXPECT_EQ(u"proxy-secret-2"_s, keyring_.passwords.value(u"setting_networkproxy_password"_s));
  EXPECT_FALSE(FileValue(u"NetworkProxy/password"_s).isValid());

}

// A secret which could not be stored is stored when it's saved again, until then it's still in the settings file.
TEST_F(SecretSettingsTest, SecretIsStoredWhenSavedAgain) {

  SetFileValue(u"NetworkProxy/password"_s, u"proxy-secret-9"_s);
  keyring_.writes_fail = true;
  Start();

  Settings().setValue(u"NetworkProxy/password"_s, u"proxy-secret-9"_s);
  ProcessRequests();
  EXPECT_EQ(u"proxy-secret-9"_s, FileValue(u"NetworkProxy/password"_s).toString());

  keyring_.writes_fail = false;
  Settings().setValue(u"NetworkProxy/password"_s, u"proxy-secret-9"_s);
  ProcessRequests();
  EXPECT_EQ(u"proxy-secret-9"_s, keyring_.passwords.value(u"setting_networkproxy_password"_s));
  EXPECT_FALSE(SettingsFileContains(u"proxy-secret-9"_s));

  Restart();
  EXPECT_EQ(u"proxy-secret-9"_s, SettingsValue("NetworkProxy", "password"));

}

TEST_F(SecretSettingsTest, SavedSecretIsNotWrittenToSettingsFile) {

  Start();

  {
    Settings s;
    s.beginGroup(u"NetworkProxy"_s);
    s.setValue(u"password"_s, u"proxy-secret-3"_s);
    EXPECT_TRUE(s.contains(u"password"_s));
    s.endGroup();
  }
  ProcessRequests();

  EXPECT_EQ(u"proxy-secret-3"_s, SettingsValue("NetworkProxy", "password"));
  EXPECT_EQ(u"proxy-secret-3"_s, keyring_.passwords.value(u"setting_networkproxy_password"_s));
  EXPECT_FALSE(SettingsFileContains(u"proxy-secret-3"_s));

  Restart();
  EXPECT_EQ(u"proxy-secret-3"_s, SettingsValue("NetworkProxy", "password"));

}

TEST_F(SecretSettingsTest, RemovedSecretIsDeletedFromKeyring) {

  Start();

  {
    Settings s;
    s.setValue(u"NetworkProxy/password"_s, u"proxy-secret-4"_s);
  }
  ProcessRequests();
  ASSERT_TRUE(keyring_.passwords.contains(u"setting_networkproxy_password"_s));

  {
    Settings s;
    s.beginGroup(u"NetworkProxy"_s);
    s.remove(u"password"_s);
    EXPECT_FALSE(s.contains(u"password"_s));
    s.endGroup();
  }
  ProcessRequests();

  EXPECT_TRUE(SettingsValue("NetworkProxy", "password").isEmpty());
  EXPECT_FALSE(keyring_.passwords.contains(u"setting_networkproxy_password"_s));
  EXPECT_FALSE(StoredKeys().contains(u"NetworkProxy/password"_s));

}

// Saving an empty value, like a settings page with an empty field, removes the secret.
TEST_F(SecretSettingsTest, EmptySecretIsDeleted) {

  Start();

  {
    Settings s;
    s.setValue(u"NetworkProxy/password"_s, u"proxy-secret-5"_s);
  }
  ProcessRequests();
  {
    Settings s;
    s.setValue(u"NetworkProxy/password"_s, QString());
  }
  ProcessRequests();

  EXPECT_FALSE(keyring_.passwords.contains(u"setting_networkproxy_password"_s));
  EXPECT_FALSE(FileValue(u"NetworkProxy/password"_s).isValid());

}

TEST_F(SecretSettingsTest, RemovingGroupDeletesItsSecrets) {

  Start();

  {
    Settings s;
    s.setValue(u"NetworkProxy/password"_s, u"proxy-secret-6"_s);
  }
  ProcessRequests();
  {
    Settings s;
    s.beginGroup(u"NetworkProxy"_s);
    s.remove(QString());
    s.endGroup();
  }
  ProcessRequests();

  EXPECT_TRUE(SettingsValue("NetworkProxy", "password").isEmpty());
  EXPECT_TRUE(keyring_.passwords.isEmpty());

}

// Without stored secrets the keyring is not read on the start, reading it can show a keyring prompt.
TEST_F(SecretSettingsTest, KeyringNotReadWithoutStoredSecrets) {

  Start();
  EXPECT_EQ(0, keyring_.reads);

}

// A secret which is saved while the stored secrets are read is not replaced with the older stored secret.
TEST_F(SecretSettingsTest, SecretSavedWhileLoadingIsKept) {

  Start();
  {
    Settings s;
    s.setValue(u"NetworkProxy/password"_s, u"old-proxy-secret"_s);
  }
  ProcessRequests();

  secret_settings_.reset();
  ProcessRequests();
  credentials_manager_ = make_shared<FakeKeyringCredentialsManager>(&keyring_, &other_keyring_);
  secret_settings_.reset(new SecretSettings(credentials_manager_));
  secret_settings_->Load();
  ASSERT_TRUE(secret_settings_->loading());
  {
    Settings s;
    s.setValue(u"NetworkProxy/password"_s, u"new-proxy-secret"_s);
  }
  ASSERT_TRUE(secret_settings_->WaitForLoad(5000));
  ProcessRequests();

  EXPECT_EQ(u"new-proxy-secret"_s, SettingsValue("NetworkProxy", "password"));
  EXPECT_EQ(u"new-proxy-secret"_s, keyring_.passwords.value(u"setting_networkproxy_password"_s));

}

// When the keyring can't be read, the secret is not lost, it's still stored and read on the next start.
TEST_F(SecretSettingsTest, StoredSecretKeptWhenReadingFails) {

  Start();
  {
    Settings s;
    s.setValue(u"NetworkProxy/password"_s, u"proxy-secret-7"_s);
  }
  ProcessRequests();

  keyring_.reads_fail = true;
  Restart();
  EXPECT_TRUE(SettingsValue("NetworkProxy", "password").isEmpty());
  EXPECT_TRUE(StoredKeys().contains(u"NetworkProxy/password"_s));
  EXPECT_FALSE(SettingsFileContains(u"proxy-secret-7"_s));

  keyring_.reads_fail = false;
  Restart();
  EXPECT_EQ(u"proxy-secret-7"_s, SettingsValue("NetworkProxy", "password"));

}

// The secret stays listed as stored when the backend doesn't have it, it's read again once the backend which stored it is available.
TEST_F(SecretSettingsTest, StoredSecretKeptWhenNotFound) {

  Start();
  Settings().setValue(u"NetworkProxy/password"_s, u"proxy-secret-10"_s);
  ProcessRequests();

  const QMap<QString, QString> passwords = keyring_.passwords;
  keyring_.passwords.clear();
  Restart();
  EXPECT_TRUE(SettingsValue("NetworkProxy", "password").isEmpty());
  EXPECT_TRUE(StoredKeys().contains(u"NetworkProxy/password"_s));

  keyring_.passwords = passwords;
  Restart();
  EXPECT_EQ(u"proxy-secret-10"_s, SettingsValue("NetworkProxy", "password"));

}

// A settings page shows an empty field for a secret which could not be read, saving the page doesn't delete the stored secret, logging out does.
TEST_F(SecretSettingsTest, EmptyValueKeepsSecretWhichWasNotRead) {

  Start();
  Settings().setValue(u"NetworkProxy/password"_s, u"proxy-secret-11"_s);
  ProcessRequests();

  keyring_.reads_fail = true;
  Restart();
  Settings().setValue(u"NetworkProxy/password"_s, QString());
  ProcessRequests();
  EXPECT_EQ(u"proxy-secret-11"_s, keyring_.passwords.value(u"setting_networkproxy_password"_s));
  EXPECT_TRUE(StoredKeys().contains(u"NetworkProxy/password"_s));

  Settings().remove(u"NetworkProxy/password"_s);
  ProcessRequests();
  EXPECT_TRUE(keyring_.passwords.isEmpty());
  EXPECT_FALSE(StoredKeys().contains(u"NetworkProxy/password"_s));

}

// The services log out when the API client secret was removed or changed, but not when it could not be read.
TEST_F(SecretSettingsTest, SessionsKeptWhenClientSecretWasNotRead) {

  const QStringList groups = QStringList() << u"LastFM"_s << u"ListenBrainz"_s << u"Spotify"_s << u"GeniusLyrics"_s << u"OpenTidal"_s;
  Start();
  {
    Settings s;
    for (const QString &group : groups) {
      s.setValue(QString(group + u"/client_id"_s), u"id"_s);
      s.setValue(QString(group + u"/client_secret"_s), u"secret"_s);
      s.setValue(QString(group + (group == "LastFM"_L1 ? u"/session_key"_s : u"/refresh_token"_s)), u"session"_s);
    }
    s.setValue(u"LastFM/username"_s, u"user"_s);
  }
  ProcessRequests();
  const QMap<QString, QString> passwords = keyring_.passwords;
  ASSERT_EQ(groups.count() * 2, passwords.count());

  const SharedPtr<NetworkAccessManager> network = make_shared<NetworkAccessManager>();
  const SharedPtr<ScrobblerSettingsService> scrobbler_settings = make_shared<ScrobblerSettingsService>();

  keyring_.reads_fail = true;
  Restart();
  {
    LastFMScrobbler lastfm(scrobbler_settings, network);
    ListenBrainzScrobbler listenbrainz(scrobbler_settings, network);
#ifdef HAVE_SPOTIFY
    SpotifyService spotify(make_shared<TaskManager>(), make_shared<MemoryDatabase>(nullptr), network, nullptr);
#endif
    GeniusLyricsProvider genius(network);
    OpenTidalCoverProvider opentidal(network);
    // Saving the settings reloads the services again.
    lastfm.ReloadSettings();
    listenbrainz.ReloadSettings();
#ifdef HAVE_SPOTIFY
    spotify.ReloadSettings();
#endif
    genius.ReloadSettings();
    opentidal.ReloadSettings();
    EXPECT_FALSE(lastfm.authenticated());
    ProcessRequests();
  }
  EXPECT_EQ(passwords, keyring_.passwords);

  // The session is used again when the secrets can be read.
  keyring_.reads_fail = false;
  Restart();
  {
    LastFMScrobbler lastfm(scrobbler_settings, network);
    EXPECT_TRUE(lastfm.authenticated());

    // Removing the secret logs out.
    Settings().setValue(u"LastFM/client_secret"_s, QString());
    lastfm.ReloadSettings();
    EXPECT_FALSE(lastfm.authenticated());
    ProcessRequests();
  }
  EXPECT_FALSE(keyring_.passwords.contains(u"setting_lastfm_session_key"_s));

}

// Settings for another file, like an export, are not changed.
TEST_F(SecretSettingsTest, OtherSettingsFilesKeepValues) {

  Start();

  const QString filename = Settings().fileName() + u".other.ini"_s;
  {
    Settings s(filename, QSettings::IniFormat);
    s.setValue(u"NetworkProxy/password"_s, u"file-value"_s);
    EXPECT_EQ(u"file-value"_s, s.value(u"NetworkProxy/password"_s).toString());
  }
  QFile::remove(filename);
  EXPECT_TRUE(keyring_.passwords.isEmpty());

}

// The login tokens of the services using OAuthenticator.
TEST_F(SecretSettingsTest, OAuthTokensKeptInKeyring) {

  ExpectSecretsKeptInKeyring(QStringList() << u"Tidal/access_token"_s << u"Tidal/refresh_token"_s
                                           << u"Spotify/access_token"_s << u"Spotify/refresh_token"_s
                                           << u"ListenBrainz/access_token"_s << u"ListenBrainz/refresh_token"_s
                                           << u"OpenTidal/access_token"_s << u"OpenTidal/refresh_token"_s
                                           << u"GeniusLyrics/access_token"_s << u"GeniusLyrics/refresh_token"_s);
  EXPECT_FALSE(SecretSettings::IsSecretKey(u"Tidal/token_type"_s));

}

TEST_F(SecretSettingsTest, PlexTokensKeptInKeyring) {

  ExpectSecretsKeptInKeyring(QStringList() << u"Plex/token"_s << u"Plex/server_token"_s);

}

TEST_F(SecretSettingsTest, QobuzSecretsKeptInKeyring) {

  ExpectSecretsKeptInKeyring(QStringList() << u"Qobuz/user_auth_token"_s << u"Qobuz/app_secret"_s);

}

TEST_F(SecretSettingsTest, LastFMSessionKeyKeptInKeyring) {

  ExpectSecretsKeptInKeyring(QStringList() << u"LastFM/session_key"_s);

}

TEST_F(SecretSettingsTest, ListenBrainzUserTokenKeptInKeyring) {

  ExpectSecretsKeptInKeyring(QStringList() << u"ListenBrainz/user_token"_s);

}

TEST_F(SecretSettingsTest, ApiClientSecretsKeptInKeyring) {

  ExpectSecretsKeptInKeyring(QStringList() << u"LastFM/client_secret"_s << u"ListenBrainz/client_secret"_s << u"Spotify/client_secret"_s
                                           << u"Discogs/client_secret"_s << u"OpenTidal/client_secret"_s << u"GeniusLyrics/client_secret"_s);
  // The client IDs are not secret.
  EXPECT_FALSE(SecretSettings::IsSecretKey(u"Spotify/client_id"_s));

}

// The secrets are only stored in the backend which was selected when they were saved, they are saved again in a newly selected backend.
TEST_F(SecretSettingsTest, SecretsSavedAgainWhenBackendIsChanged) {

  Start();
  {
    Settings s;
    s.setValue(u"NetworkProxy/password"_s, u"proxy-secret-8"_s);
  }
  ProcessRequests();
  ASSERT_EQ(u"proxy-secret-8"_s, keyring_.passwords.value(u"setting_networkproxy_password"_s));

  CredentialsManager::SaveBackend(BackendType::LibSecret);
  credentials_manager_->ReloadSettings();
  secret_settings_->ReloadSettings();
  ProcessRequests();
  EXPECT_EQ(u"proxy-secret-8"_s, other_keyring_.passwords.value(u"setting_networkproxy_password"_s));

  Restart();
  EXPECT_EQ(u"proxy-secret-8"_s, SettingsValue("NetworkProxy", "password"));

}
