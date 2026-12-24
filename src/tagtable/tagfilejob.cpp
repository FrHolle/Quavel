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

#include "tagfilejob.h"

#include <algorithm>
#include <utility>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include "tagger/savetagcoverdata.h"
#include "tagger/tagid3v2version.h"
#include "tagger/taggerloadcoverdatareply.h"
#include "tagger/taggerreadfilereply.h"
#include "utilities/fileutils.h"
#include "utilities/imageutils.h"
#include "utilities/lrcutils.h"
#include "utilities/mimeutils.h"
#include "tagcoverfiles.h"
#include "tagmultivalues.h"
#include "tagtablemodel.h"

using namespace Qt::Literals::StringLiterals;
using std::make_shared;

namespace {

TagID3v2Version ID3v2VersionFromNumber(const int version) {
  return version == 3 ? TagID3v2Version::V3 : version == 4 ? TagID3v2Version::V4 : TagID3v2Version::Default;
}

SaveTagCoverData CoverData(const QByteArray &data, const QString &mimetype) {

  SaveTagCoverData cover_data(data, mimetype);
  // The data is in the format it should have already, without the format it would be converted to JPEG.
  cover_data.cover_format = ImageUtils::CoverImageFormatFromMimeType(mimetype);
  return cover_data;

}

// Writes the synchronized lyrics to the LRC file, or removes it when there are none, returns an error or an empty string.
QString WriteLrcFile(const QString &filename, const QString &lyrics) {

  if (lyrics.isEmpty()) {
    QFile file(filename);
    return !file.exists() || file.remove() ? QString() : file.errorString();
  }
  if (!Utilities::CanWriteLRCFile(filename)) return QCoreApplication::translate("TagSaveJob", "the LRC file is not a regular file");
  QSaveFile file(filename);
  const QByteArray data = lyrics.toUtf8();
  return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit() ? QString() : file.errorString();

}

}  // namespace

TagSaveJob::TagSaveJob(const SharedPtr<TaggerClient> tagger_client, const Changes &changes, const SharedPtr<TagCoverFiles> cover_files, QObject *parent)
    : QObject(parent),
      tagger_client_(tagger_client),
      changes_(changes),
      cover_files_(cover_files),
      song_(changes.original),
      saved_(false),
      tags_without_undo_(false),
      hide_embedded_cover_(false) {

  undo_item_.old_url = song_.url();

}

void TagSaveJob::WhenFinished(TaggerReplyPtr reply, const std::function<void()> &function) {

  SharedPtr<QMetaObject::Connection> connection = make_shared<QMetaObject::Connection>();
  // The reply is kept until it's finished.
  *connection = QObject::connect(&*reply, &TaggerReply::Finished, this, [reply, function, connection]() {
    QObject::disconnect(*connection);
    function();
  }, Qt::QueuedConnection);

}

void TagSaveJob::Start() {

  if (QFileInfo(filename()).isFile()) {
    SaveTags();
    return;
  }

  // Nothing can be written, so there is only one error, and no cover file is written for it.
  errors_ << tr("Could not write metadata to %1: %2").arg(filename(), tr("the file doesn't exist anymore"));
  TagsFailed();
  if (changes_.cover.action != TagCover::Action::None) failed_fields_ << u"cover_change"_s;
  if (changes_.lyrics) failed_fields_ << LyricsFields(false);
  if (changes_.synced_lyrics) failed_fields_ << LyricsFields(true);
  if (!changes_.new_basename.isEmpty()) failed_fields_ << u"filename"_s;
  undo_item_.new_url = song_.url();
  // Not before the other files are started.
  QMetaObject::invokeMethod(this, &TagSaveJob::Finished, Qt::QueuedConnection);

}

void TagSaveJob::TagsFailed() {

  failed_fields_ << changes_.fields;
  for (QMap<QString, QStringList>::const_iterator it = changes_.extended.constBegin(); it != changes_.extended.constEnd(); ++it) failed_fields_ << TagTableModel::ExtendedField(it.key());
  if (changes_.id3v2_version != 0) failed_fields_ << u"id3v2_version"_s;
  if (changes_.reset_statistics) failed_fields_ << u"statistics_reset"_s;

}

QStringList TagSaveJob::LyricsFields(const bool synced) {
  return synced ? QStringList() << u"synced_lyrics_text"_s << u"synced_lyrics_storage"_s : QStringList() << u"lyrics_text"_s << u"lyrics_storage"_s;
}

void TagSaveJob::SaveTags() {

  if (changes_.fields.isEmpty() && changes_.extended.isEmpty() && changes_.id3v2_version == 0 && !changes_.reset_statistics) {
    SaveCover();
    return;
  }

  // Only the changed fields are written, the other tags are kept as they are in the file.
  const Changes &changes = changes_;
  const bool rating_changed = changes.fields.contains(u"rating"_s);
  // The rating is not one of the tags for the tagger.
  TaggerClient::SaveOptions save_tags_options;
  if (rating_changed) save_tags_options |= TaggerClient::SaveOption::Rating;
  if (changes.reset_statistics) save_tags_options |= TaggerClient::SaveOption::Playcount;
  if (changes.fields.count() > (rating_changed ? 1 : 0)) save_tags_options |= TaggerClient::SaveOption::Tags;

  // Set in the tagger thread before the reply is finished.
  SharedPtr<TagSaveUndo::Item> undo_item = make_shared<TagSaveUndo::Item>();
  SharedPtr<bool> undo_available = make_shared<bool>(false);
  SharedPtr<QStringList> unsupported_keys = make_shared<QStringList>();
  // The fields with several values are set as one text with the song, they are set as separate values again in the same write,
  // with the values the file had before saving for the unchanged fields.
  TaggerReplyPtr reply = tagger_client_->UpdateFileAsync(filename(), [current = changes.current, fields = changes.fields, reset_statistics = changes.reset_statistics, undo_item](Song &song) {
    if (fields.contains(u"rating"_s)) {
      undo_item->rating_changed = true;
      undo_item->file_rating_before = song.rating();
      undo_item->rating_after = current.rating();
    }
    if (reset_statistics) {
      undo_item->file_playcount_before = song.playcount();
      song.set_playcount(0);
    }
    for (const QString &field : fields) {
      TagTableModel::SetFieldValue(&song, field, TagTableModel::FieldValue(current, field));
    }
    return true;
  }, [current = changes.current, fields = changes.fields, extended = changes.extended](const QMap<QString, QStringList> &properties_before, QMap<QString, QStringList> *properties) {
    bool changed = TagMultiValues::UpdateProperties(current, fields, properties_before, properties);
    changed |= TagMultiValues::UpdateBpm(current, fields, properties);
    // The tags set by hand are set last, they can have more than the field, like the full date.
    for (QMap<QString, QStringList>::const_iterator it = extended.constBegin(); it != extended.constEnd(); ++it) {
      if (properties->value(it.key()) == it.value()) continue;
      if (it.value().isEmpty()) properties->remove(it.key());
      else properties->insert(it.key(), it.value());
      changed = true;
    }
    return changed;
  }, [undo_item, undo_available, unsupported_keys, extended = changes.extended, filetype = changes.current.filetype()](const TagSaveUndo::Properties &properties_before, const TagSaveUndo::Properties &properties_after) {
    for (QMap<QString, QStringList>::const_iterator it = extended.constBegin(); it != extended.constEnd(); ++it) {
      if (!it.value().isEmpty() && !properties_after.contains(it.key())) *unsupported_keys << it.key();
    }
    undo_item->before = properties_before;
    undo_item->after = properties_after;
    // The text tags of ASF files don't have everything, so the tags are taken back as they were in the file.
    if (filetype == Song::FileType::ASF) {
      TagSaveUndo::KeepRawTags(&undo_item->before);
      TagSaveUndo::KeepRawTags(&undo_item->after);
      if (undo_item->after.isEmpty()) return;
    }
    TagSaveUndo::KeepChanged(&undo_item->before, &undo_item->after);
    *undo_available = true;
  }, save_tags_options, ID3v2VersionFromNumber(changes.id3v2_version));

  WhenFinished(reply, [this, reply, undo_item, undo_available, unsupported_keys, rating_changed]() {
    if (reply->success()) {
      saved_ = true;
      unsupported_keys_ = *unsupported_keys;
      if (*undo_available) {
        undo_item->old_url = undo_item_.old_url;
        undo_item_ = *undo_item;
        undo_item_.rating_before = song_.rating();
        if (changes_.id3v2_version != 0) {
          undo_item_.id3v2_before = song_.id3v2_version();
          undo_item_.id3v2_after = changes_.id3v2_version;
        }
        if (changes_.reset_statistics) {
          undo_item_.statistics_reset = true;
          undo_item_.playcount_before = song_.playcount();
          undo_item_.skipcount_before = song_.skipcount();
          undo_item_.lastplayed_before = song_.lastplayed();
        }
      }
      else {
        tags_without_undo_ = true;
      }
      // The rating of the song from the collection is used before the one from the file.
      if (rating_changed) song_.set_rating(changes_.current.rating());
      if (changes_.reset_statistics) {
        song_.set_playcount(0);
        song_.set_skipcount(0);
        song_.set_lastplayed(-1);
      }
    }
    else {
      errors_ << tr("Could not write metadata to %1: %2").arg(filename(), reply->error());
      TagsFailed();
    }
    SaveCover();
  });

}

void TagSaveJob::SaveCover() {

  const TagCover &cover = changes_.cover;
  const bool embed = cover.action == TagCover::Action::Set && cover.embed;
  const bool remove = (cover.action == TagCover::Action::RemoveEmbedded || cover.action == TagCover::Action::Delete) && song_.art_embedded() && song_.save_embedded_cover_supported();
  if (!embed && !remove) {
    CoverEmbedded(true, QString());
    return;
  }

  if (!song_.art_embedded()) {
    WriteCover(embed, true);
    return;
  }
  // Read before writing, to take it back.
  TaggerLoadCoverDataReplyPtr reply = tagger_client_->LoadCoverDataAsync(filename());
  WhenFinished(reply, [this, reply, embed]() {
    undo_item_.cover_before = reply->data();
    // Without the previous cover taking it back would remove the cover.
    WriteCover(embed, !undo_item_.cover_before.isEmpty() && cover_files_->KeepForUndo(&undo_item_.cover_before));
  });

}

void TagSaveJob::WriteCover(const bool embed, const bool undo_available) {

  const TagCover &cover = changes_.cover;
  // Empty cover data removes the embedded cover.
  TaggerReplyPtr reply = tagger_client_->SaveCoverAsync(filename(), embed ? CoverData(cover.data, cover.mimetype) : SaveTagCoverData());
  WhenFinished(reply, [this, reply, undo_available]() {
    if (reply->success()) saved_ = true;
    if (!reply->success() || !undo_available) {
      undo_item_.cover_before.clear();
      CoverEmbedded(reply->success(), reply->error());
      return;
    }
    TaggerLoadCoverDataReplyPtr cover_reply = tagger_client_->LoadCoverDataAsync(filename());
    WhenFinished(cover_reply, [this, cover_reply]() {
      undo_item_.cover_changed = true;
      undo_item_.cover_after_hash = TagSaveUndo::DataHash(cover_reply->data());
      CoverEmbedded(true, QString());
    });
  });

}

void TagSaveJob::CoverEmbedded(const bool success, const QString &error) {

  const TagCover &cover = changes_.cover;
  const TagSaveUndo::Art art_before(song_);
  bool failed = !success;
  if (!success) {
    errors_ << (cover.action == TagCover::Action::Set ? tr("Could not embed the cover in %1: %2") : tr("Could not remove the cover from %1: %2")).arg(filename(), error);
  }

  QString file_error;
  switch (cover.action) {
    case TagCover::Action::None:
    case TagCover::Action::RemoveEmbedded:
      break;
    case TagCover::Action::Set:{
      TagCoverFiles::Result file_result = TagCoverFiles::Result::Kept;
      if (!changes_.cover_filename.isEmpty()) {
        file_result = cover_files_->Write(changes_.cover_filename, &file_error);
        if (file_result == TagCoverFiles::Result::Failed) failed = true;
        if (file_result == TagCoverFiles::Result::Done) saved_ = true;
      }
      if (!song_.is_local_collection_song()) break;
      if (cover.embed && success) {
        // The new embedded cover replaces the manual cover, otherwise the previous manual cover would be shown before it.
        song_.clear_art_manual();
        song_.set_art_unset(false);
      }
      else if (!cover.embed && file_result == TagCoverFiles::Result::Done) {
        song_.set_art_manual(QUrl::fromLocalFile(changes_.cover_filename));
        song_.set_art_unset(false);
        hide_embedded_cover_ = changes_.cover_file_first;
      }
      break;
    }
    case TagCover::Action::Unset:
      song_.clear_art_manual();
      song_.set_art_unset(true);
      hide_embedded_cover_ = true;
      saved_ = true;
      break;
    case TagCover::Action::Reset:
      song_.clear_art_manual();
      song_.set_art_unset(false);
      saved_ = true;
      break;
    case TagCover::Action::Delete:
      // The files are kept when the embedded cover could not be removed, like when the file can't be written.
      if (!success) break;
      for (const bool manual : {false, true}) {
        const QUrl url = manual ? song_.art_manual() : song_.art_automatic();
        if (!url.isValid() || !url.isLocalFile()) continue;
        QString delete_error;
        if (cover_files_->Delete(url.toLocalFile(), song_.source(), cover.confirmed_files, &delete_error) == TagCoverFiles::Result::Failed) {
          failed = true;
          if (!errors_.contains(delete_error)) errors_ << delete_error;
          continue;
        }
        saved_ = true;
        if (manual) song_.clear_art_manual();
        else song_.clear_art_automatic();
      }
      song_.set_art_unset(false);
      break;
  }
  if (!file_error.isEmpty()) errors_ << file_error;
  if (failed) failed_fields_ << u"cover_change"_s;

  const TagSaveUndo::Art art_after(song_);
  if (art_after != art_before) {
    undo_item_.art_changed = true;
    undo_item_.art_before = art_before;
    undo_item_.art_after = art_after;
  }

  SaveLyrics(false);

}

void TagSaveJob::SaveLyrics(const bool synced) {

  if (!(synced ? changes_.synced_lyrics : changes_.lyrics)) {
    LyricsSaved(synced, false, QString());
    return;
  }

  TagSaveUndo::LyricsChange &change = synced ? undo_item_.synced_lyrics : undo_item_.lyrics;
  change.before = synced ? song_.synced_lyrics() : song_.lyrics();
  change.storage_before = synced ? song_.synced_lyrics_storage_type() : song_.lyrics_storage_type();
  change.after = synced ? changes_.current.synced_lyrics() : changes_.current.lyrics();
  change.storage_after = synced ? changes_.current.synced_lyrics_storage_type() : changes_.current.lyrics_storage_type();
  if (synced) {
    change.lrc_mtime_before = song_.lrc_mtime();
    change.lrc_mtime_after = song_.lrc_mtime();
  }

  switch (change.storage_after) {
    case Song::StorageType::Database:
    case Song::StorageType::None:
      LyricsSaved(synced, true, QString());
      return;
    case Song::StorageType::File:{
      const QString lrc_filename = Utilities::LRCFilename(filename());
      change.lrc_file = TagSaveUndo::FileBefore(lrc_filename);
      // Like lyrics in the tags, they are only replaced when the previous ones can be read.
      if (!change.lrc_file) {
        LyricsSaved(synced, false, tr("the LRC file can't be read"));
        return;
      }
      const QString error = WriteLrcFile(lrc_filename, change.after);
      if (error.isEmpty()) {
        TagSaveUndo::SetFileAfter(&*change.lrc_file);
        // With the time of the file the collection watcher does not see the new file as changed.
        change.lrc_mtime_after = change.after.isEmpty() ? 0 : Utilities::FileMtimeMsec(lrc_filename);
        // Without lyrics they are not stored anywhere anymore.
        if (change.after.isEmpty()) change.storage_after = Song::StorageType::None;
      }
      LyricsSaved(synced, error.isEmpty(), error);
      return;
    }
    case Song::StorageType::Tag:
      break;
  }

  // The lyrics in the tag before, not the ones in the collection or an LRC file.
  TaggerReadFileReplyPtr reply = tagger_client_->ReadFileAsync(filename());
  WhenFinished(reply, [this, reply, synced]() {
    if (!reply->success()) {
      LyricsSaved(synced, false, reply->error());
      return;
    }
    (synced ? undo_item_.synced_lyrics : undo_item_.lyrics).tag_before = synced ? reply->song().synced_lyrics() : reply->song().lyrics();
    WriteLyrics(synced);
  });

}

void TagSaveJob::WriteLyrics(const bool synced) {

  const QString lyrics = (synced ? undo_item_.synced_lyrics : undo_item_.lyrics).after;
  TaggerReplyPtr reply = synced ? tagger_client_->SaveSongSyncedLyricsAsync(filename(), lyrics) : tagger_client_->SaveSongLyricsAsync(filename(), lyrics);
  WhenFinished(reply, [this, reply, synced]() {
    if (!reply->success()) {
      LyricsSaved(synced, false, reply->error());
      return;
    }
    TaggerReadFileReplyPtr read_reply = tagger_client_->ReadFileAsync(filename());
    WhenFinished(read_reply, [this, read_reply, synced]() {
      TagSaveUndo::LyricsChange &change = synced ? undo_item_.synced_lyrics : undo_item_.lyrics;
      change.tag_written = true;
      change.tag_after = synced ? read_reply->song().synced_lyrics() : read_reply->song().lyrics();
      LyricsSaved(synced, true, QString());
    });
  });

}

void TagSaveJob::LyricsSaved(const bool synced, const bool success, const QString &error) {

  if (synced ? changes_.synced_lyrics : changes_.lyrics) {
    TagSaveUndo::LyricsChange &change = synced ? undo_item_.synced_lyrics : undo_item_.lyrics;
    if (success) {
      saved_ = true;
      change.changed = true;
      if (synced) {
        song_.set_synced_lyrics(change.after);
        song_.set_synced_lyrics_storage_type(change.storage_after);
        song_.set_lrc_mtime(change.lrc_mtime_after);
      }
      else {
        song_.set_lyrics(change.after);
        song_.set_lyrics_storage_type(change.storage_after);
      }
    }
    else {
      change = TagSaveUndo::LyricsChange();
      errors_ << (synced ? tr("Could not save the synchronized lyrics of %1: %2") : tr("Could not save the lyrics of %1: %2")).arg(filename(), error);
      failed_fields_ << LyricsFields(synced);
    }
  }

  if (synced) Rename();
  else SaveLyrics(true);

}

void TagSaveJob::Rename() {

  if (!changes_.new_basename.isEmpty()) {
    const QFileInfo fileinfo(filename());
    const QString new_path = fileinfo.dir().filePath(changes_.new_basename + u'.' + fileinfo.suffix());
    // QFile::rename() doesn't see a link to a file which doesn't exist, and copies the file through it.
    const QFileInfo new_fileinfo(new_path);
    const bool dead_link = new_fileinfo.isSymLink() && !new_fileinfo.exists();
    if (!dead_link && QFile::rename(fileinfo.filePath(), new_path)) {
      saved_ = true;
      song_.set_url(QUrl::fromLocalFile(new_path));
      song_.set_basefilename(QFileInfo(new_path).fileName());
      // The LRC file is found by the name of the file.
      const QString lrc_filename = Utilities::LRCFilename(fileinfo.filePath());
      const QString new_lrc_filename = Utilities::LRCFilename(new_path);
      if (song_.synced_lyrics_storage_type() == Song::StorageType::File && lrc_filename != new_lrc_filename && QFileInfo(lrc_filename).isFile()) {
        if (!QFileInfo(new_lrc_filename).isSymLink() && QFile::rename(lrc_filename, new_lrc_filename)) {
          undo_item_.lrc_old_filename = lrc_filename;
          undo_item_.lrc_new_filename = new_lrc_filename;
        }
        else {
          errors_ << tr("Could not rename %1 to %2").arg(QFileInfo(lrc_filename).fileName(), QFileInfo(new_lrc_filename).fileName());
        }
      }
    }
    else {
      errors_ << tr("Could not rename %1 to %2").arg(fileinfo.fileName(), QFileInfo(new_path).fileName());
      failed_fields_ << u"filename"_s;
    }
  }
  undo_item_.new_url = song_.url();
  Q_EMIT Finished();

}

TagUndoJob::TagUndoJob(const SharedPtr<TaggerClient> tagger_client, const TagSaveUndo::Item &item, const Song &song, const bool cover_files_restored, QObject *parent)
    : QObject(parent),
      tagger_client_(tagger_client),
      item_(item),
      song_(song),
      cover_files_restored_(cover_files_restored),
      remaining_(item),
      restored_(false),
      tags_failed_(false),
      rating_restored_(false),
      statistics_restored_(false),
      art_restored_(false),
      lyrics_restored_(false),
      synced_lyrics_restored_(false) {}

void TagUndoJob::WhenFinished(TaggerReplyPtr reply, const std::function<void()> &function) {

  SharedPtr<QMetaObject::Connection> connection = make_shared<QMetaObject::Connection>();
  *connection = QObject::connect(&*reply, &TaggerReply::Finished, this, [reply, function, connection]() {
    QObject::disconnect(*connection);
    function();
  }, Qt::QueuedConnection);

}

void TagUndoJob::Start() {
  RestoreTags();
}

void TagUndoJob::RestoreTags() {

  if (!item_.tags_changed()) {
    RestoreCover();
    return;
  }

  // Set in the tagger thread before the reply is finished.
  SharedPtr<TagsResult> result = make_shared<TagsResult>();
  const bool version_changed = item_.id3v2_before != item_.id3v2_after;
  // The play count of the file is not only in the text tags.
  const bool playcount_changed = item_.statistics_reset && item_.file_playcount_before > 0;
  const TaggerClient::UpdateProperties update_properties = [item = item_, version_changed, playcount_changed, result](const TagSaveUndo::Properties &properties_before, TagSaveUndo::Properties *properties) {
    result->restored = TagSaveUndo::Restore(item, properties, &result->skipped);
    if (item.rating_changed) {
      // The rating is written by the tagger, but the file can have had it only in another tag before.
      const QString rating_tag = QLatin1String(TagSaveUndo::kRatingTag);
      const TagSaveUndo::Properties &rating_properties = result->rating_restored ? item.before : properties_before;
      properties->remove(rating_tag);
      if (rating_properties.contains(rating_tag)) properties->insert(rating_tag, rating_properties.value(rating_tag));
      return true;
    }
    return version_changed || playcount_changed || !result->restored.isEmpty();
  };
  const TaggerClient::PropertiesSaved properties_saved = [result](const TagSaveUndo::Properties&, const TagSaveUndo::Properties &properties_after) {
    result->properties = properties_after;
    result->written = true;
  };
  TaggerReplyPtr reply;
  if (song_.filetype() == Song::FileType::ASF) {
    // The rating and the play count are tags like the others here.
    reply = tagger_client_->UpdatePropertiesAsync(filename(), [item = item_, result](const TagSaveUndo::Properties &properties_before, TagSaveUndo::Properties *properties) {
      Q_UNUSED(properties_before)
      result->restored = TagSaveUndo::Restore(item, properties, &result->skipped);
      result->rating_restored = item.rating_changed && !result->skipped.contains(QLatin1String(TagSaveUndo::kRawRatingTag));
      return !result->restored.isEmpty();
    }, properties_saved, true);
  }
  else if (item_.rating_changed || version_changed || playcount_changed) {
    TaggerClient::SaveOptions save_tags_options;
    if (item_.rating_changed) save_tags_options |= TaggerClient::SaveOption::Rating;
    if (playcount_changed) save_tags_options |= TaggerClient::SaveOption::Playcount;
    reply = tagger_client_->UpdateFileAsync(filename(), [item = item_, playcount_changed, result](Song &song) {
      // A file which was played since has a new play count.
      if (playcount_changed && song.playcount() == 0) song.set_playcount(item.file_playcount_before);
      if (item.rating_changed) {
        result->rating_restored = TagTableModel::RatingText(song.rating()) == TagTableModel::RatingText(item.rating_after);
        if (result->rating_restored) song.set_rating(item.file_rating_before);
      }
      return true;
    }, update_properties, properties_saved, save_tags_options, version_changed ? ID3v2VersionFromNumber(item_.id3v2_before) : TagID3v2Version::Default);
  }
  else {
    reply = tagger_client_->UpdatePropertiesAsync(filename(), update_properties, properties_saved);
  }
  WhenFinished(reply, [this, result, reply]() { TagsRestored(*result, reply->success(), reply->error()); });

}

void TagUndoJob::TagsRestored(const TagsResult &result, const bool success, const QString &error) {

  if (!success) {
    tags_failed_ = true;
    errors_ << tr("Could not write metadata to %1: %2").arg(filename(), error);
    RestoreCover();
    return;
  }

  QStringList failed;
  TagSaveUndo::Properties before;
  TagSaveUndo::Properties after;
  for (const QString &key : result.skipped) {
    if (item_.before.contains(key)) before.insert(key, item_.before.value(key));
    if (item_.after.contains(key)) after.insert(key, item_.after.value(key));
  }
  for (const QString &key : result.restored) {
    // Checked in the file, not that a tag is lost without noticing it.
    if (result.written && result.properties.contains(key) == item_.before.contains(key) && result.properties.value(key) == item_.before.value(key)) continue;
    failed << key;
    if (item_.before.contains(key)) before.insert(key, item_.before.value(key));
    if (result.properties.contains(key)) after.insert(key, result.properties.value(key));
  }
  QStringList skipped = result.skipped;
  if (item_.rating_changed && !result.rating_restored) {
    const QString rating_tag = QLatin1String(TagSaveUndo::kRatingTag);
    if (item_.before.contains(rating_tag)) before.insert(rating_tag, item_.before.value(rating_tag));
    if (item_.after.contains(rating_tag)) after.insert(rating_tag, item_.after.value(rating_tag));
    skipped << TagTableModel::FieldTitle(u"rating"_s);
  }
  remaining_.rating_changed = item_.rating_changed && !result.rating_restored;
  remaining_.before = before;
  remaining_.after = after;
  remaining_.id3v2_before = remaining_.id3v2_after = 0;
  if (item_.id3v2_before != item_.id3v2_after) restored_ = true;
  if (item_.statistics_reset) {
    remaining_.statistics_reset = false;
    // A file which was played since has new statistics.
    if (song_.playcount() == 0 && song_.skipcount() == 0 && song_.lastplayed() <= 0) {
      statistics_restored_ = true;
      restored_ = true;
    }
    else {
      skipped << TagTableModel::FieldTitle(u"statistics_reset"_s);
    }
  }
  if (!skipped.isEmpty()) errors_ << tr("%1: these tags were changed by something else since and are kept: %2").arg(filename(), TagSaveUndo::KeyNames(skipped).join(u", "_s));
  if (!failed.isEmpty()) errors_ << tr("%1: these tags could not be taken back: %2").arg(filename(), TagSaveUndo::KeyNames(failed).join(u", "_s));
  rating_restored_ = result.rating_restored;
  if (result.rating_restored || !result.restored.isEmpty()) restored_ = true;

  RestoreCover();

}

void TagUndoJob::RestoreCover() {

  if (item_.art_changed) {
    if (TagSaveUndo::Art(song_) != item_.art_after) {
      errors_ << tr("%1: the cover in the collection was changed by something else since and is kept.").arg(filename());
      remaining_.art_changed = false;
    }
    else if (cover_files_restored_) {
      art_restored_ = true;
      restored_ = true;
      remaining_.art_changed = false;
    }
  }

  if (!item_.cover_changed) {
    RestoreLyrics(false);
    return;
  }

  TaggerLoadCoverDataReplyPtr reply = tagger_client_->LoadCoverDataAsync(filename());
  WhenFinished(reply, [this, reply]() {
    if (TagSaveUndo::DataHash(reply->data()) != item_.cover_after_hash) {
      errors_ << tr("%1: the embedded cover was changed by something else since and is kept.").arg(filename());
      RestoreLyrics(false);
      return;
    }
    TaggerReplyPtr save_reply = tagger_client_->SaveCoverAsync(filename(), item_.cover_before.isEmpty() ? SaveTagCoverData() : CoverData(item_.cover_before, Utilities::MimeTypeFromData(item_.cover_before)));
    WhenFinished(save_reply, [this, save_reply]() { CoverRestored(save_reply->success(), save_reply->error()); });
  });

}

void TagUndoJob::CoverRestored(const bool success, const QString &error) {

  if (success) {
    restored_ = true;
    remaining_.cover_changed = false;
    remaining_.cover_before.clear();
  }
  else {
    errors_ << tr("Could not take back the cover of %1: %2").arg(filename(), error);
  }
  RestoreLyrics(false);

}

void TagUndoJob::RestoreLyrics(const bool synced) {

  const TagSaveUndo::LyricsChange &change = synced ? item_.synced_lyrics : item_.lyrics;
  if (!change.changed) {
    if (synced) RenameBack();
    else RestoreLyrics(true);
    return;
  }

  const QString title = TagTableModel::FieldTitle(synced ? u"synced_lyrics_text"_s : u"lyrics_text"_s);
  if (change.lrc_file) {
    // The LRC file was renamed with the file after it was written.
    TagSaveUndo::FileChange lrc_file = *change.lrc_file;
    if (!item_.lrc_new_filename.isEmpty() && lrc_file.filename == item_.lrc_old_filename) lrc_file.filename = item_.lrc_new_filename;
    const QString error = TagSaveUndo::RestoreFile(lrc_file);
    LyricsRestored(synced, error.isEmpty(), error);
    return;
  }
  if (!change.tag_written) {
    // Only changed in the collection.
    const bool unchanged = (synced ? song_.synced_lyrics() : song_.lyrics()) == change.after;
    LyricsRestored(synced, unchanged, unchanged ? QString() : tr("%1 were changed by something else since").arg(title));
    return;
  }
  TaggerReadFileReplyPtr reply = tagger_client_->ReadFileAsync(filename());
  WhenFinished(reply, [this, reply, synced, title]() {
    const TagSaveUndo::LyricsChange &tag_change = synced ? item_.synced_lyrics : item_.lyrics;
    if ((synced ? reply->song().synced_lyrics() : reply->song().lyrics()) != tag_change.tag_after) {
      LyricsRestored(synced, false, tr("%1 were changed by something else since").arg(title));
      return;
    }
    TaggerReplyPtr save_reply = synced ? tagger_client_->SaveSongSyncedLyricsAsync(filename(), tag_change.tag_before) : tagger_client_->SaveSongLyricsAsync(filename(), tag_change.tag_before);
    WhenFinished(save_reply, [this, save_reply, synced]() { LyricsRestored(synced, save_reply->success(), save_reply->error()); });
  });

}

void TagUndoJob::LyricsRestored(const bool synced, const bool success, const QString &error) {

  if (success) {
    restored_ = true;
    (synced ? remaining_.synced_lyrics : remaining_.lyrics) = TagSaveUndo::LyricsChange();
    (synced ? synced_lyrics_restored_ : lyrics_restored_) = true;
  }
  else {
    errors_ << (synced ? tr("Could not take back the synchronized lyrics of %1: %2") : tr("Could not take back the lyrics of %1: %2")).arg(filename(), error);
  }
  if (synced) RenameBack();
  else RestoreLyrics(true);

}

void TagUndoJob::RenameBack() {

  // The file is only renamed when its tags were written.
  if (item_.renamed() && !tags_failed_) {
    const QString rename_error = TagSaveUndo::RenameBack(item_);
    if (rename_error.isEmpty()) {
      restored_ = true;
      remaining_.new_url = item_.old_url;
      if (!item_.lrc_new_filename.isEmpty() && QFileInfo(item_.lrc_new_filename).isFile()) {
        const QFileInfo lrc_old_fileinfo(item_.lrc_old_filename);
        if (lrc_old_fileinfo.exists() || lrc_old_fileinfo.isSymLink() || !QFile::rename(item_.lrc_new_filename, item_.lrc_old_filename)) {
          errors_ << tr("Could not rename %1 to %2").arg(QFileInfo(item_.lrc_new_filename).fileName(), QFileInfo(item_.lrc_old_filename).fileName());
        }
      }
      remaining_.lrc_new_filename.clear();
      remaining_.lrc_old_filename.clear();
    }
    else {
      errors_ << tr("Could not rename %1 to %2").arg(filename(), item_.old_url.fileName()) + u": "_s + rename_error;
    }
  }
  if (restored_) TagSaveUndo::SetFileState(&remaining_);
  Q_EMIT Finished();

}

void TagUndoJob::UpdateSong(Song *song) const {

  if (rating_restored_) song->set_rating(item_.rating_before);
  if (statistics_restored_) {
    song->set_playcount(item_.playcount_before);
    song->set_skipcount(item_.skipcount_before);
    song->set_lastplayed(item_.lastplayed_before);
  }
  if (art_restored_) item_.art_before.ApplyTo(song);
  if (lyrics_restored_) {
    song->set_lyrics(item_.lyrics.before);
    song->set_lyrics_storage_type(item_.lyrics.storage_before);
  }
  if (synced_lyrics_restored_) {
    song->set_synced_lyrics(item_.synced_lyrics.before);
    song->set_synced_lyrics_storage_type(item_.synced_lyrics.storage_before);
    song->set_lrc_mtime(item_.synced_lyrics.storage_before == Song::StorageType::File && !item_.synced_lyrics.before.isEmpty() ? Utilities::FileMtimeMsec(Utilities::LRCFilename(remaining_.new_url.toLocalFile())) : item_.synced_lyrics.lrc_mtime_before);
  }
  const QUrl new_url = remaining_.new_url;
  if (song->url() != new_url) {
    song->set_url(new_url);
    song->set_basefilename(QFileInfo(new_url.toLocalFile()).fileName());
  }

}
