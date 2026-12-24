/*
 * Strawberry Music Player
 * This file was part of Clementine.
 * Copyright 2010, David Sansome <me@davidsansome.com>
 * Copyright 2019-2026, Jonas Kvinge <jonas@jkvinge.net>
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

#include <utility>
#include <algorithm>
#include <memory>
#include <optional>

#include <QCoreApplication>
#include <QtGlobal>
#include <QGuiApplication>
#include <QtConcurrentRun>
#include <QFuture>
#include <QFutureWatcher>
#include <QScreen>
#include <QWidget>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QMimeData>
#include <QSet>
#include <QHash>
#include <QList>
#include <QVariant>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QImage>
#include <QImageWriter>
#include <QPixmap>
#include <QIcon>
#include <QRect>
#include <QFileDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QAbstractButton>
#include <QCheckBox>
#include <QLabel>
#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QSettings>
#include <QtEvents>

#include "constants/filefilterconstants.h"
#include "constants/coverssettings.h"
#include "utilities/strutils.h"
#include "utilities/mimeutils.h"
#include "utilities/coveroptions.h"
#include "utilities/coverutils.h"
#include "utilities/imageutils.h"
#include "utilities/fileutils.h"
#include "dialogs/deleteconfirmationdialog.h"
#include "core/logging.h"
#include "core/song.h"
#include "core/iconloader.h"
#include "core/settings.h"
#include "tagger/taggerclient.h"
#include "collection/collectionbackend.h"
#include "streaming/streamingservices.h"
#include "streaming/streamingservice.h"
#include "albumcoverchoicecontroller.h"
#include "albumcoverfetcher.h"
#include "albumcoverloader.h"
#include "albumcoversearcher.h"
#include "albumcoverimageresult.h"
#include "animatedcoverdialog.h"
#include "coverfromurldialog.h"
#include "tagtable/plaintextmessagebox.h"
#include "currentalbumcoverloader.h"

using std::make_shared;
using namespace Qt::Literals::StringLiterals;


AlbumCoverChoiceController::AlbumCoverChoiceController(QWidget *parent)
    : QWidget(parent),
      cover_searcher_(nullptr),
      cover_fetcher_(nullptr),
      save_file_dialog_(nullptr),
      cover_from_url_dialog_(nullptr),
      cover_from_file_(nullptr),
      cover_to_file_(nullptr),
      cover_from_url_(nullptr),
      search_for_cover_(nullptr),
      separator1_(nullptr),
      unset_cover_(nullptr),
      delete_cover_(nullptr),
      clear_cover_(nullptr),
      separator2_(nullptr),
      show_cover_(nullptr),
      search_cover_auto_(nullptr),
      save_embedded_cover_override_(false),
      embed_automatic_cover_question_id_(0) {

  cover_from_file_ = new QAction(IconLoader::Load(u"document-open"_s), tr("Load cover from disk..."), this);
  cover_to_file_ = new QAction(IconLoader::Load(u"document-save"_s), tr("Save cover to disk..."), this);
  cover_from_url_ = new QAction(IconLoader::Load(u"download"_s), tr("Load cover from URL..."), this);
  search_for_cover_ = new QAction(IconLoader::Load(u"search"_s), tr("Search for album covers..."), this);
  unset_cover_ = new QAction(IconLoader::Load(u"list-remove"_s), tr("Unset cover"), this);
  delete_cover_ = new QAction(IconLoader::Load(u"list-remove"_s), tr("Delete cover"), this);
  clear_cover_ = new QAction(IconLoader::Load(u"list-remove"_s), tr("Clear cover"), this);
  separator1_ = new QAction(this);
  separator1_->setSeparator(true);
  show_cover_ = new QAction(IconLoader::Load(u"zoom-in"_s), tr("Show fullsize..."), this);

  search_cover_auto_ = new QAction(tr("Search automatically"), this);
  search_cover_auto_->setCheckable(true);
  search_cover_auto_->setChecked(false);

  separator2_ = new QAction(this);
  separator2_->setSeparator(true);

  ReloadSettings();

}

AlbumCoverChoiceController::~AlbumCoverChoiceController() = default;

void AlbumCoverChoiceController::Init(const SharedPtr<NetworkAccessManager> network,
                                      const SharedPtr<TaggerClient> tagger_client,
                                      const SharedPtr<CollectionBackend> collection_backend,
                                      const SharedPtr<AlbumCoverLoader> albumcover_loader,
                                      const SharedPtr<CurrentAlbumCoverLoader> current_albumcover_loader,
                                      const SharedPtr<CoverProviders> cover_providers,
                                      const SharedPtr<StreamingServices> streaming_services) {

  network_ = network;
  tagger_client_ = tagger_client;
  collection_backend_ = collection_backend;
  current_albumcover_loader_ = current_albumcover_loader;
  streaming_services_ = streaming_services;

  cover_fetcher_ = new AlbumCoverFetcher(cover_providers, network, this);
  cover_searcher_ = new AlbumCoverSearcher(QIcon(u":/pictures/cdcase.png"_s), albumcover_loader, this);
  cover_searcher_->Init(cover_fetcher_);

  QObject::connect(cover_fetcher_, &AlbumCoverFetcher::AlbumCoverFetched, this, &AlbumCoverChoiceController::AlbumCoverFetched);

}

void AlbumCoverChoiceController::ReloadSettings() {

  Settings s;
  s.beginGroup(CoversSettings::kSettingsGroup);
  cover_options_.cover_type = static_cast<CoverOptions::CoverType>(s.value(CoversSettings::kSaveType, static_cast<int>(CoverOptions::CoverType::Embedded)).toInt());
  cover_options_.cover_filename = static_cast<CoverOptions::CoverFilename>(s.value(CoversSettings::kSaveFilename, static_cast<int>(CoverOptions::CoverFilename::Pattern)).toInt());
  cover_options_.cover_pattern = s.value(CoversSettings::kSavePattern, QLatin1String(CoversSettings::kDefaultSavePattern)).toString();
  cover_options_.cover_overwrite = s.value(CoversSettings::kSaveOverwrite, CoversSettings::kDefaultSaveOverwrite).toBool();
  cover_options_.cover_lowercase = s.value(CoversSettings::kSaveLowercase, CoversSettings::kDefaultSaveLowercase).toBool();
  cover_options_.cover_replace_spaces = s.value(CoversSettings::kSaveReplaceSpaces, CoversSettings::kDefaultSaveReplaceSpaces).toBool();
  s.endGroup();
  CoverUtils::LoadSaveFormat(&cover_options_.cover_format, &cover_options_.cover_quality);

  cover_types_ = AlbumCoverLoaderOptions::LoadTypes();

}

QList<QAction*> AlbumCoverChoiceController::GetAllActions() {

  return QList<QAction*>() << show_cover_
                           << cover_to_file_
                           << separator1_
                           << cover_from_file_
                           << cover_from_url_
                           << search_for_cover_
                           << separator2_
                           << unset_cover_
                           << clear_cover_
                           << delete_cover_;

}

AlbumCoverImageResult AlbumCoverChoiceController::LoadImageFromFile(Song &song) {

  if (!song.url().isValid() || !song.url().isLocalFile()) {
    return AlbumCoverImageResult();
  }

  QString cover_file = QFileDialog::getOpenFileName(this, tr("Load cover from disk"), GetInitialPathForFileDialog(song, QString()), QCoreApplication::translate("FileFilter", kLoadImageFileFilter) + u";;"_s + QCoreApplication::translate("FileFilter", kAllFilesFilterSpec));
  if (cover_file.isEmpty()) return AlbumCoverImageResult();

  QFile file(cover_file);
  if (!file.open(QIODevice::ReadOnly)) {
    qLog(Error) << "Failed to open cover file" << cover_file << "for reading:" << file.errorString();
    Q_EMIT Error(tr("Failed to open cover file %1 for reading: %2").arg(cover_file, file.errorString()));
    return AlbumCoverImageResult();
  }
  AlbumCoverImageResult result;
  result.image_data = file.readAll();
  file.close();
  if (result.image_data.isEmpty()) {
    qLog(Error) << "Cover file" << cover_file << "is empty.";
    Q_EMIT Error(tr("Cover file %1 is empty.").arg(cover_file));
    return AlbumCoverImageResult();
  }

  if (result.image.loadFromData(result.image_data)) {
    result.cover_url = QUrl::fromLocalFile(cover_file);
    result.mime_type = Utilities::MimeTypeFromData(result.image_data);
  }

  return result;

}

QUrl AlbumCoverChoiceController::LoadCoverFromFile(Song &song) {

  if (!song.url().isValid() || !song.url().isLocalFile() || song.effective_albumartist().isEmpty() || song.album().isEmpty()) return QUrl();

  QString cover_file = QFileDialog::getOpenFileName(this, tr("Load cover from disk"), GetInitialPathForFileDialog(song, QString()), QCoreApplication::translate("FileFilter", kLoadImageFileFilter) + u";;"_s + QCoreApplication::translate("FileFilter", kAllFilesFilterSpec));
  if (cover_file.isEmpty() || QImage(cover_file).isNull()) return QUrl();

  switch (get_save_album_cover_type()) {
    case CoverOptions::CoverType::Embedded:
      if (song.save_embedded_cover_supported()) {
        SaveCoverEmbeddedToCollectionSongs(song, cover_file);
        return QUrl();
      }
      [[fallthrough]];
    case CoverOptions::CoverType::Cache:
    case CoverOptions::CoverType::Album:{
      const QUrl cover_url = QUrl::fromLocalFile(cover_file);
      SaveArtManualToSong(song, cover_url);
      return cover_url;
    }
  }

  return QUrl();

}

void AlbumCoverChoiceController::SaveCoverToFileManual(const Song &song, const AlbumCoverImageResult &result) {

  const QString initial_file_name = QLatin1Char('/') + CoverUtils::AlbumCoverFilename(song.effective_albumartist(), song.effective_album().isEmpty() ? tr("unknown") : song.effective_album(), cover_options_.cover_format);

  QString save_filename = QFileDialog::getSaveFileName(this, tr("Save album cover"), GetInitialPathForFileDialog(song, initial_file_name), QCoreApplication::translate("FileFilter", kSaveImageFileFilter) + u";;"_s + QCoreApplication::translate("FileFilter", kAllFilesFilterSpec));

  if (save_filename.isEmpty()) return;

  SaveCoverToChosenFile(save_filename, result);

}

bool AlbumCoverChoiceController::SaveCoverToChosenFile(const QString &filename, const AlbumCoverImageResult &result) {

  QString save_filename = filename;
  QFileInfo fileinfo(save_filename);
  if (fileinfo.suffix().isEmpty()) {
    save_filename.append(QLatin1Char('.') + cover_options_.cover_format);
    fileinfo.setFile(save_filename);
    // The file dialog only asked about overwriting the file without the extension.
    if (fileinfo.exists()) {
      const QMessageBox::StandardButton button = PlainTextMessageBox::Question(this, tr("Save album cover"), tr("The file %1 already exists. Do you want to replace it?").arg(fileinfo.fileName()), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
      if (button != QMessageBox::Yes) return false;
    }
  }

  // The image format is chosen by the file extension, JPEG is used when that format can't be written, the file is kept, since the file dialog asked about overwriting it.
  const QByteArray suffix = fileinfo.suffix().toUtf8().toLower();
  const QByteArray format = QImageWriter::supportedImageFormats().contains(suffix) ? suffix : QByteArray("jpg");

  // Data already in the format of the file is written as it is.
  const QString data_format = ImageUtils::CoverImageFormatFromMimeType(result.mime_type);
  if (!result.image_data.isEmpty() && !data_format.isEmpty() && data_format == ImageUtils::CoverImageFormatFromMimeType(ImageUtils::CoverImageFormatMimeType(QString::fromLatin1(format)))) {
    QSaveFile file(save_filename);
    if (!file.open(QIODevice::WriteOnly)) {
      qLog(Error) << "Failed to open cover file" << save_filename << "for writing:" << file.errorString();
      Q_EMIT Error(tr("Failed to open cover file %1 for writing: %2").arg(save_filename, file.errorString()));
      return false;
    }
    // A short write is a failure too, QSaveFile discards the file if it is not committed, so an existing file is not left truncated.
    if (file.write(result.image_data) != result.image_data.size() || !file.commit()) {
      qLog(Error) << "Failed writing cover to file" << save_filename << file.errorString();
      Q_EMIT Error(tr("Failed writing cover to file %1: %2").arg(save_filename, file.errorString()));
      return false;
    }
    return true;
  }

  QImage image = result.image;
  if (image.isNull() && !result.image_data.isEmpty()) {
    image.loadFromData(result.image_data);
  }
  if (!image.save(save_filename, format.constData(), cover_options_.cover_quality)) {
    qLog(Error) << "Failed writing cover to file" << save_filename;
    Q_EMIT Error(tr("Failed writing cover to file %1.").arg(save_filename));
    return false;
  }

  return true;

}

QString AlbumCoverChoiceController::GetInitialPathForFileDialog(const Song &song, const QString &filename) {

  // Art automatic is first to show user which cover the album may be using now;
  // The song is using it if there's no manual path but we cannot use manual path here because it can contain cached paths
  if (song.art_automatic_is_valid()) {
    return song.art_automatic().toLocalFile();
  }

  // If no automatic art, start in the song's folder
  if (!song.url().isEmpty() && song.url().isValid() && song.url().isLocalFile() && song.url().toLocalFile().contains(u'/')) {
    return song.url().toLocalFile().section(u'/', 0, -2) + filename;
  }

  return QDir::home().absolutePath() + filename;

}

void AlbumCoverChoiceController::LoadCoverFromURL(Song &song) {

  if (!song.url().isValid() || !song.url().isLocalFile() || song.effective_albumartist().isEmpty() || song.album().isEmpty()) return;

  const AlbumCoverImageResult result = LoadImageFromURL();
  if (!result.image.isNull()) {
    SaveCoverAutomatic(song, result);
  }

}

AlbumCoverImageResult AlbumCoverChoiceController::LoadImageFromURL() {

  if (!cover_from_url_dialog_) { cover_from_url_dialog_ = new CoverFromURLDialog(network_, this); }

  return cover_from_url_dialog_->Exec();

}

void AlbumCoverChoiceController::SearchForCover(Song &song) {

  if (!song.url().isValid() || !song.url().isLocalFile() || song.effective_albumartist().isEmpty() || song.album().isEmpty()) return;

  // Get something sensible to stick in the search box
  AlbumCoverImageResult result = SearchForImage(song);
  if (result.is_valid()) {
    SaveCoverAutomatic(song, result);
  }

}

AlbumCoverImageResult AlbumCoverChoiceController::SearchForImage(Song &song) {

  if (!song.url().isValid() || !song.url().isLocalFile() || song.effective_albumartist().isEmpty() || song.album().isEmpty()) return AlbumCoverImageResult();

  QString album = song.effective_album();
  album = Song::AlbumRemoveDiscMisc(album);

  // Get something sensible to stick in the search box
  return cover_searcher_->Exec(song.effective_albumartist(), album);

}

void AlbumCoverChoiceController::UnsetCover(Song &song) {

  if (!song.url().isValid() || !song.url().isLocalFile() || song.effective_albumartist().isEmpty() || song.album().isEmpty()) return;

  UnsetAlbumCoverForSong(song);

}

void AlbumCoverChoiceController::ClearCover(Song &song) {

  if (!song.url().isValid() || !song.url().isLocalFile() || song.effective_albumartist().isEmpty() || song.album().isEmpty()) return;

  ClearAlbumCoverForSong(song);

}

bool AlbumCoverChoiceController::DeleteCover(Song &song, const bool unset, const ConfirmedCoverFiles &confirmed_files) {

  if (!song.url().isValid() || !song.url().isLocalFile() || song.effective_albumartist().isEmpty() || song.album().isEmpty()) return false;

  if (!CanDeleteCovers(SongList() << song, confirmed_files)) return false;

  if (song.art_embedded() && song.save_embedded_cover_supported()) {
    SaveCoverEmbeddedToCollectionSongs(song, AlbumCoverImageResult());
  }

  bool success = true;

  if (DeleteCoverFile(song.source(), song.art_automatic(), confirmed_files)) {
    song.clear_art_automatic();
  }
  else {
    success = false;
  }

  if (DeleteCoverFile(song.source(), song.art_manual(), confirmed_files)) {
    song.clear_art_manual();
  }
  else {
    success = false;
  }

  if (success) {
    if (unset) UnsetCover(song);
    else ClearCover(song);
  }

  return success;

}

bool AlbumCoverChoiceController::IsInCoverCache(const Song::Source source, const QString &filename) {

  // The canonical path is empty when the cache directory doesn't exist, then every file would be in the cache.
  const QString cache_dir = QDir(Song::ImageCacheDir(source)).canonicalPath();
  if (cache_dir.isEmpty()) return false;

  // The canonical path of the directory, so a cache file through a symbolic link to the cache directory is handled as a cache file.
  // The filename itself is kept, since deleting a symbolic link deletes the link, not the file it links to.
  const QFileInfo fileinfo(filename);
  const QString canonical_filename = QDir(fileinfo.path()).canonicalPath() + u'/' + fileinfo.fileName();

#ifdef Q_OS_WIN
  constexpr Qt::CaseSensitivity case_sensitivity = Qt::CaseInsensitive;
#else
  constexpr Qt::CaseSensitivity case_sensitivity = Qt::CaseSensitive;
#endif

  return canonical_filename.startsWith(cache_dir + u'/', case_sensitivity);

}

QStringList AlbumCoverChoiceController::CoverFilesOutsideCache(const SongList &songs) {

  QStringList filenames;
  for (const Song &song : songs) {
    for (const QUrl &url : {song.art_automatic(), song.art_manual()}) {
      if (!url.isValid() || !url.isLocalFile()) continue;
      const QString filename = url.toLocalFile();
      if (!QFile::exists(filename) || filenames.contains(filename) || IsInCoverCache(song.source(), filename)) continue;
      filenames << filename;
    }
  }

  return filenames;

}

bool AlbumCoverChoiceController::CanDeleteCoverFile(const Song::Source source, const QString &filename, const ConfirmedCoverFiles &confirmed_files) {

  // The cache is checked first, since checking the confirmed files reads the file.
  return IsInCoverCache(source, filename) || confirmed_files.contains(filename);

}

bool AlbumCoverChoiceController::DeleteCoverFile(const Song::Source source, const QUrl &url, const ConfirmedCoverFiles &confirmed_files) {

  if (!url.isValid() || !url.isLocalFile()) return true;

  const QString filename = url.toLocalFile();
  QFile file(filename);
  if (!file.exists()) return true;

  // The file can still change after DeleteCover() checked it, then it's kept, and the cover is not cleared.
  if (!CanDeleteCoverFile(source, filename, confirmed_files)) {
    qLog(Warning) << "Not deleting cover file" << filename << "which the user did not confirm deleting, or which changed since";
    return false;
  }

  if (!file.remove()) {
    qLog(Error) << "Failed to delete cover file" << filename << file.errorString();
    Q_EMIT Error(tr("Failed to delete cover file %1: %2").arg(filename, file.errorString()));
    return false;
  }

  return true;

}

bool AlbumCoverChoiceController::CanDeleteCovers(const SongList &songs, const ConfirmedCoverFiles &confirmed_files) {

  QList<std::pair<Song, ConfirmedCoverFiles>> songs_confirmed_files;
  songs_confirmed_files.reserve(songs.count());
  for (const Song &song : songs) {
    songs_confirmed_files << std::make_pair(song, confirmed_files);
  }

  return CanDeleteCovers(songs_confirmed_files);

}

bool AlbumCoverChoiceController::CanDeleteCovers(const QList<std::pair<Song, ConfirmedCoverFiles>> &songs) {

  // A cover file which changed since the user confirmed deleting it is another cover, like a cover saved to the same file while the user was asked.
  // The hash of the content of each file is only computed once, songs can share a large cover file.
  QHash<QString, QByteArray> content_hashes;
  for (const std::pair<Song, ConfirmedCoverFiles> &song_confirmed_files : songs) {
    const Song &song = song_confirmed_files.first;
    for (const QUrl &url : {song.art_automatic(), song.art_manual()}) {
      if (!url.isValid() || !url.isLocalFile()) continue;
      const QString filename = url.toLocalFile();
      if (!QFile::exists(filename) || IsInCoverCache(song.source(), filename)) continue;
      if (!content_hashes.contains(filename)) {
        content_hashes.insert(filename, ConfirmedCoverFiles::ContentHash(filename));
      }
      if (!song_confirmed_files.second.contains(filename, content_hashes.value(filename))) {
        qLog(Warning) << "Not deleting the cover, the cover file" << filename << "was not confirmed for deleting, or it changed since";
        Q_EMIT Error(tr("The cover was not deleted, the cover file %1 changed since you confirmed deleting it.").arg(filename));
        return false;
      }
    }
  }

  return true;

}

std::optional<ConfirmedCoverFiles> AlbumCoverChoiceController::ConfirmDeleteCover(const SongList &songs) {

  const QStringList filenames = CoverFilesOutsideCache(songs);
  // The files are recorded before asking, so a file changed while the user is asked is not deleted.
  const ConfirmedCoverFiles confirmed_files(filenames);
  if (!filenames.isEmpty() && DeleteConfirmationDialog::warning(filenames, this) != QDialogButtonBox::Yes) {
    return std::nullopt;
  }

  return confirmed_files;

}

void AlbumCoverChoiceController::ShowCover(const Song &song, const QImage &image) {

  if (!image.isNull()) {
    QPixmap pixmap = QPixmap::fromImage(image);
    if (!pixmap.isNull()) {
      pixmap.setDevicePixelRatio(devicePixelRatioF());
      ShowCover(song, pixmap);
      return;
    }
  }

  for (const AlbumCoverLoaderOptions::Type type : std::as_const(cover_types_)) {
    switch (type) {
      case AlbumCoverLoaderOptions::Type::Unset:{
        if (song.art_unset()) {
          return;
        }
        break;
      }
      case AlbumCoverLoaderOptions::Type::Manual:{
        QPixmap pixmap;
        if (song.art_manual_is_valid() && song.art_manual().isLocalFile() && pixmap.load(song.art_manual().toLocalFile())) {
          pixmap.setDevicePixelRatio(devicePixelRatioF());
          ShowCover(song, pixmap);
          return;
        }
        break;
      }
      case AlbumCoverLoaderOptions::Type::Embedded:{
        if (song.art_embedded() && !song.url().isEmpty() && song.url().isValid() && song.url().isLocalFile()) {
          QImage image_embedded_cover;
          const TaggerResult result = tagger_client_->LoadCoverImageBlocking(song.url().toLocalFile(), image_embedded_cover);
          if (result.success() && !image_embedded_cover.isNull()) {
            QPixmap pixmap = QPixmap::fromImage(image_embedded_cover);
            if (!pixmap.isNull()) {
              pixmap.setDevicePixelRatio(devicePixelRatioF());
              ShowCover(song, pixmap);
              return;
            }
          }
        }
        break;
      }
      case AlbumCoverLoaderOptions::Type::Automatic:{
        QPixmap pixmap;
        if (song.art_automatic_is_valid() && song.art_automatic().isLocalFile() && pixmap.load(song.art_automatic().toLocalFile())) {
          pixmap.setDevicePixelRatio(devicePixelRatioF());
          ShowCover(song, pixmap);
          return;
        }
        break;
      }
    }
  }

}

void AlbumCoverChoiceController::ShowCover(const Song &song, const QPixmap &pixmap) {

  QDialog *dialog = new QDialog(this);
  dialog->setAttribute(Qt::WA_DeleteOnClose, true);

  // Use Artist - Album as the window title
  QString title_text(song.effective_albumartist());
  if (!song.effective_album().isEmpty()) title_text += " - "_L1 + song.effective_album();

  QLabel *label = new QLabel(dialog);
  label->setPixmap(pixmap);

  // Add (WxHpx) to the title before possibly resizing
  title_text += QLatin1String(" (") + QString::number(pixmap.width()) + QLatin1Char('x') + QString::number(pixmap.height()) + "px)"_L1;

  // If the cover is larger than the screen, resize the window 85% seems to be enough to account for title bar and taskbar etc.
  QScreen *screen = this->screen();
  QRect screenGeometry = screen->availableGeometry();
  int desktop_height = screenGeometry.height();
  int desktop_width = screenGeometry.width();

  // Resize differently if monitor is in portrait mode
  if (desktop_width < desktop_height) {
    const int new_width = static_cast<int>(static_cast<double>(desktop_width) * 0.95);
    if (new_width < pixmap.width()) {
      label->setPixmap(pixmap.scaledToWidth(static_cast<int>(new_width * pixmap.devicePixelRatioF()), Qt::SmoothTransformation));
    }
  }
  else {
    const int new_height = static_cast<int>(static_cast<double>(desktop_height) * 0.85);
    if (new_height < pixmap.height()) {
      label->setPixmap(pixmap.scaledToHeight(static_cast<int>(new_height * pixmap.devicePixelRatioF()), Qt::SmoothTransformation));
    }
  }

  dialog->setWindowTitle(title_text);
  dialog->setFixedSize(label->pixmap(Qt::ReturnByValue).size() / pixmap.devicePixelRatioF());
  dialog->show();

}

quint64 AlbumCoverChoiceController::SearchCoverAutomatically(const Song &song) {

  // Two searches for the same album would both save the cover, the second one with another filename, since the cover is not overwritten.
  // Songs without an album are searched for by the title, so only songs with the same title share the search.
  for (QMap<quint64, SongList>::iterator it = cover_fetching_tasks_.begin(); it != cover_fetching_tasks_.end(); ++it) {
    const Song &searched_song = it.value().first();
    if (searched_song.source() == song.source() && searched_song.effective_albumartist() == song.effective_albumartist() && searched_song.album() == song.album() && (!song.album().isEmpty() || searched_song.title() == song.title())) {
      it.value() << song;
      return it.key();
    }
  }

  const quint64 id = cover_fetcher_->FetchAlbumCover(song.effective_albumartist(), song.album(), song.title(), true);

  cover_fetching_tasks_.insert(id, SongList() << song);

  return id;

}

void AlbumCoverChoiceController::AlbumCoverFetched(const quint64 id, const AlbumCoverImageResult &result, const CoverSearchStatistics &statistics) {

  Q_UNUSED(statistics);

  const SongList songs = cover_fetching_tasks_.take(id);

  if (result.is_valid()) {
    // The cover is found by artist and album, which can be the wrong cover, so the user is asked before it's embedded in the files.
    if (AutomaticCoverEmbeds(songs) && AskBeforeEmbeddingAutomaticCover()) {
      ConfirmEmbeddingAutomaticCover(songs, result);
    }
    else {
      SaveAutomaticCover(songs, result, AutomaticCoverSave::Embed);
    }
  }

  Q_EMIT AutomaticCoverSearchDone();

}

bool AlbumCoverChoiceController::AutomaticCoverEmbeds(const SongList &songs) const {

  if (get_save_album_cover_type() != CoverOptions::CoverType::Embedded) return false;

  return std::any_of(songs.begin(), songs.end(), [](const Song &song) { return song.save_embedded_cover_supported(); });

}

bool AlbumCoverChoiceController::AskBeforeEmbeddingAutomaticCover() {

  Settings s;
  s.beginGroup(CoversSettings::kSettingsGroup);
  const bool ask = s.value(CoversSettings::kAskEmbedAutomaticCover, CoversSettings::kDefaultAskEmbedAutomaticCover).toBool();
  s.endGroup();

  return ask;

}

void AlbumCoverChoiceController::SaveAutomaticCover(SongList songs, const AlbumCoverImageResult &result, const AutomaticCoverSave save) {

  if (save == AutomaticCoverSave::None || !result.is_valid()) return;

  // The cover is saved once for each destination, and set for the other songs with the same destination, songs of the album in another directory get their own cover file when the cover is saved in the album directory.
  // The cover of collection songs is embedded in all files of the album at once, the cover of other songs is embedded in each file.
  // Without embedding, the cover is saved in the cache directory when the save type is embedded, like for songs which can't have an embedded cover.
  // An animated cover can't be embedded in all files, the user is asked once for all the songs, for collection songs when the songs of the album are loaded.
  bool animated_cover_confirmed = false;
  if (save == AutomaticCoverSave::Embed && get_save_album_cover_type() == CoverOptions::CoverType::Embedded && std::any_of(songs.cbegin(), songs.cend(), [](const Song &song) { return song.source() != Song::Source::Collection && AnimatedCoverDialog::SongLosesAnimation(song); }) && ImageUtils::AnimationLostInMP4(result.image_data)) {
    switch (AnimatedCoverDialog::Ask(this)) {
      case AnimatedCoverDialog::Answer::StillImage:
        animated_cover_confirmed = true;
        break;
      case AnimatedCoverDialog::Answer::File:
        SetAnimatedCoverFile(songs, result);
        return;
      case AnimatedCoverDialog::Answer::Cancel:
        return;
    }
  }

  QMap<QString, QUrl> cover_urls;
  QSet<QUrl> embedded_urls;
  bool collection_embedded = false;
  for (Song &song : songs) {
    if (save == AutomaticCoverSave::Embed && get_save_album_cover_type() == CoverOptions::CoverType::Embedded && song.save_embedded_cover_supported()) {
      if (song.source() == Song::Source::Collection ? collection_embedded : embedded_urls.contains(song.url())) continue;
      if (song.source() == Song::Source::Collection) {
        collection_embedded = true;
      }
      else {
        embedded_urls.insert(song.url());
      }
      if (animated_cover_confirmed) {
        SaveCoverEmbeddedToSong(song, QString(), result.image_data, result.mime_type);
        continue;
      }
      SaveCoverEmbeddedToCollectionSongs(song, result);
      continue;
    }
    const QString cover_filepath = CoverUtils::CoverFilePath(cover_options_, song.source(), song.effective_albumartist(), song.effective_album(), song.album_id(), QFileInfo(song.url().toLocalFile()).path(), result.cover_url, cover_options_.cover_format);
    if (!cover_urls.contains(cover_filepath)) {
      cover_urls.insert(cover_filepath, SaveCoverToFileAutomatic(song, result));
    }
    const QUrl cover_url = cover_urls.value(cover_filepath);
    if (!cover_url.isEmpty()) SaveArtManualToSong(song, cover_url);
  }

}

void AlbumCoverChoiceController::ConfirmEmbeddingAutomaticCover(const SongList &songs, const AlbumCoverImageResult &result) {

  const quint64 question_id = ++embed_automatic_cover_question_id_;

  // A question which is still open is for a song which was played before, it's dropped without saving the cover, the cover is searched for again when a song of that album is played.
  if (embed_automatic_cover_question_) {
    QObject::disconnect(embed_automatic_cover_question_, nullptr, this, nullptr);
    embed_automatic_cover_question_->close();
    embed_automatic_cover_question_ = nullptr;
  }

  // The cover of collection songs is embedded in all files of the album, which are counted first, other songs only get the cover embedded in their own file.
  QSet<QUrl> urls;
  const Song *collection_song = nullptr;
  for (const Song &song : songs) {
    if (!song.save_embedded_cover_supported()) continue;
    if (song.source() == Song::Source::Collection) {
      collection_song = &song;
    }
    else {
      urls.insert(song.url());
    }
  }

  if (!collection_song || !collection_backend_) {
    ShowEmbedAutomaticCoverQuestion(songs, result, urls.count());
    return;
  }

  QFuture<SongList> future = QtConcurrent::run([collection_backend = collection_backend_, effective_albumartist = collection_song->effective_albumartist(), effective_album = collection_song->effective_album()]() {
    const SongList album_songs = collection_backend->GetAlbumSongs(effective_albumartist, effective_album);
    // This is done in a concurrent thread so close the unique DB connection.
    collection_backend->Close();
    return album_songs;
  });
  QFutureWatcher<SongList> *watcher = new QFutureWatcher<SongList>(this);
  QObject::connect(watcher, &QFutureWatcher<SongList>::finished, this, [this, watcher, question_id, songs, result, urls]() mutable {
    const SongList album_songs = watcher->result();
    watcher->deleteLater();
    // Another cover was found while the files were counted, the question is only asked for the newest cover.
    if (question_id != embed_automatic_cover_question_id_) return;
    for (const Song &album_song : album_songs) {
      urls.insert(album_song.url());
    }
    ShowEmbedAutomaticCoverQuestion(songs, result, urls.count());
  });
  watcher->setFuture(future);

}

void AlbumCoverChoiceController::ShowEmbedAutomaticCoverQuestion(const SongList &songs, const AlbumCoverImageResult &result, const qsizetype file_count) {

  if (songs.isEmpty()) return;

  const Song &song = songs.first();
  const QString album = song.effective_album().isEmpty() ? song.title() : song.effective_album();

  // The question is not modal, so playback can be controlled while it's open, and the text is plain text, since the album and the artist come from the tags.
  QMessageBox *question = new QMessageBox(QMessageBox::Question, tr("Embed cover found automatically"), QString(), QMessageBox::NoButton, this);
  question->setObjectName(u"embed_automatic_cover_question"_s);
  question->setAttribute(Qt::WA_DeleteOnClose);
  question->setWindowModality(Qt::NonModal);
  question->setTextFormat(Qt::PlainText);
  question->setText(tr("A cover was found automatically for the album \"%1\" by %2, it can be the wrong cover.\n\nEmbed it in %n file(s)?", nullptr, static_cast<int>(file_count)).arg(album, song.effective_albumartist()));

  const QImage image = result.image.isNull() ? QImage::fromData(result.image_data) : result.image;
  if (!image.isNull()) {
    QPixmap pixmap = QPixmap::fromImage(image.scaled(QSize(200, 200) * question->devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    pixmap.setDevicePixelRatio(question->devicePixelRatioF());
    question->setIconPixmap(pixmap);
  }

  QPushButton *button_embed = question->addButton(tr("Embed"), QMessageBox::AcceptRole);
  QPushButton *button_file = question->addButton(tr("Save without embedding"), QMessageBox::ActionRole);
  button_file->setToolTip(tr("Saves the cover in the cover cache and uses it for the album, without changing the files."));
  QPushButton *button_none = question->addButton(tr("Don't save"), QMessageBox::RejectRole);
  // Not saving is the default, so pressing Enter while typing elsewhere doesn't change the files.
  question->setDefaultButton(button_none);
  question->setEscapeButton(button_none);
  question->setCheckBox(new QCheckBox(tr("Always embed covers found automatically without asking"), question));

  QObject::connect(question, &QMessageBox::finished, this, [this, question, button_embed, button_file, songs, result]() {
    const QAbstractButton *clicked_button = question->clickedButton();
    AutomaticCoverSave save = AutomaticCoverSave::None;
    if (clicked_button == button_embed) {
      save = AutomaticCoverSave::Embed;
      if (question->checkBox() && question->checkBox()->isChecked()) {
        Settings s;
        s.beginGroup(CoversSettings::kSettingsGroup);
        s.setValue(CoversSettings::kAskEmbedAutomaticCover, false);
        s.endGroup();
      }
    }
    else if (clicked_button == button_file) {
      save = AutomaticCoverSave::File;
    }
    SaveAutomaticCover(songs, result, save);
  });

  embed_automatic_cover_question_ = question;
  question->show();

}

void AlbumCoverChoiceController::SaveArtEmbeddedToSong(Song &song, const bool art_embedded, const QList<QUrl> &urls) {

  if (!song.is_valid()) return;

  song.set_art_embedded(art_embedded);
  // Removing the embedded cover when the cover is unset should not reset art_unset.
  if (art_embedded) {
    song.set_art_unset(false);
  }

  if (song.source() == Song::Source::Collection) {
    // With the URLs of the files the cover was saved to, only the songs in those files are updated, instead of all the songs of the album.
    if (urls.isEmpty()) {
      collection_backend_->UpdateEmbeddedAlbumArtAsync(song.effective_albumartist(), song.album(), art_embedded);
    }
    else {
      collection_backend_->UpdateEmbeddedAlbumArtByUrlsAsync(urls, art_embedded);
    }
  }

  // The embedded cover is only removed when deleting the cover, which already reloads the current cover with the cover cleared or unset.
  // The song here was copied before that, so reloading it would restore the deleted cover state.
  if (art_embedded && song == current_albumcover_loader_->last_song()) {
    current_albumcover_loader_->LoadAlbumCover(song);
  }

}

void AlbumCoverChoiceController::SaveArtManualToSong(Song &song, const QUrl &art_manual) {

  if (!song.is_valid()) return;

  song.set_art_manual(art_manual);
  song.set_art_unset(false);

  // Update the backends.
  switch (song.source()) {
    case Song::Source::Collection:
      collection_backend_->UpdateManualAlbumArtAsync(song.effective_albumartist(), song.album(), art_manual);
      break;
    case Song::Source::LocalFile:
    case Song::Source::CDDA:
    case Song::Source::Device:
    case Song::Source::Stream:
    case Song::Source::RadioParadise:
    case Song::Source::SomaFM:
    case Song::Source::RadioBrowser:
    case Song::Source::Unknown:
      break;
    case Song::Source::Subsonic:
    case Song::Source::Plex:
    case Song::Source::Tidal:
    case Song::Source::Spotify:
    case Song::Source::Qobuz:
    case Song::Source::Jellyfin:
      StreamingServicePtr service = streaming_services_->ServiceBySource(song.source());
      if (!service) break;
      if (service->artists_collection_backend()) {
        service->artists_collection_backend()->UpdateManualAlbumArtAsync(song.effective_albumartist(), song.album(), art_manual);
      }
      if (service->albums_collection_backend()) {
        service->albums_collection_backend()->UpdateManualAlbumArtAsync(song.effective_albumartist(), song.album(), art_manual);
      }
      if (service->songs_collection_backend()) {
        service->songs_collection_backend()->UpdateManualAlbumArtAsync(song.effective_albumartist(), song.album(), art_manual);
      }
      break;
  }

  if (song == current_albumcover_loader_->last_song()) {
    current_albumcover_loader_->LoadAlbumCover(song);
  }

}

void AlbumCoverChoiceController::ClearAlbumCoverForSong(Song &song) {

  if (!song.is_valid()) return;

  song.set_art_unset(false);
  song.set_art_embedded(false);
  song.clear_art_automatic();
  song.clear_art_manual();

  if (song.source() == Song::Source::Collection) {
    collection_backend_->ClearAlbumArtAsync(song.effective_albumartist(), song.album(), false);
  }

  LoadCurrentAlbumCover(song);

}

void AlbumCoverChoiceController::UnsetAlbumCoverForSong(Song &song) {

  if (!song.is_valid()) return;

  song.set_art_unset(true);
  song.set_art_embedded(false);
  song.clear_art_manual();
  song.clear_art_automatic();

  if (song.source() == Song::Source::Collection) {
    collection_backend_->UnsetAlbumArtAsync(song.effective_albumartist(), song.album());
  }

  LoadCurrentAlbumCover(song);

}

void AlbumCoverChoiceController::LoadCurrentAlbumCover(const Song &song) {

  const Song &current_song = current_albumcover_loader_->last_song();

  if (song == current_song) {
    current_albumcover_loader_->LoadAlbumCover(song);
    return;
  }

  // The cover is changed for the whole album in the collection, so also reload it when another song from the album is the current song, like when the cover is changed from the album cover manager.
  if (song.source() == Song::Source::Collection && current_song.is_valid() && current_song.source() == song.source() && current_song.effective_albumartist() == song.effective_albumartist() && current_song.album() == song.album()) {
    Song album_song = current_song;
    album_song.set_art_unset(song.art_unset());
    album_song.set_art_embedded(song.art_embedded());
    album_song.set_art_automatic(song.art_automatic());
    album_song.set_art_manual(song.art_manual());
    current_albumcover_loader_->LoadAlbumCover(album_song);
  }

}

QUrl AlbumCoverChoiceController::SaveCoverToFileAutomatic(const Song &song, const AlbumCoverImageResult &result, const bool force_overwrite) {

  return SaveCoverToFileAutomatic(song.source(),
                                  song.effective_albumartist(),
                                  song.effective_album(),
                                  song.album_id(),
                                  QFileInfo(song.url().toLocalFile()).path(),
                                  result,
                                  force_overwrite);

}

QUrl AlbumCoverChoiceController::SaveCoverToFileAutomatic(const Song::Source source,
                                                          const QString &artist,
                                                          const QString &album,
                                                          const QString &album_id,
                                                          const QString &album_dir,
                                                          const AlbumCoverImageResult &result,
                                                          const bool force_overwrite) {

  // An animated cover is saved unchanged in its own format, converting it would keep only the first frame.
  const QString animated_format = ImageUtils::AnimatedCoverImageFormat(result.image_data);
  const QString save_format = animated_format.isEmpty() ? cover_options_.cover_format : animated_format;

  QString filepath = CoverUtils::CoverFilePath(cover_options_, source, artist, album, album_id, album_dir, result.cover_url, save_format);
  if (filepath.isEmpty()) return QUrl();

  QFile file(filepath);
  // Don't overwrite when saving in album dir if the filename is set to pattern unless "force_overwrite" is set.
  if (source == Song::Source::Collection && !cover_options_.cover_overwrite && !force_overwrite && get_save_album_cover_type() == CoverOptions::CoverType::Album && cover_options_.cover_filename == CoverOptions::CoverFilename::Pattern && file.exists()) {
    while (file.exists()) {
      QFileInfo fileinfo(file.fileName());
      file.setFileName(fileinfo.path() + "/0"_L1 + fileinfo.fileName());
    }
    filepath = file.fileName();
  }

  // The cover is saved in the format from the settings, data in another format is converted.
  const QByteArray image_data = animated_format.isEmpty() ? CoverDataInSaveFormat(result) : result.image_data;
  if (!image_data.isEmpty()) {
    return WriteCoverFile(filepath, image_data);
  }

  qLog(Error) << "Could not encode the cover as" << ImageUtils::CoverImageFormatName(save_format) << "for" << filepath;
  Q_EMIT Error(tr("Could not save the cover as %1 to file %2.").arg(ImageUtils::CoverImageFormatName(save_format), filepath));

  return QUrl();

}

QUrl AlbumCoverChoiceController::WriteCoverFile(const QString &filepath, const QByteArray &image_data) {

  QSaveFile save_file(filepath);
  if (save_file.open(QIODevice::WriteOnly)) {
    // A short write is a failure too, QSaveFile discards the file if it is not committed, so an existing cover is not left truncated.
    if (save_file.write(image_data) == image_data.size() && save_file.commit()) {
      return QUrl::fromLocalFile(filepath);
    }
    qLog(Error) << "Failed to write cover to file" << filepath << save_file.errorString();
    Q_EMIT Error(tr("Failed to write cover to file %1: %2").arg(filepath, save_file.errorString()));
  }
  else {
    qLog(Error) << "Failed to open cover file" << filepath << "for writing:" << save_file.errorString();
    Q_EMIT Error(tr("Failed to open cover file %1 for writing: %2").arg(filepath, save_file.errorString()));
  }

  return QUrl();

}

QUrl AlbumCoverChoiceController::SaveAnimatedCoverToAlbumDir(const QString &artist, const QString &album, const QString &album_dir, const AlbumCoverImageResult &result) {

  if (album_dir.isEmpty() || result.image_data.isEmpty()) return QUrl();

  if (result.cover_url.isLocalFile()) {
    const QFileInfo fileinfo(result.cover_url.toLocalFile());
    if (fileinfo.isFile() && QDir(fileinfo.path()) == QDir(album_dir)) return result.cover_url;
  }

  // The album directory is only used for collection songs with the settings, here the user chose it.
  CoverOptions options = cover_options_;
  options.cover_type = CoverOptions::CoverType::Album;
  QString filepath = CoverUtils::CoverFilePath(options, Song::Source::Collection, artist, album, QString(), album_dir, QUrl(), ImageUtils::AnimatedCoverImageFormat(result.image_data));
  if (filepath.isEmpty()) return QUrl();

  Q_FOREVER {
    const QFileInfo fileinfo(filepath);
    if (!fileinfo.exists() && !fileinfo.isSymLink()) break;
    // The same cover was saved before, only a regular file of the same size is read.
    if (fileinfo.isFile() && fileinfo.size() == result.image_data.size() && Utilities::ReadDataFromFile(filepath) == result.image_data) return QUrl::fromLocalFile(filepath);
    if (options.cover_overwrite && fileinfo.isFile()) break;
    filepath = fileinfo.path() + "/0"_L1 + fileinfo.fileName();
  }

  return WriteCoverFile(filepath, result.image_data);

}

void AlbumCoverChoiceController::SetAnimatedCoverFile(SongList songs, const AlbumCoverImageResult &result) {

  if (songs.isEmpty()) return;

  if (songs.first().source() == Song::Source::Collection) {
    // The manual cover is set for all songs of the album, so the cover is only saved once.
    Song song = songs.first();
    const QUrl cover_url = SaveAnimatedCoverToAlbumDir(song.effective_albumartist(), song.effective_album(), QFileInfo(song.url().toLocalFile()).path(), result);
    if (cover_url.isEmpty()) return;
    QList<QUrl> urls;
    for (const Song &album_song : std::as_const(songs)) {
      urls << album_song.url();
      // The cover shown for the current song is only updated when it's set for that song.
      if (album_song == current_albumcover_loader_->last_song()) song = album_song;
    }
    // An embedded cover already in the files is shown before the cover file, so it's no longer used, without changing the files.
    SaveArtEmbeddedToSong(song, false, urls);
    SaveArtManualToSong(song, cover_url);
    return;
  }

  QMap<QString, QUrl> cover_urls;
  for (Song &song : songs) {
    const QString album_dir = QFileInfo(song.url().toLocalFile()).path();
    if (!cover_urls.contains(album_dir)) {
      cover_urls.insert(album_dir, SaveAnimatedCoverToAlbumDir(song.effective_albumartist(), song.effective_album(), album_dir, result));
    }
    const QUrl cover_url = cover_urls.value(album_dir);
    if (cover_url.isEmpty()) continue;
    SaveArtEmbeddedToSong(song, false);
    SaveArtManualToSong(song, cover_url);
  }

}

void AlbumCoverChoiceController::SaveCoverEmbeddedToCollectionSongs(const Song &song, const AlbumCoverImageResult &result) {

  // Empty cover data removes the embedded cover, so a result with only an image, like an image dropped on the cover, is encoded first, otherwise the existing embedded covers would be removed instead.
  // Image data in another format is converted to the format from the settings by the tagger, outside the main thread.
  if (result.image_data.isEmpty() && !result.image.isNull()) {
    const QByteArray image_data = CoverDataInSaveFormat(result);
    if (image_data.isEmpty()) {
      qLog(Error) << "Could not encode the cover image for" << song.url();
      return;
    }
    SaveCoverEmbeddedToCollectionSongs(song, QString(), image_data, ImageUtils::CoverImageFormatMimeType(cover_options_.cover_format));
    return;
  }

  SaveCoverEmbeddedToCollectionSongs(song, QString(), result.image_data, result.mime_type);

}

void AlbumCoverChoiceController::SaveCoverEmbeddedToCollectionSongs(const Song &song, const QString &cover_filename, const QByteArray &image_data, const QString &mime_type) {

  if (song.source() == Song::Source::Collection) {
    SaveCoverEmbeddedToCollectionSongs(song.effective_albumartist(), song.effective_album(), cover_filename, image_data, mime_type);
  }
  else {
    SaveCoverEmbeddedToSongs(SongList() << song, cover_filename, image_data, mime_type);
  }

}

void AlbumCoverChoiceController::SaveCoverEmbeddedToCollectionSongs(const QString &effective_albumartist, const QString &effective_album, const QString &cover_filename, const QByteArray &image_data, const QString &mime_type) {

  QFuture<SongList> future = QtConcurrent::run([collection_backend = collection_backend_, effective_albumartist, effective_album]() {
    const SongList songs = collection_backend->GetAlbumSongs(effective_albumartist, effective_album);
    // This is done in a concurrent thread so close the unique DB connection.
    collection_backend->Close();
    return songs;
  });
  QFutureWatcher<SongList> *watcher = new QFutureWatcher<SongList>(this);
  QObject::connect(watcher, &QFutureWatcher<SongList>::finished, this, [this, watcher, cover_filename, image_data, mime_type]() {
    const SongList collection_songs = watcher->result();
    watcher->deleteLater();
    SaveCoverEmbeddedToSongs(collection_songs, cover_filename, image_data, mime_type);
  });
  watcher->setFuture(future);

}

void AlbumCoverChoiceController::SaveCoverEmbeddedToSongs(const SongList &songs, const QString &cover_filename, const QByteArray &image_data, const QString &mime_type) {

  if (std::any_of(songs.begin(), songs.end(), &AnimatedCoverDialog::SongLosesAnimation)) {
    AlbumCoverImageResult result;
    result.image_data = image_data;
    result.mime_type = mime_type;
    if (!cover_filename.isEmpty()) {
      result.cover_url = QUrl::fromLocalFile(cover_filename);
      if (image_data.isEmpty()) result.image_data = Utilities::ReadDataFromFile(cover_filename);
    }
    if (ImageUtils::AnimationLostInMP4(result.image_data)) {
      switch (AnimatedCoverDialog::Ask(this)) {
        case AnimatedCoverDialog::Answer::StillImage:
          break;
        case AnimatedCoverDialog::Answer::File:
          SetAnimatedCoverFile(songs, result);
          return;
        case AnimatedCoverDialog::Answer::Cancel:
          return;
      }
    }
  }

  for (const Song &song : songs) {
    SaveCoverEmbeddedToSong(song, cover_filename, image_data, mime_type);
  }

}

void AlbumCoverChoiceController::SaveCoverEmbeddedToSong(const Song &song, const QString &cover_filename, const QByteArray &image_data, const QString &mime_type) {

  QMutexLocker l(&mutex_cover_save_tasks_);
  cover_save_tasks_.append(song);
  const bool art_embedded = !cover_filename.isEmpty() || !image_data.isEmpty();
  SaveTagCoverData save_tag_cover_data(cover_filename, image_data, mime_type);
  save_tag_cover_data.cover_format = cover_options_.cover_format;
  save_tag_cover_data.cover_quality = cover_options_.cover_quality;
  TaggerReplyPtr reply = tagger_client_->SaveCoverAsync(song.url().toLocalFile(), save_tag_cover_data);
  SharedPtr<QMetaObject::Connection> connection = make_shared<QMetaObject::Connection>();
  *connection = QObject::connect(&*reply, &TaggerReply::Finished, this, [this, reply, song, art_embedded, connection]() {
    SaveEmbeddedCoverFinished(reply, song, art_embedded);
    QObject::disconnect(*connection);
  });

}

bool AlbumCoverChoiceController::IsKnownImageExtension(const QString &suffix) {

  static const QSet<QString> extensions = {u"png"_s, u"jpg"_s, u"jpeg"_s, u"bmp"_s, u"gif"_s, u"xpm"_s, u"pbm"_s, u"pgm"_s, u"ppm"_s, u"xbm"_s, u"webp"_s, u"avif"_s, u"jxl"_s};

  return extensions.contains(suffix);

}

bool AlbumCoverChoiceController::CanAcceptDrag(const QDragEnterEvent *e) {

  const QList<QUrl> urls = e->mimeData()->urls();
  for (const QUrl &url : urls) {
    const QString suffix = QFileInfo(url.toLocalFile()).suffix().toLower();
    if (IsKnownImageExtension(suffix)) return true;
  }
  return e->mimeData()->hasImage();

}

void AlbumCoverChoiceController::SaveCover(Song &song, const QDropEvent *e) {

  const QList<QUrl> urls = e->mimeData()->urls();
  for (const QUrl &url : urls) {

    const QString filename = url.toLocalFile();
    const QString suffix = QFileInfo(filename).suffix().toLower();

    if (IsKnownImageExtension(suffix)) {
      if (get_save_album_cover_type() == CoverOptions::CoverType::Embedded && song.save_embedded_cover_supported()) {
        SaveCoverEmbeddedToCollectionSongs(song, filename);
      }
      else {
        SaveArtManualToSong(song, url);
      }
      return;
    }
  }

  if (e->mimeData()->hasImage()) {
    QImage image = qvariant_cast<QImage>(e->mimeData()->imageData());
    if (!image.isNull()) {
      SaveCoverAutomatic(song, AlbumCoverImageResult(image));
    }
  }

}

QUrl AlbumCoverChoiceController::SaveCoverAutomatic(Song &song, const AlbumCoverImageResult &result) {

  QUrl cover_url;
  switch (get_save_album_cover_type()) {
    case CoverOptions::CoverType::Embedded:{
      if (song.save_embedded_cover_supported()) {
        SaveCoverEmbeddedToCollectionSongs(song, result);
        break;
      }
      [[fallthrough]];
    }
    case CoverOptions::CoverType::Cache:
    case CoverOptions::CoverType::Album:{
      cover_url = SaveCoverToFileAutomatic(song, result);
      if (!cover_url.isEmpty()) SaveArtManualToSong(song, cover_url);
      break;
    }
  }

  return cover_url;

}

void AlbumCoverChoiceController::SaveEmbeddedCoverFinished(TaggerReplyPtr reply, Song song, const bool art_embedded) {

  std::optional<bool> last_art_embedded;
  {
    QMutexLocker l(&mutex_cover_save_tasks_);
    // Only remove this save, saves to the same song can overlap, like when removing a cover right after setting it.
    if (!cover_save_tasks_.removeOne(song)) return;
    // The covers are saved in order, so the last successful save decides whether the song has an embedded cover, it is applied when the last pending save to the song finished, also when that save failed.
    if (reply->success()) {
      cover_save_results_.insert(song, art_embedded);
    }
    if (!cover_save_tasks_.contains(song) && cover_save_results_.contains(song)) {
      last_art_embedded = cover_save_results_.take(song);
    }
  }

  if (!reply->success()) {
    Q_EMIT Error(tr("Could not save cover to file %1.").arg(song.url().toLocalFile()));
  }

  // Only the songs in the file of this song are updated, the cover is saved to each file of the album separately, and an album without an album artist also matches the compilations with the same album name.
  if (last_art_embedded.has_value()) {
    SaveArtEmbeddedToSong(song, last_art_embedded.value(), QList<QUrl>() << song.url());
  }

  Q_EMIT EmbeddedCoverSaved(song, reply->success());

}

QByteArray AlbumCoverChoiceController::CoverDataInSaveFormat(const AlbumCoverImageResult &result) const {

  // Data in the format from the settings is used as it is, when it can be decoded, since the mimetype can be wrong and the data can be corrupt.
  const QString &cover_format = cover_options_.cover_format;
  QImage image = result.image;
  if (!result.image_data.isEmpty()) {
    if (ImageUtils::CoverImageFormatFromMimeType(result.mime_type) == cover_format) {
      QImage data_image;
      if (data_image.loadFromData(result.image_data, cover_format.toLatin1().constData())) return result.image_data;
    }
    if (image.isNull()) image.loadFromData(result.image_data);
  }

  return ImageUtils::SaveImageToData(image, cover_format, cover_options_.cover_quality);

}
