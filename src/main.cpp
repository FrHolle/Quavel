/*
 * Strawberry Music Player
 * This file was part of Clementine.
 * Copyright 2010, David Sansome <me@davidsansome.com>
 * Copyright 2018-2026, Jonas Kvinge <jonas@jkvinge.net>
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
#include "version.h"

#include <QtGlobal>
#include <QtPlugin>

#include <cstdlib>
#include <ctime>

#ifdef Q_OS_UNIX
#  include <unistd.h>
#endif

#ifdef Q_OS_MACOS
#  include <sys/resource.h>
#  include <sys/sysctl.h>
#endif

#ifdef Q_OS_WIN32
#  include <windows.h>
#  include <iostream>
#endif  // Q_OS_WIN32

#include <glib.h>

#include <utility>
#include <iostream>
#include <memory>

#include <QObject>
#include <QApplication>
#include <QCoreApplication>
#include <QSysInfo>
#include <QLibraryInfo>
#include <QFileDevice>
#include <QIODevice>
#include <QByteArray>
#include <QNetworkProxy>
#include <QFile>
#include <QDir>
#include <QString>
#include <QSettings>
#include <QCryptographicHash>
#include <QLoggingCategory>
#include <QStyle>
#include <QStyleHints>
#include <QMessageBox>
#include <QProcess>
#include <QElapsedTimer>
#ifdef HAVE_TRANSLATIONS
#  include <QTranslator>
#endif

#include "main.h"

#include "includes/scoped_ptr.h"
#include "includes/shared_ptr.h"

#include "core/logging.h"
#include "core/standardpaths.h"
#include "core/settings.h"
#include "core/settingsmigration.h"

#include "utilities/envutils.h"
#include "utilities/styleutils.h"

#include <kdsingleapplication.h>

#ifdef Q_OS_UNIX
  #include "core/unixsignalwatcher.h"
#endif

#ifdef HAVE_QTSPARKLE
#  include <qtsparkle-qt6/Updater>
#endif  // HAVE_QTSPARKLE

#ifdef Q_OS_MACOS
#  include "utilities/macosutils.h"
#  include "core/mac_startup.h"
#endif

#ifdef HAVE_MPRIS2
#  include "mpris2/mpris2.h"
#endif

#ifdef HAVE_DISCORD_RPC
#  include "discord/discordrichpresence.h"
#endif

#include "core/iconloader.h"
#include "core/commandlineoptions.h"
#include "core/networkproxyfactory.h"

#include "core/application.h"
#include "core/database.h"
#include "core/metatypes.h"
#include "core/mainwindow.h"

#ifdef Q_OS_MACOS
#  include "systemtrayicon/macsystemtrayicon.h"
#else
#  include "systemtrayicon/qtsystemtrayicon.h"
#endif

#ifdef HAVE_TRANSLATIONS
#  include "core/translations.h"
#endif

#include "constants/behavioursettings.h"
#include "constants/appearancesettings.h"

#if defined(Q_OS_MACOS)
#  include "osd/osdmac.h"
#elif defined(HAVE_DBUS)
#  include "osd/osddbus.h"
#else
#  include "osd/osdbase.h"
#endif

#include "engine/gststartup.h"

#include "import/playerimporter.h"
#include "core/settingstransfer.h"
#include "import/importdialog.h"

using namespace Qt::Literals::StringLiterals;
using std::as_const;
using std::make_unique;
using std::make_shared;

// AVIF and JPEG XL are read and written by image format plugins built into Strawberry.
#ifdef HAVE_AVIF
Q_IMPORT_PLUGIN(StrawberryAvifImagePlugin)
#endif
#ifdef HAVE_JXL
Q_IMPORT_PLUGIN(StrawberryJxlImagePlugin)
#endif

int main(int argc, char *argv[]) {

#ifdef Q_OS_MACOS
  // Do Mac specific startup to get media keys working.
  // This must go before QApplication initialization.
  mac::MacMain();
#endif

  QCoreApplication::setApplicationName(u"Strawberry"_s);
  QCoreApplication::setOrganizationName(u"Strawberry"_s);
  QCoreApplication::setApplicationVersion(QStringLiteral(STRAWBERRY_VERSION_DISPLAY));
  QCoreApplication::setOrganizationDomain(u"strawberrymusicplayer.org"_s);

  // This makes us show up nicely in gnome-volume-control
  g_set_application_name("Tonwerk");
  g_setenv("PULSE_PROP_application.icon_name", "strawberry", TRUE);
  g_setenv("PULSE_PROP_media.role", "music", TRUE);

  RegisterMetaTypes();

  // Initialize logging.  Log levels are set after the commandline options are parsed below.
  logging::Init();
  g_log_set_default_handler(reinterpret_cast<GLogFunc>(&logging::GLog), nullptr);

  CommandlineOptions options(argc, argv);
  QString single_app_name = QCoreApplication::applicationName().toLower();
  {
    // Only start a core application now, so we can check if there's another instance without requiring an X server.
    // This MUST be done before parsing the commandline options so QTextCodec gets the right system locale for filenames.
    QCoreApplication core_app(argc, argv);
    // The portable mode must be known before anything reads settings or paths.
    // A portable copy runs independently from an installed one and from portable copies in other directories, it gets its own instance name.
    const QString portable_directory = StandardPaths::InitPortableMode();
    if (!portable_directory.isEmpty()) {
      single_app_name += "-portable-"_L1 + QString::fromLatin1(QCryptographicHash::hash(portable_directory.toUtf8(), QCryptographicHash::Sha1).toHex().left(12));
    }
    // Parse commandline options - need to do this before starting the full QApplication, so it works without an X server
    if (!options.Parse()) return 1;
    logging::SetLevels(options.log_levels());
    // Imports and settings changes only go into a portable copy: an installed Strawberrytag uses the same settings and collection as Strawberry.
    if (!options.import_from().isEmpty() || !options.import_settings().isEmpty() || options.reset_settings()) {
      QString error;
      if (!options.import_from().isEmpty() ? !PlayerImporter::ImportAllowed(&error) : !SettingsTransfer::ChangeAllowed(&error)) {
        std::cerr << error.toLocal8Bit().constData() << std::endl;
        return 1;
      }
    }
    if (!options.export_settings().isEmpty()) {
      // Reading the settings is safe while Strawberrytag runs.
      const SettingsTransfer::Result result = SettingsTransfer::Export(options.export_settings());
      if (!result.success) {
        std::cerr << result.error.toLocal8Bit().constData() << std::endl;
        return 1;
      }
      std::cout << QObject::tr("%1 settings exported to %2, %3 passwords and logins left out.").arg(result.count).arg(options.export_settings()).arg(result.secrets).toLocal8Bit().constData() << std::endl;
      return 0;
    }
    ScopedPtr<KDSingleApplication> single_app = make_unique<KDSingleApplication>(single_app_name, KDSingleApplication::Option::IncludeUsernameInSocketName);
    if (options.restarted()) {
      // Strawberrytag started itself again, for example to import from Strawberry or Clementine. Wait until the previous instance has exited.
      QElapsedTimer timer;
      timer.start();
      while (!single_app->isPrimaryInstance() && timer.elapsed() < 30000) {
        single_app.reset();
        QThread::msleep(250);
        single_app = make_unique<KDSingleApplication>(single_app_name, KDSingleApplication::Option::IncludeUsernameInSocketName);
      }
    }
    if (!single_app->isPrimaryInstance()) {
      if (!options.import_from().isEmpty()) {
        qLog(Error) << "Tonwerk is already running, close it to import from" << options.import_from();
        return 1;
      }
      if (!options.import_settings().isEmpty() || options.reset_settings()) {
        std::cerr << "Tonwerk is already running, close it to import or reset the settings." << std::endl;
        return 1;
      }
      if (options.is_empty()) {
        qLog(Info) << "Strawberry is already running - activating existing window (1)";
      }
      if (!single_app->sendMessage(options.Serialize())) {
        qLog(Error) << "Could not send message to primary instance.";
      }
      return 0;
    }
    if (!options.import_settings().isEmpty() || options.reset_settings()) {
      // Import or reset the settings and exit. The collection, playlists, covers and saved passwords are not changed.
      const SettingsTransfer::Result result = options.reset_settings() ? SettingsTransfer::Reset() : SettingsTransfer::Import(options.import_settings());
      if (!result.success) {
        std::cerr << result.error.toLocal8Bit().constData() << std::endl;
        return 1;
      }
      std::cout << (options.reset_settings() ? QObject::tr("All settings were reset to the defaults.") : QObject::tr("%1 settings imported from %2.").arg(result.count).arg(options.import_settings())).toLocal8Bit().constData() << std::endl;
      // No one is asked here, so the connection settings in the file (server addresses, user names, proxy, certificate checks) are not
      // imported: the saved passwords and logins would be sent to them. Importing in Strawberrytag shows them and asks.
      if (!result.held_back.isEmpty()) {
        std::cout << QObject::tr("These connection settings were not imported, the current ones were kept: %1. Import the file in Tonwerk to review and accept them.").arg(result.held_back.join(u", "_s)).toLocal8Bit().constData() << std::endl;
      }
      if (!result.refused.isEmpty()) {
        std::cout << QObject::tr("These parts of the file are unknown to this version of Tonwerk and were not imported: %1").arg(result.refused.join(u", "_s)).toLocal8Bit().constData() << std::endl;
      }
      std::cout << QObject::tr("The previous settings were backed up to %1.").arg(QDir::toNativeSeparators(result.backup_dir)).toLocal8Bit().constData() << std::endl;
      return 0;
    }
    if (options.import_quiet() && !options.import_from().isEmpty()) {
      // Import without a user interface and exit, used by the Windows installer.
      Q_INIT_RESOURCE(data);
#if defined(HAVE_TRANSLATIONS) && !defined(INSTALL_TRANSLATIONS)
      Q_INIT_RESOURCE(translations);
#endif
      return PlayerImporter::ImportQuiet(options.import_from(), options.import_items());
    }
  }

#ifdef Q_OS_MACOS
  // Must happen after QCoreApplication::setOrganizationName().
  Utilities::SetEnv("XDG_CONFIG_HOME", StandardPaths::WritableLocation(StandardPaths::StandardLocation::AppConfigLocation));
#endif

  // Output the version, so when people attach log output to bug reports they don't have to tell us which version they're using.
  qLog(Info) << "Strawberry" << STRAWBERRY_VERSION_DISPLAY << "Qt" << QLibraryInfo::version().toString();
  if (StandardPaths::IsPortable()) {
    qLog(Info) << "Portable mode, settings, collection and cache are stored in" << StandardPaths::PortableDirectory();
  }
  qLog(Info) << QStringLiteral("%1 %2 - (%3 %4) [%5]").arg(QSysInfo::prettyProductName(), QSysInfo::productVersion(), QSysInfo::kernelType(), QSysInfo::kernelVersion(), QSysInfo::currentCpuArchitecture());

  // Seed the random number generators.
  time_t t = time(nullptr);
  srand(static_cast<uint>(t));

#ifdef Q_OS_MACOS
  Utilities::IncreaseFDLimit();
#endif

  // The shown name of the fork, the application name stays "Strawberry", the settings, data and keyring entries depend on it.
  QGuiApplication::setApplicationDisplayName(u"Tonwerk"_s);
  QGuiApplication::setDesktopFileName(u"org.strawberrymusicplayer.strawberry"_s);
  QGuiApplication::setQuitOnLastWindowClosed(false);

  QApplication a(argc, argv);

#ifdef Q_OS_LINUX
  if (Utilities::IsWSL()) {
    const QString message = u"Strawberry is not supported when running under the Windows Subsystem for Linux (WSL). Please use the native Windows version instead."_s;
    qLog(Error) << message;
    QMessageBox::critical(nullptr, u"Unsupported environment"_s, message);
    return 1;
  }
#endif

  KDSingleApplication single_app(single_app_name, KDSingleApplication::Option::IncludeUsernameInSocketName);
  if (!single_app.isPrimaryInstance()) {
    if (options.is_empty()) {
      qLog(Info) << "Strawberry is already running - activating existing window (2)";
    }
    if (!single_app.sendMessage(options.Serialize())) {
      qLog(Error) << "Could not send message to primary instance.";
    }
    return 0;
  }

  QThread::currentThread()->setObjectName(u"Main"_s);

  // A settings reset or import chosen in the running application before it restarted, done before anything reads the settings.
  SettingsTransfer::RunPendingAction();

  // Whether this is the first start of Strawberrytag, checked before anything writes settings.
  const bool first_start = !PlayerImporter::TargetHasData();

  if (QGuiApplication::platformName() != "wayland"_L1) {
    QGuiApplication::setWindowIcon(IconLoader::Load(u"strawberry"_s));
  }

#if defined(USE_BUNDLE)
  qLog(Debug) << "Looking for resources in" << QCoreApplication::libraryPaths();
#endif

  GstStartup::Initialize();

  // Gnome on Ubuntu has menu icons disabled by default.  I think that's a bad idea, and makes some menus in Strawberry look confusing.
  QCoreApplication::setAttribute(Qt::AA_DontShowIconsInMenus, false);

  SettingsMigration::Migrate();

  const QString default_style = QApplication::style() ? QApplication::style()->objectName() : QString();
  {
    Settings s;
    s.beginGroup(AppearanceSettings::kSettingsGroup);
    const QString style_name = s.value(AppearanceSettings::kStyle).toString();
    const bool dark_mode = s.value(AppearanceSettings::kDarkMode, false).toBool();
    s.endGroup();
    if (!style_name.isEmpty() && style_name.compare("default"_L1, Qt::CaseInsensitive) != 0) {
      if (!QApplication::setStyle(style_name)) {
        qLog(Error) << "Could not set style" << style_name << "- falling back to default style" << default_style;
        if (!QApplication::setStyle(default_style)) {
          qLog(Error) << "Could not set default style" << default_style;
        }
      }
    }
    if (dark_mode && QApplication::style()) {
      const QString current_style = QApplication::style() ? QApplication::style()->objectName() : QString();
      const bool dark_mode_supported = Utilities::StyleHasDarkModeSupport(current_style);
      if (dark_mode_supported) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
#endif
      }
    }
    if (QApplication::style()) {
      qLog(Debug) << "Style:" << QApplication::style()->objectName();
    }
  }

  // Resources
  Q_INIT_RESOURCE(data);
  Q_INIT_RESOURCE(icons);
#if defined(HAVE_TRANSLATIONS) && !defined(INSTALL_TRANSLATIONS)
  Q_INIT_RESOURCE(translations);
#endif

  IconLoader::Init();

#ifdef HAVE_TRANSLATIONS

  QStringList languages;

  // Load language from command line options
  if (!options.language().isEmpty()) {
    languages << options.language();
  }

  // Load language from settings
  if (languages.isEmpty()) {
    Settings s;
    s.beginGroup(BehaviourSettings::kSettingsGroup);
    const QString language = s.value(BehaviourSettings::kLanguage).toString();
    s.endGroup();
    if (!language.isEmpty()) {
      languages << language;
    }
  }

  // Use system UI languages
  if (languages.isEmpty()) {
#  if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    languages = QLocale::system().uiLanguages(QLocale::TagSeparator::Underscore);
#  else
    const QStringList system_languages = QLocale::system().uiLanguages();
    for (const QString &language : system_languages) {
      QString language_underscore = language;
      language_underscore = language_underscore.replace(u'-', u'_');
      languages << language_underscore;
    }
#  endif
  }

  if (languages.isEmpty()) {
    languages << QLocale::system().name();
  }

  ScopedPtr<Translations> translations = make_unique<Translations>();

#  if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
  QStringList qt_translation_paths = QLibraryInfo::paths(QLibraryInfo::TranslationsPath);
#  else
  QStringList qt_translation_paths = QStringList() << QLibraryInfo::path(QLibraryInfo::TranslationsPath);
#  endif
  qt_translation_paths.removeDuplicates();
  for (const QString &language : as_const(languages)) {
    bool translation_loaded = false;
    for (const QString &translation_path : as_const(qt_translation_paths)) {
      if (translations->LoadTranslation(u"qt"_s, translation_path, language)) {
        translation_loaded = true;
        break;
      }
    }
    if (translation_loaded) {
      break;
    }
  }

  QStringList translation_paths = QStringList() << u":/i18n"_s
                                                << QStringLiteral(TRANSLATIONS_DIR)
                                                << QCoreApplication::applicationDirPath()
                                                << QDir::currentPath();
  translation_paths.removeDuplicates();
  for (const QString &language : as_const(languages)) {
    bool language_loaded = false;
    for (const QString &translation_path : as_const(translation_paths)) {
      if (translations->LoadTranslation(u"strawberry"_s, translation_path, language)) {
        language_loaded = true;
        break;
      }
    }
    if (language_loaded) {
      break;
    }
  }

#  ifdef HAVE_QTSPARKLE
  for (const QString &language : as_const(languages)) {
    if (qtsparkle::LoadTranslations(language)) {
      break;
    }
  }
#  endif  // HAVE_QTSPARKLE

#endif  // HAVE_TRANSLATIONS

  // Import from Strawberry or Clementine: an import chosen before Strawberrytag restarted, one requested with --import-from, or the offer on the first start.
  // This has to be done before the collection database is opened.
  if (ImportDialog::ImportAtStartup(options, first_start)) {
    // Imported settings like the style and language are read before this, start again to use them.
    PlayerImporter::StartAgain();
    return 0;
  }

  Application app;

  const QString database_error = app.database()->startup_error();
  if (!database_error.isEmpty()) {
    QMessageBox::critical(nullptr, u"Tonwerk"_s, database_error);
    app.database()->Close();
    return 1;
  }

  // Network proxy
  QNetworkProxyFactory::setApplicationProxyFactory(NetworkProxyFactory::Instance());

  // Create the tray icon and OSD
  SharedPtr<SystemTrayIcon> tray_icon = make_shared<SystemTrayIcon>();

#if defined(Q_OS_MACOS)
  OSDMac osd(tray_icon, &app);
#elif defined(HAVE_DBUS)
  OSDDBus osd(tray_icon, &app);
#else
  OSDBase osd(tray_icon, &app);
#endif

#ifdef HAVE_MPRIS2
  Mpris2 mpris2(app.player(), app.playlist_manager(), app.current_albumcover_loader());
#endif
#ifdef HAVE_DISCORD_RPC
  DiscordRichPresence discord_rich_presence(app.player(), app.playlist_manager());
#endif

  // Window
  MainWindow w(&app,
               tray_icon,
               &osd,
#ifdef HAVE_DISCORD_RPC
               &discord_rich_presence,
#endif
               options,
               default_style);

#ifdef Q_OS_UNIX
  UnixSignalWatcher unix_signal_watcher;
  unix_signal_watcher.WatchForSignal(SIGTERM);
  QObject::connect(&unix_signal_watcher, &UnixSignalWatcher::UnixSignal, &w, &MainWindow::Exit);
#endif

#if QT_CONFIG(sessionmanager)
  QObject::connect(&a, &QApplication::commitDataRequest, &w, &MainWindow::CommitData, Qt::DirectConnection);
#endif

#ifdef Q_OS_MACOS
  mac::EnableFullScreen(w);
#endif  // Q_OS_MACOS

#ifdef HAVE_MPRIS2
  QObject::connect(&mpris2, &Mpris2::RaiseMainWindow, &w, &MainWindow::Raise);
  QObject::connect(&mpris2, &Mpris2::ExitApplication, &w, &MainWindow::Exit);
#endif
  QObject::connect(&single_app, &KDSingleApplication::messageReceived, &w, QOverload<const QByteArray&>::of(&MainWindow::CommandlineOptionsReceived));

  int ret = QCoreApplication::exec();

  if (PlayerImporter::RestartRequested()) {
    // The import dialog asked to restart, the import is done at the start.
    PlayerImporter::StartAgain();
  }

#if defined(__MINGW32__) && !defined(HAVE_WINPTHREADS)
  // Workaround crash on exit with the GCC win32 threading model (not needed with winpthreads).
  TerminateProcess(GetCurrentProcess(), 0);
#endif

  return ret;

}
