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

#include <QCoreApplication>
#include <QString>
#include <QLineEdit>
#include <QTest>

#include "includes/shared_ptr.h"
#include "core/settings.h"
#include "constants/acoustidsettings.h"
#include "credentialsmanager/credentialsmanager.h"
#include "settings/acoustidsettingspage.h"
#include "tagfetcher/acoustidapikey.h"
#include "fakekeyring.h"

using std::make_shared;
using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=non-pod-global-static,returning-void-expression

namespace {

class AcoustidSettingsPageTest : public ::testing::Test {
 protected:
  void SetUp() override {
    // Settings without an organization name always have an access error.
    organization_name_ = QCoreApplication::organizationName();
    QCoreApplication::setOrganizationName(u"Strawberry"_s);
    credentials_manager_ = make_shared<FakeCredentialsManager>(&keyring_);
  }

  void TearDown() override {
    Settings s;
    s.remove(QLatin1String(AcoustidSettings::kSettingsGroup));
    s.remove(QLatin1String(CredentialsManager::kSettingsGroup));
    QCoreApplication::setOrganizationName(organization_name_);
  }

  QString KeyringApiKey() const { return keyring_.passwords.value(QLatin1String(AcoustidApiKey::kCredentialsService)); }

  FakeKeyring keyring_;
  SharedPtr<CredentialsManager> credentials_manager_;
  QString organization_name_;
};

TEST_F(AcoustidSettingsPageTest, MovesPlainTextApiKeyWhenShown) {

  {
    Settings s;
    s.beginGroup(QLatin1String(AcoustidSettings::kSettingsGroup));
    s.setValue(AcoustidSettings::kApiKey, u"testkey"_s);
    s.endGroup();
  }

  AcoustidSettingsPage page(nullptr, credentials_manager_);
  page.Load();
  QTest::qWait(50);
  EXPECT_TRUE(KeyringApiKey().isEmpty());

  page.show();
  QLineEdit *lineedit = page.findChild<QLineEdit*>(u"api_key"_s);
  ASSERT_TRUE(lineedit);
  EXPECT_EQ(QLineEdit::Password, lineedit->echoMode());
  EXPECT_EQ(u"testkey"_s, lineedit->text());
  ASSERT_TRUE(QTest::qWaitFor([]() { return AcoustidApiKey::PlainTextApiKey().isEmpty(); }));
  EXPECT_EQ(u"testkey"_s, KeyringApiKey());

}

TEST_F(AcoustidSettingsPageTest, ReadsAndSavesApiKeyInKeyring) {

  keyring_.passwords.insert(QLatin1String(AcoustidApiKey::kCredentialsService), u"oldkey"_s);

  AcoustidSettingsPage page(nullptr, credentials_manager_);
  page.Load();

  // Saving a page which was never shown keeps the API key.
  page.set_changed();
  page.Apply();
  QTest::qWait(50);
  EXPECT_EQ(u"oldkey"_s, KeyringApiKey());
  EXPECT_EQ(0, keyring_.reads);

  page.show();
  QLineEdit *lineedit = page.findChild<QLineEdit*>(u"api_key"_s);
  ASSERT_TRUE(lineedit);
  ASSERT_TRUE(QTest::qWaitFor([lineedit]() { return lineedit->text() == "oldkey"_L1; }));

  lineedit->setText(u" newkey "_s);
  page.Apply();
  ASSERT_TRUE(QTest::qWaitFor([this]() { return KeyringApiKey() == "newkey"_L1; }));
  EXPECT_TRUE(AcoustidApiKey::PlainTextApiKey().isEmpty());

  lineedit->clear();
  page.Apply();
  ASSERT_TRUE(QTest::qWaitFor([this]() { return keyring_.passwords.isEmpty(); }));

}

}  // namespace
