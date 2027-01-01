/*
 * Strawberry Music Player
 * Copyright 2027, Strawberrytag contributors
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

#ifndef TAGSYNCMODULE_H
#define TAGSYNCMODULE_H

#include <memory>

#include <QtGlobal>
#include <QHash>
#include <QList>
#include <QMap>
#include <QString>
#include <QSet>
#include <QStringList>
#include <QUrl>

#include "core/song.h"
#include "includes/shared_ptr.h"
#include "syncdocument.h"
#include "syncmodule.h"
#include "tagchangelist.h"
#include "tagchangerules.h"
#include "tagchangestore.h"
#include "tagchangevalues.h"

class QTimer;
class CollectionBackend;
class TagChangeJournal;
class TaggerClient;

// The changed tags of the other devices for one song, as they are shown to the user.
struct TagProposal {
  enum class Match {
    Certain,
    Uncertain,  // Several songs fit, or one that can't be told for sure.
    Missing,
  };

  struct Field {
    QString field;
    QStringList here;      // The value in the file now.
    TagDecision decision;  // Successor or Conflict.
    bool supported = true;  // Whether the file format has the field.
  };

  Match match = Match::Missing;
  qint64 song_id = -1;        // Only for Certain.
  Song song;                  // Only for Certain.
  bool writable = false;
  QList<qint64> candidates;   // Only for Uncertain.
  QList<TagChange> changes;   // By the devices.
  QList<Field> fields;        // Only for Certain.
  QStringList unsupported;    // Fields that this version doesn't know.
  // The cover was changed on another device, it's not in the sync folder.
  TagChange::Cover cover = TagChange::Cover::Unchanged;
  SyncTimestamp cover_time;

  bool has_conflict() const;
};

// Syncs the changed tags: "tags" and "tags-ack" in the sync folder (docs/sync-tags-format-v1.md). It's off until it's turned on, and it never writes
// to a music file: the user chooses what to take over from proposals(), the tag table writes it, and then tells with TagsSaved() what is in the files.
class TagSyncModule : public SyncModule {
  Q_OBJECT

 public:
  explicit TagSyncModule(const SharedPtr<CollectionBackend> collection_backend, const SharedPtr<TaggerClient> tagger_client, QObject *parent = nullptr, const QString &journal_directory = QString());
  ~TagSyncModule() override;

  static constexpr char kTags[] = "tags";

  void Init(const SyncServices &services) override;
  bool enabled() const override { return enabled_; }
  bool uses_songs() const override { return true; }
  bool StateOpened(QString *error) override;
  // The state isn't open yet, StateOpened() restores the clock.
  SyncTimestamp LatestTimestamp() const override { return SyncTimestamp(); }
  void DeviceIdChanged(const QString &device_id) override;
  SharedPtr<SyncJob> CreateJob() override;
  void Finish(SharedPtr<SyncJob> job, int *other_devices, QStringList *errors) override;

  // Also saves the setting.
  void SetEnabled(const bool enabled);

  const QList<TagProposal> &proposals() const { return proposals_; }
  // The songs with something to decide, without the ones that are not here.
  int open_count() const;
  // Changes of this device that don't fit in the file yet.
  int waiting() const { return waiting_; }
  QString own_device_id() const;

  // The song as the proposals name it, -1 when it isn't in the collection, and the last two parts of its path.
  qint64 SongId(const Song &song) const;
  QString FileName(const qint64 song_id) const;
  // The user chose the song for a change that wasn't matched for sure.
  void ChooseSong(const TagChange &change, const qint64 song_id);

  // What the user decided for a field of a proposal.
  struct Choice {
    qint64 song_id = -1;
    QString field;
    QStringList value;
  };
  // Takes over the values. Choosing a value in a conflict, or another value than the proposed one, counts for all devices. A value that the file has
  // already is done at once. The others are returned, they count after they were saved.
  QList<TagChangeEdit> Accept(const QList<Choice> &choices);
  // The value here stays, other devices don't get to know it.
  void Decline(const QList<Choice> &choices);
  // The user has seen that the cover was changed.
  void CoverSeen(const qint64 song_id);

 public Q_SLOTS:
  // The tag table saved these files, or took back the last saving.
  void TagsSaved(const QList<QUrl> &old_urls, const SongList &songs, const bool undone);
  // The tag table was closed, or has other files: what was accepted and not saved is open again.
  void EditsDiscarded();
  // Reads the files the changes are for, when they are not up to date, and makes the proposals.
  void Refresh();

 Q_SIGNALS:
  void ProposalsChanged();

 private:
  struct FileValues {
    Song song;
    QMap<QString, QStringList> values;
    bool valid = false;
    qint64 size = -1;
    qint64 modified = -1;
  };
  using FileValuesMap = QHash<qint64, FileValues>;

  struct Staged {
    TagDecision decision;
    QStringList here;
    QStringList value;
    bool everywhere = false;
  };
  // The last saving, to take it back.
  struct Undo {
    TagFieldState before;
    TagFieldState after;
    QStringList here;
    QList<TagVersion> versions;
  };
  struct Resolved {
    TagProposal::Match match = TagProposal::Match::Missing;
    qint64 id = -1;
    QList<qint64> candidates;
  };

  // In a worker thread. Songs without a file name are read from the collection first.
  static FileValuesMap ReadFiles(const SharedPtr<CollectionBackend> collection_backend, const SharedPtr<TaggerClient> tagger_client, const QHash<qint64, int> &collection_ids, const FileValuesMap &known);
  static FileValues ReadFile(const SharedPtr<TaggerClient> tagger_client, const Song &song, const FileValues &known);

  void SongsUpdated(const QList<qint64> &ids);
  void GotFiles(const FileValuesMap &files);
  void SavedFilesRead(const FileValuesMap &files, QHash<qint64, QMap<QString, Staged>> *saved, const bool undone);
  // Takes the changes of this device that the tagger reported. Returns the songs that have new ones.
  QSet<qint64> AbsorbJournal();
  void JournalTimeout();
  // Whether the change belongs to a saving of the tag table that is settled by SavedFilesRead().
  bool IsPending(const qint64 id, const QMap<QString, QStringList> &before, const QMap<QString, QStringList> &after) const;
  qint64 JournalSong(const QString &filename, const QStringList &keys) const;
  void UpdateJournal();
  // Whether the song that was confirmed for the change before is still the same one.
  bool IsStillSame(const qint64 id, const TagChange &change) const;
  // The songs the change can be for.
  QList<qint64> Candidates(const TagChange &change, bool *certain) const;
  Resolved Resolve(const TagChange &change) const;
  bool IsOpen(const TagChange &change) const;
  QSet<qint64> NeededSongs() const;
  QMap<QString, QList<TagVersion>> Versions(const qint64 id, const QList<TagChange> &changes) const;
  void Build();
  void StateChanged();
  const TagProposal *FindProposal(const qint64 song_id) const;

 private:
  SharedPtr<CollectionBackend> collection_backend_;
  SharedPtr<TaggerClient> tagger_client_;
  SyncServices services_;
  std::unique_ptr<TagChangeStore> store_;
  bool enabled_;
  bool loaded_;
  QMap<QString, QList<TagChange>> remote_;  // By device id, as they could be read last.
  QHash<QString, QList<TagAck>> acks_;
  QList<TagAck> own_acks_;  // As they were written last, for devices whose list wasn't readable yet.
  QHash<QString, qint64> chosen_;  // By the first name of a change.
  FileValuesMap files_;
  QHash<qint64, QMap<QString, Staged>> staged_;
  QHash<qint64, QMap<QString, Undo>> undo_;
  QList<TagProposal> proposals_;
  SharedPtr<TagChangeJournal> journal_;
  QTimer *journal_timer_;
  int saved_reads_;     // Files of the tag table that are read after saving.
  int discarded_;       // Counts how often the tag table was closed or got other files.
  SyncDocument::FileStamps change_stamps_;
  SyncDocument::FileStamps ack_stamps_;
  int waiting_;
  bool reading_;
  bool read_again_;
};

#endif  // TAGSYNCMODULE_H
