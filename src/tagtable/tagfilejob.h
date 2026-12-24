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

#ifndef TAGFILEJOB_H
#define TAGFILEJOB_H

#include <functional>
#include <optional>

#include <QObject>
#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QUrl>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "tagger/taggerclient.h"
#include "tagger/taggerreply.h"
#include "tagcover.h"
#include "tagsaveundo.h"

class TagCoverFiles;

// Writes the changes of one file of the tag table, one part after the other: the tags, the cover, the lyrics and the synchronized lyrics, then the file is renamed.
// When a part fails, the others are still written, and only the changes of the part which failed are left.
class TagSaveJob : public QObject {
  Q_OBJECT

 public:
  struct Changes {
    Song original;
    Song current;
    // The changed fields of the table without the filename.
    QStringList fields;
    // The text tags set by hand, an empty list removes the tag.
    QMap<QString, QStringList> extended;
    // 0 keeps the version.
    int id3v2_version = 0;
    bool reset_statistics = false;
    TagCover cover;
    // Set when the cover is saved as file, embedding the cover is TagCover::embed.
    QString cover_filename;
    // The cover file is used instead of the embedded cover of the file.
    bool cover_file_first = false;
    bool lyrics = false;
    bool synced_lyrics = false;
    QString new_basename;
  };

  explicit TagSaveJob(const SharedPtr<TaggerClient> tagger_client, const Changes &changes, const SharedPtr<TagCoverFiles> cover_files, QObject *parent = nullptr);

  void Start();

  // The results, when it's finished.
  // The song with what was saved, its tags are not read from the file again.
  const Song &song() const { return song_; }
  const QStringList &errors() const { return errors_; }
  // The fields of the changes which could not be saved, see TagTableModel::PartFields().
  const QStringList &failed_fields() const { return failed_fields_; }
  // The text tags which the format of the file doesn't have.
  const QStringList &unsupported_keys() const { return unsupported_keys_; }
  bool saved() const { return saved_; }
  // The tags were written, but can't be taken back.
  bool tags_without_undo() const { return tags_without_undo_; }
  // What was changed, without the state of the file after saving.
  const TagSaveUndo::Item &undo_item() const { return undo_item_; }
  // The cover is different in the collection than in the file, like an unset cover or a cover file which is used instead of the embedded cover.
  bool hide_embedded_cover() const { return hide_embedded_cover_; }

 Q_SIGNALS:
  void Finished();

 private:
  void SaveTags();
  void TagsFailed();
  static QStringList LyricsFields(const bool synced);
  void SaveCover();
  void CoverEmbedded(const bool success, const QString &error);
  void SaveLyrics(const bool synced);
  void WriteCover(const bool embed, const bool undo_available);
  void WriteLyrics(const bool synced);
  void LyricsSaved(const bool synced, const bool success, const QString &error);
  void Rename();
  void WhenFinished(TaggerReplyPtr reply, const std::function<void()> &function);
  QString filename() const { return changes_.original.url().toLocalFile(); }

  const SharedPtr<TaggerClient> tagger_client_;
  const Changes changes_;
  const SharedPtr<TagCoverFiles> cover_files_;
  Song song_;
  QStringList errors_;
  QStringList failed_fields_;
  QStringList unsupported_keys_;
  bool saved_;
  bool tags_without_undo_;
  bool hide_embedded_cover_;
  TagSaveUndo::Item undo_item_;
};

// Takes back what was saved for a file by the tag table. What was changed by something else since is kept.
class TagUndoJob : public QObject {
  Q_OBJECT

 public:
  // The cover files are restored before, the song shows them again when all were restored.
  explicit TagUndoJob(const SharedPtr<TaggerClient> tagger_client, const TagSaveUndo::Item &item, const Song &song, const bool cover_files_restored, QObject *parent = nullptr);

  void Start();

  const TagSaveUndo::Item &item() const { return item_; }
  // What is left for another try.
  const TagSaveUndo::Item &remaining() const { return remaining_; }
  const QStringList &errors() const { return errors_; }
  // Whether something was taken back.
  bool restored() const { return restored_; }
  bool rating_restored() const { return rating_restored_; }
  // The play statistics or the cover of the collection were taken back.
  bool statistics_restored() const { return statistics_restored_; }
  bool art_restored() const { return art_restored_; }
  // Sets what is not read from the file.
  void UpdateSong(Song *song) const;

 Q_SIGNALS:
  void Finished();

 private:
  // Set in the tagger thread before the reply is finished.
  struct TagsResult {
    QStringList restored;
    QStringList skipped;
    // The text tags of the file after writing it.
    TagSaveUndo::Properties properties;
    bool written = false;
    bool rating_restored = false;
  };
  void RestoreTags();
  void TagsRestored(const TagsResult &result, const bool success, const QString &error);
  void RestoreCover();
  void CoverRestored(const bool success, const QString &error);
  void RestoreLyrics(const bool synced);
  void LyricsRestored(const bool synced, const bool success, const QString &error);
  void RenameBack();
  void WhenFinished(TaggerReplyPtr reply, const std::function<void()> &function);
  QString filename() const { return item_.new_url.toLocalFile(); }

  const SharedPtr<TaggerClient> tagger_client_;
  const TagSaveUndo::Item item_;
  // The song as it's in the table now.
  const Song song_;
  const bool cover_files_restored_;
  TagSaveUndo::Item remaining_;
  QStringList errors_;
  bool restored_;
  bool tags_failed_;
  bool rating_restored_;
  bool statistics_restored_;
  bool art_restored_;
  bool lyrics_restored_;
  bool synced_lyrics_restored_;
};

#endif  // TAGFILEJOB_H
