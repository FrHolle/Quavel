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

#include <algorithm>
#include <utility>

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QtConcurrentRun>
#include <QTimer>

#include "collection/collectionbackend.h"
#include "core/logging.h"
#include "core/settings.h"
#include "core/standardpaths.h"
#include "tagger/taggerclient.h"
#include "tagtable/tagtableeditor.h"
#include "resumesync.h"
#include "syncfolder.h"
#include "syncsongs.h"
#include "syncsongtracker.h"
#include "syncstate.h"
#include "tagchangejournal.h"
#include "tagsyncmodule.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr int kWriteDelayMsec = 10 * 1000;
constexpr char kStateAcks[] = "tags/acks";
constexpr char kJournalDirectory[] = "quavel-sync-tags";
// Several fields are often changed one after the other.
constexpr int kJournalDelayMsec = 3 * 1000;
constexpr int kJournalRetryMsec = 60 * 1000;
constexpr qint64 kUndoMs = 5LL * 60 * 1000;
// A new file is in the collection by then.
constexpr qint64 kKeepJournalMs = 24LL * 60 * 60 * 1000;

class TagSyncJob : public SyncJob {
 public:
  TagSyncJob(const SyncDocument &own_changes_document, const SyncDocument &own_acks_document) : changes_(own_changes_document), acks_(own_acks_document), device_count(0) {}

  bool Run(const SyncFolder &folder, const Context &context, QString *error) override {
    changes = SyncDocument::ReadOthers(folder, context.device_id, context.identity, QStringList() << QLatin1String(TagChangeList::kChangesName), QLatin1String(TagChangeList::kChangesFormat), TagChangeList::kVersion, &change_stamps);
    acks = SyncDocument::ReadOthers(folder, context.device_id, context.identity, QStringList() << QLatin1String(TagChangeList::kAcksName), QLatin1String(TagChangeList::kAcksFormat), TagChangeList::kVersion, &ack_stamps);
    const QStringList devices = folder.OtherDevices(context.device_id);
    device_count = static_cast<int>(devices.count());
    for (const QString &device : devices) {
      if (folder.HasDeviceFile(device, QLatin1String(TagChangeList::kAcksName))) participants << device;
    }
    return Write(folder, context, error);
  }

  bool RunOnQuit(const SyncFolder &folder, const Context &context, QString *error) override { return Write(folder, context, error); }

 private:
  bool Write(const SyncFolder &folder, const Context &context, QString *error) {
    // The file with the acknowledgements tells that this device takes part, so it's written without any too.
    if (!changes_.content["records"_L1].toArray().isEmpty() || folder.HasDeviceFile(context.device_id, changes_.name)) {
      if (!WriteDocument(changes_, folder, context, error)) return false;
      if (profile_copied) return true;
    }
    return WriteDocument(acks_, folder, context, error);
  }

  bool WriteDocument(const SyncDocument &document, const SyncFolder &folder, const Context &context, QString *error) {
    const SyncDocument::WriteResult result = document.WriteOwn(folder, context.device_id, context.identity, context.app, error);
    if (result == SyncDocument::WriteResult::Copied) profile_copied = true;
    return result != SyncDocument::WriteResult::Error;
  }

 private:
  SyncDocument changes_;
  SyncDocument acks_;

 public:
  QList<TagChange> own_changes;
  QList<TagAck> own_acks;
  SyncDocument::FileStamps change_stamps;
  SyncDocument::FileStamps ack_stamps;
  QList<SyncDocument::RemoteFile> changes;
  QList<SyncDocument::RemoteFile> acks;
  QStringList participants;
  int device_count;
};

}  // namespace

bool TagProposal::has_conflict() const {
  return std::any_of(fields.begin(), fields.end(), [](const Field &field) { return field.decision.result == TagDecision::Result::Conflict; });
}

TagSyncModule::TagSyncModule(const SharedPtr<CollectionBackend> collection_backend, const SharedPtr<TaggerClient> tagger_client, QObject *parent, const QString &journal_directory)
    : SyncModule(parent),
      collection_backend_(collection_backend),
      tagger_client_(tagger_client),
      enabled_(false),
      loaded_(false),
      journal_(std::make_shared<TagChangeJournal>(journal_directory.isEmpty() ? StandardPaths::WritableLocation(StandardPaths::StandardLocation::AppLocalDataLocation) + u'/' + QLatin1String(kJournalDirectory) : journal_directory)),
      journal_timer_(new QTimer(this)),
      saved_reads_(0),
      discarded_(0),
      waiting_(0),
      reading_(false),
      read_again_(false) {

  journal_timer_->setSingleShot(true);
  QObject::connect(journal_timer_, &QTimer::timeout, this, &TagSyncModule::JournalTimeout);
  // From the thread of the tagger.
  QObject::connect(&*journal_, &TagChangeJournal::Added, this, [this]() { journal_timer_->start(kJournalDelayMsec); }, Qt::QueuedConnection);

}

TagSyncModule::~TagSyncModule() {
  journal_->set_active(false);
  tagger_client_->SetWriteObserver(SharedPtr<TagWriteObserver>());
}

void TagSyncModule::UpdateJournal() {
  journal_->set_active(enabled_ && loaded_);
  if (enabled_ && loaded_) journal_timer_->start(kJournalDelayMsec);
}

void TagSyncModule::Init(const SyncServices &services) {

  services_ = services;
  store_ = std::make_unique<TagChangeStore>(services_.state, services_.songs, services_.clock);

  Settings s;
  s.beginGroup(ResumeSync::kSettingsGroup);
  enabled_ = s.value(kTags, false).toBool();
  s.endGroup();

  QObject::connect(services_.song_tracker, &SyncSongTracker::SongsUpdated, this, &TagSyncModule::SongsUpdated);
  QObject::connect(services_.song_tracker, &SyncSongTracker::Ready, this, &TagSyncModule::Refresh);
  tagger_client_->SetWriteObserver(journal_);

}

QString TagSyncModule::own_device_id() const { return services_.clock->device_id(); }

void TagSyncModule::SetEnabled(const bool enabled) {

  Settings s;
  s.beginGroup(ResumeSync::kSettingsGroup);
  s.setValue(kTags, enabled);
  s.endGroup();

  if (enabled == enabled_) return;
  enabled_ = enabled;
  UpdateJournal();
  if (!enabled_) {
    proposals_.clear();
    staged_.clear();
    undo_.clear();
  }
  Q_EMIT EnabledChanged();
  Q_EMIT ProposalsChanged();
  if (enabled_) Refresh();

}

bool TagSyncModule::StateOpened(QString *error) {

  if (loaded_) return true;
  if (!store_->Load(error)) return false;
  int skipped = 0;
  TagChangeList::AcksFromJson(QJsonDocument::fromJson(services_.state->Value(QLatin1String(kStateAcks)).toUtf8()).object(), &own_acks_, &skipped);
  loaded_ = true;
  UpdateJournal();
  return true;

}

void TagSyncModule::DeviceIdChanged(const QString &device_id) {

  if (!loaded_) return;
  store_->SetDeviceId(device_id);
  change_stamps_.clear();
  ack_stamps_.clear();

}

SharedPtr<SyncJob> TagSyncModule::CreateJob() {

  // The proposals are made again when the event loop is back.
  if (!AbsorbJournal().isEmpty()) QTimer::singleShot(0, this, &TagSyncModule::Refresh);
  const QList<TagChange> own_changes = loaded_ ? store_->OwnChanges(&waiting_) : QList<TagChange>();

  // Missing never means deleted: what was acknowledged for a device whose list wasn't readable yet stays.
  QList<TagAck> own_acks;
  for (const TagAck &ack : std::as_const(own_acks_)) {
    if (!remote_.contains(ack.device_id)) own_acks << ack;
  }
  for (auto it = remote_.constBegin(); it != remote_.constEnd(); ++it) own_acks << store_->Acks(it.key(), it.value());
  std::sort(own_acks.begin(), own_acks.end(), [](const TagAck &a, const TagAck &b) { return a.device_id == b.device_id ? a.id < b.id : a.device_id < b.device_id; });

  const auto document = [this](const char *name, const char *format, const QJsonObject &content) {
    SyncDocument result;
    result.name = QLatin1String(name);
    result.format = QLatin1String(format);
    result.content = content;
    result.seq = services_.state->ReserveSeq(result.name, SyncDocument::ContentHash(content));
    return result;
  };
  SharedPtr<TagSyncJob> job = std::make_shared<TagSyncJob>(document(TagChangeList::kChangesName, TagChangeList::kChangesFormat, TagChangeList::ChangesToJson(own_changes)),
                                                           document(TagChangeList::kAcksName, TagChangeList::kAcksFormat, TagChangeList::AcksToJson(own_acks)));
  job->own_changes = own_changes;
  job->own_acks = own_acks;
  job->change_stamps = change_stamps_;
  job->ack_stamps = ack_stamps_;
  return job;

}

void TagSyncModule::Finish(SharedPtr<SyncJob> job, int *other_devices, QStringList *errors) {

  const TagSyncJob &tag_job = static_cast<const TagSyncJob&>(*job);
  *other_devices = std::max(*other_devices, tag_job.device_count);
  if (!loaded_ || !enabled_) return;

  change_stamps_ = tag_job.change_stamps;
  ack_stamps_ = tag_job.ack_stamps;
  store_->SetWritten(tag_job.own_changes);
  if (TagChangeList::AcksToJson(tag_job.own_acks) != TagChangeList::AcksToJson(own_acks_)) {
    own_acks_ = tag_job.own_acks;
    services_.state->SetValue(QLatin1String(kStateAcks), QString::fromUtf8(QJsonDocument(TagChangeList::AcksToJson(own_acks_)).toJson(QJsonDocument::Compact)));
  }

  QString file_error;
  const auto add_error = [&file_error](const SyncDocument::RemoteFile &file) {
    if (file_error.isEmpty()) file_error = file.error.isEmpty() ? SyncDocument::DecodeResultText(SyncDocument::DecodeResult::Damaged) : file.error;
  };
  for (const SyncDocument::RemoteFile &file : tag_job.changes) {
    QList<TagChange> changes;
    int skipped = 0;
    if (!file.error.isEmpty() || !TagChangeList::ChangesFromJson(file.document.content, file.device_id, &changes, &skipped)) {
      add_error(file);
      continue;
    }
    if (skipped > 0 || std::any_of(changes.constBegin(), changes.constEnd(), [](const TagChange &change) { return !change.damaged.isEmpty(); })) add_error(file);
    // A time in the future doesn't move the clock. The change counts anyway, times of different devices are never compared.
    for (const TagChange &change : std::as_const(changes)) {
      for (const TagVersion &version : change.fields) {
        const QList<SyncTimestamp> times = version.stamp.Times();
        for (const SyncTimestamp &time : times) services_.clock->Observe(time);
      }
    }
    remote_.insert(file.device_id, changes);
  }
  for (const SyncDocument::RemoteFile &file : tag_job.acks) {
    QList<TagAck> acks;
    int skipped = 0;
    if (file.error.isEmpty() && TagChangeList::AcksFromJson(file.document.content, &acks, &skipped)) acks_.insert(file.device_id, acks);
    else add_error(file);
  }
  if (!file_error.isEmpty()) {
    *errors << QCoreApplication::translate("ResumeSync", "Could not read the tag changes of other devices: %1").arg(file_error);
  }

  QHash<QString, QList<TagAck>> participants;
  for (const QString &device_id : tag_job.participants) participants.insert(device_id, acks_.value(device_id));
  if (store_->CleanUp(participants)) Q_EMIT Changed(kWriteDelayMsec);

  Refresh();

}

void TagSyncModule::SongsUpdated(const QList<qint64> &ids) {

  Q_UNUSED(ids)
  // The songs come in portions while the collection is read, Ready() is emitted after that.
  if (enabled_ && loaded_ && services_.song_tracker->ready()) Refresh();

}

bool TagSyncModule::IsStillSame(const qint64 id, const TagChange &change) const {

  const SyncSongs::Entry entry = services_.songs->entry(id);
  if (!entry.is_valid() || !entry.is_present()) return false;
  if (change.song.length_ms > 0 && entry.ref.length_ms > 0 && qAbs(change.song.length_ms - entry.ref.length_ms) > SongRefIndex::kMaxLengthDifferenceMs) return false;
  return std::any_of(change.song.keys.begin(), change.song.keys.end(), [&entry](const QString &key) { return entry.ref.keys.contains(key); });

}

QList<qint64> TagSyncModule::Candidates(const TagChange &change, bool *certain) const {

  *certain = true;
  const qint64 chosen = chosen_.value(change.ids.first(), -1);
  if (chosen != -1 && services_.songs->entry(chosen).is_present()) return QList<qint64>() << chosen;
  const qint64 known = store_->IdFor(change);
  if (known != -1 && IsStillSame(known, change)) return QList<qint64>() << known;
  const SongRefIndex::Match match = services_.songs->Find(change.song);
  *certain = match.result == SongRefIndex::Result::Found;
  return match.candidates;

}

TagSyncModule::Resolved TagSyncModule::Resolve(const TagChange &change) const {

  Resolved resolved;
  bool certain = false;
  resolved.candidates = Candidates(change, &certain);
  if (resolved.candidates.isEmpty()) return resolved;

  QList<qint64> fitting;
  if (resolved.candidates.count() == 1) {
    if (certain) fitting = resolved.candidates;
  }
  else {
    // The path and the values in the files must not contradict each other, as they do when two songs of an album were swapped.
    QList<qint64> with_file;
    QList<qint64> with_old_values;
    QList<qint64> with_new_values;
    for (const qint64 id : std::as_const(resolved.candidates)) {
      const SyncSongs::Entry entry = services_.songs->entry(id);
      if (!entry.ref.files.isEmpty() && change.song.files.contains(entry.ref.files.first())) with_file << id;
      const auto file = files_.constFind(id);
      if (file == files_.constEnd() || !file->valid) continue;
      bool has_old = false;
      bool has_new = false;
      bool differs = false;
      for (auto it = change.fields.constBegin(); it != change.fields.constEnd(); ++it) {
        if (it.key() == "filename"_L1) continue;
        const QStringList value = file->values.value(it.key());
        if (it.value().old.contains(value)) has_old = true;
        else if (value == it.value().value) has_new = true;
        else differs = true;
      }
      if (differs) continue;
      if (has_old) with_old_values << id;
      else if (has_new) with_new_values << id;
    }
    // After two titles were swapped, the other song already has the new value.
    const QList<qint64> with_values = with_old_values.isEmpty() ? with_new_values : with_old_values;
    if (with_file.isEmpty() || with_values.isEmpty()) {
      fitting = with_file + with_values;
    }
    else {
      std::copy_if(with_file.constBegin(), with_file.constEnd(), std::back_inserter(fitting), [&with_values](const qint64 id) { return with_values.contains(id); });
    }
  }

  if (fitting.count() == 1) {
    resolved.match = TagProposal::Match::Certain;
    resolved.id = fitting.first();
  }
  else {
    resolved.match = TagProposal::Match::Uncertain;
  }
  return resolved;

}

bool TagSyncModule::IsOpen(const TagChange &change) const {

  const qint64 id = store_->IdFor(change);
  if (id == -1) return true;
  if (change.cover != TagChange::Cover::Unchanged) {
    TagStamp stamp;
    stamp.Add(change.cover_time);
    if (!store_->info(id).cover_seen.Contains(stamp)) return true;
  }
  const TagChangeRules rules = store_->rules();
  for (auto it = change.fields.constBegin(); it != change.fields.constEnd(); ++it) {
    if (rules.Ack(store_->state(id, it.key()), it.value()) == TagAckResult::None) return true;
  }
  return false;

}

QSet<qint64> TagSyncModule::NeededSongs() const {

  QSet<qint64> ids;
  for (const QList<TagChange> &changes : remote_) {
    for (const TagChange &change : changes) {
      if (!IsOpen(change)) continue;
      bool certain = false;
      const QList<qint64> candidates = Candidates(change, &certain);
      for (const qint64 id : candidates) ids.insert(id);
    }
  }
  const QList<qint64> reopened = store_->reopened_ids();
  for (const qint64 id : reopened) {
    if (services_.songs->entry(id).is_present()) ids.insert(id);
  }
  return ids;

}

TagSyncModule::FileValues TagSyncModule::ReadFile(const SharedPtr<TaggerClient> tagger_client, const Song &song, const FileValues &known) {

  FileValues file;
  file.song = song;
  const QFileInfo info(song.url().toLocalFile());
  if (!song.is_valid() || !TagTableEditor::IsSupported(song) || !info.isFile()) return file;
  file.size = info.size();
  file.modified = info.lastModified().toMSecsSinceEpoch();
  // The lyrics can be in the database, so the song has to be the same too.
  if (known.valid && known.song.url() == song.url() && known.size == file.size && known.modified == file.modified && known.song.lyrics() == song.lyrics() && known.song.synced_lyrics() == song.synced_lyrics()) return known;
  QMap<QString, QStringList> properties;
  const Song read_song = TagTableEditor::ReadSong(tagger_client, song, &properties, &file.valid);
  if (file.valid) file.values = TagChangeValues::FromTableSong(TagTableEditor::TableSong(read_song, properties));
  return file;

}

TagSyncModule::FileValuesMap TagSyncModule::ReadFiles(const SharedPtr<CollectionBackend> collection_backend, const SharedPtr<TaggerClient> tagger_client, const QHash<qint64, int> &collection_ids, const FileValuesMap &known) {

  QHash<int, qint64> ids;
  for (auto it = collection_ids.constBegin(); it != collection_ids.constEnd(); ++it) ids.insert(it.value(), it.key());
  FileValuesMap files;
  const QList<int> all = ids.keys();
  constexpr qsizetype kPortion = 500;
  for (qsizetype i = 0; i < all.count(); i += kPortion) {
    const SongList songs = collection_backend->GetSongsById(all.mid(i, kPortion));
    for (const Song &song : songs) {
      const qint64 id = ids.value(song.id(), -1);
      if (id != -1) files.insert(id, ReadFile(tagger_client, song, known.value(id)));
    }
  }
  collection_backend->Close();
  return files;

}

void TagSyncModule::Refresh() {

  if (!enabled_ || !loaded_ || !services_.song_tracker->ready()) return;
  if (reading_) {
    read_again_ = true;
    return;
  }

  QHash<qint64, int> collection_ids;
  FileValuesMap known;
  const QSet<qint64> ids = NeededSongs();
  for (const qint64 id : ids) {
    const SyncSongs::Entry entry = services_.songs->entry(id);
    if (!entry.is_present()) continue;
    collection_ids.insert(id, entry.collection_id);
    if (files_.contains(id)) known.insert(id, files_.value(id));
  }
  files_ = known;
  if (collection_ids.isEmpty()) {
    Build();
    return;
  }

  reading_ = true;
  QFutureWatcher<FileValuesMap> *future_watcher = new QFutureWatcher<FileValuesMap>(this);
  QObject::connect(future_watcher, &QFutureWatcher<FileValuesMap>::finished, this, [this, future_watcher]() {
    const FileValuesMap files = future_watcher->result();
    future_watcher->deleteLater();
    reading_ = false;
    GotFiles(files);
  });
  future_watcher->setFuture(QtConcurrent::run(&TagSyncModule::ReadFiles, collection_backend_, tagger_client_, collection_ids, known));

}

void TagSyncModule::GotFiles(const FileValuesMap &files) {

  if (!enabled_) return;
  files_ = files;
  if (read_again_) {
    // Something changed meanwhile, the values may be old.
    read_again_ = false;
    Refresh();
    return;
  }
  Build();

}

QMap<QString, QList<TagVersion>> TagSyncModule::Versions(const qint64 id, const QList<TagChange> &changes) const {

  QMap<QString, QList<TagVersion>> versions;
  for (const TagChange &change : changes) {
    for (auto it = change.fields.constBegin(); it != change.fields.constEnd(); ++it) versions[it.key()] << it.value();
  }
  const QStringList reopened = store_->reopened_fields(id);
  for (const QString &field : reopened) {
    const QList<TagVersion> list = store_->reopened(id, field);
    for (const TagVersion &version : list) {
      const QList<TagVersion> present = versions.value(field);
      if (std::none_of(present.constBegin(), present.constEnd(), [&version](const TagVersion &other) { return other.stamp == version.stamp && other.value == version.value; })) versions[field] << version;
    }
  }
  return versions;

}

void TagSyncModule::Build() {

  proposals_.clear();
  QMap<qint64, QList<TagChange>> by_song;
  for (const QList<TagChange> &changes : std::as_const(remote_)) {
    for (const TagChange &change : changes) {
      if (!IsOpen(change)) continue;
      const Resolved resolved = Resolve(change);
      if (resolved.match == TagProposal::Match::Certain) {
        by_song[resolved.id] << change;
        continue;
      }
      TagProposal proposal;
      proposal.match = resolved.match;
      proposal.candidates = resolved.candidates;
      proposal.changes << change;
      proposal.unsupported = change.unsupported;
      proposal.cover = change.cover;
      proposal.cover_time = change.cover_time;
      proposals_ << proposal;
    }
  }
  const QList<qint64> reopened = store_->reopened_ids();
  for (const qint64 id : reopened) {
    if (services_.songs->entry(id).is_present() && !by_song.contains(id)) by_song.insert(id, QList<TagChange>());
  }

  const TagChangeRules rules = store_->rules();
  bool state_changed = false;
  {
    SyncState::Transaction transaction(*services_.state);
    for (auto it = by_song.constBegin(); it != by_song.constEnd(); ++it) {
      const qint64 id = it.key();
      const auto file = files_.constFind(id);
      // It's read with the next refresh, or the song was deleted meanwhile.
      if (file == files_.constEnd()) continue;
      TagProposal proposal;
      proposal.match = TagProposal::Match::Certain;
      proposal.song_id = id;
      proposal.song = file->song;
      proposal.writable = file->valid;
      proposal.changes = it.value();
      for (const TagChange &change : it.value()) {
        proposal.unsupported << change.unsupported;
        if (change.cover == TagChange::Cover::Unchanged) continue;
        TagStamp stamp;
        stamp.Add(change.cover_time);
        if (store_->info(id).cover_seen.Contains(stamp) || change.cover_time < proposal.cover_time) continue;
        proposal.cover = change.cover;
        proposal.cover_time = change.cover_time;
      }
      proposal.unsupported.removeDuplicates();

      const QMap<QString, QList<TagVersion>> versions = Versions(id, it.value());
      for (auto version = versions.constBegin(); version != versions.constEnd(); ++version) {
        TagProposal::Field field;
        field.field = version.key();
        field.supported = TagChangeValues::IsSupported(file->song, field.field);
        field.here = file->values.value(field.field);
        const TagFieldState state = store_->state(id, field.field);
        field.decision = rules.Decide(state, field.here, version.value());
        if (field.decision.result == TagDecision::Result::Nothing) continue;
        if (field.decision.result == TagDecision::Result::Merge && file->valid) {
          for (const TagChange &change : it.value()) store_->AddNames(id, change);
          store_->SetState(id, field.field, rules.Applied(state, field.here, field.decision));
          state_changed = true;
          continue;
        }
        proposal.fields << field;
      }
      if (!proposal.fields.isEmpty() || !proposal.unsupported.isEmpty() || proposal.cover != TagChange::Cover::Unchanged) proposals_ << proposal;
    }
    transaction.Commit();
  }
  if (state_changed) Q_EMIT Changed(kWriteDelayMsec);
  Q_EMIT ProposalsChanged();

}

int TagSyncModule::open_count() const {
  return static_cast<int>(std::count_if(proposals_.begin(), proposals_.end(), [](const TagProposal &proposal) {
    return proposal.match == TagProposal::Match::Uncertain || (proposal.match == TagProposal::Match::Certain && (proposal.cover != TagChange::Cover::Unchanged || std::any_of(proposal.fields.begin(), proposal.fields.end(), [](const TagProposal::Field &field) { return field.supported; })));
  }));
}

const TagProposal *TagSyncModule::FindProposal(const qint64 song_id) const {
  const auto it = std::find_if(proposals_.begin(), proposals_.end(), [song_id](const TagProposal &proposal) { return proposal.match == TagProposal::Match::Certain && proposal.song_id == song_id; });
  return it == proposals_.end() ? nullptr : &*it;
}

qint64 TagSyncModule::SongId(const Song &song) const { return song.is_valid() ? services_.songs->IdOf(song) : -1; }

QString TagSyncModule::FileName(const qint64 song_id) const {
  const auto file = files_.constFind(song_id);
  return file == files_.constEnd() ? QString() : file->song.url().toLocalFile().section(u'/', -2);
}

void TagSyncModule::ChooseSong(const TagChange &change, const qint64 song_id) {
  chosen_.insert(change.ids.first(), song_id);
  Refresh();
}

void TagSyncModule::StateChanged() {
  Q_EMIT Changed(kWriteDelayMsec);
  Refresh();
}

QList<TagChangeEdit> TagSyncModule::Accept(const QList<Choice> &choices) {

  QList<TagChangeEdit> edits;
  staged_.clear();
  // The user decided without knowing of these.
  const QSet<qint64> changed = AbsorbJournal();
  bool state_changed = false;
  SyncState::Transaction transaction(*services_.state);
  for (const Choice &choice : choices) {
    const TagProposal *proposal = FindProposal(choice.song_id);
    if (!proposal || !proposal->writable || changed.contains(choice.song_id)) continue;
    const auto field = std::find_if(proposal->fields.begin(), proposal->fields.end(), [&choice](const TagProposal::Field &f) { return f.field == choice.field; });
    const QStringList value = TagFieldValue::Normalize(choice.field, choice.value);
    if (field == proposal->fields.end() || !field->supported || !TagFieldValue::IsValid(choice.field, value)) continue;
    for (const TagChange &change : proposal->changes) store_->AddNames(choice.song_id, change);
    if (value == field->here) {
      store_->SetState(choice.song_id, choice.field, store_->rules().Edited(store_->state(choice.song_id, choice.field), field->here, value, store_->Now(), field->decision.versions));
      state_changed = true;
      continue;
    }
    Staged staged;
    staged.decision = field->decision;
    staged.here = field->here;
    staged.value = value;
    staged.everywhere = field->decision.result != TagDecision::Result::Successor || value != field->decision.value;
    staged_[choice.song_id].insert(choice.field, staged);
    edits << TagChangeEdit{proposal->song.url(), choice.field, field->here, value};
  }
  transaction.Commit();
  if (state_changed || !changed.isEmpty()) StateChanged();
  return edits;

}

void TagSyncModule::Decline(const QList<Choice> &choices) {

  {
    SyncState::Transaction transaction(*services_.state);
    for (const Choice &choice : choices) {
      const TagProposal *proposal = FindProposal(choice.song_id);
      if (!proposal) continue;
      for (const TagProposal::Field &field : proposal->fields) {
        if (field.field != choice.field) continue;
        for (const TagChange &change : proposal->changes) store_->AddNames(choice.song_id, change);
        store_->SetState(choice.song_id, field.field, store_->rules().Declined(store_->state(choice.song_id, field.field), field.decision.versions));
      }
    }
    transaction.Commit();
  }
  StateChanged();

}

void TagSyncModule::CoverSeen(const qint64 song_id) {

  const TagProposal *proposal = FindProposal(song_id);
  if (!proposal) return;
  const QList<TagChange> changes = proposal->changes;
  for (const TagChange &change : changes) {
    if (change.cover == TagChange::Cover::Unchanged) continue;
    store_->AddNames(song_id, change);
    store_->SetCoverSeen(song_id, change.cover_time);
  }
  Refresh();

}

void TagSyncModule::EditsDiscarded() {
  staged_.clear();
  ++discarded_;
  journal_timer_->start(kJournalDelayMsec);
}

void TagSyncModule::TagsSaved(const QList<QUrl> &old_urls, const SongList &songs, const bool undone) {

  if (!enabled_ || !loaded_) return;
  QHash<qint64, Song> to_read;
  QHash<qint64, QMap<QString, Staged>> saved;
  bool renamed = false;
  const auto name_of = [](const QUrl &url) {
    Song song;
    song.set_url(url);
    return TagChangeValues::FromTableSong(song).value(u"filename"_s);
  };
  // Only the last saving can be taken back.
  if (!undone) undo_.clear();
  {
    SyncState::Transaction transaction(*services_.state);
    for (qsizetype i = 0; i < songs.count(); ++i) {
      const Song &song = songs.at(i);
      const QUrl old_url = old_urls.value(i, song.url());
      // The collection may not know the new name yet.
      qint64 id = services_.songs->IdOfCollectionId(song.id());
      if (id == -1) id = services_.songs->IdOfFile(old_url);
      if (id == -1) id = services_.songs->IdOfFile(song.url());
      if (id == -1) continue;
      const bool settled = undone ? undo_.value(id).contains(u"filename"_s) : staged_.value(id).contains(u"filename"_s);
      if (undone ? undo_.contains(id) : staged_.contains(id)) {
        to_read.insert(id, song);
        // The window can be closed before the files are read.
        if (!undone) saved.insert(id, staged_.take(id));
      }
      // The tagger doesn't rename files, so this is not in the journal.
      const QStringList old_name = name_of(old_url);
      const QStringList name = name_of(song.url());
      if (settled || name == old_name) continue;
      store_->AddEdits(id, QList<TagChangeStore::Edit>() << TagChangeStore::Edit{u"filename"_s, old_name, name});
      renamed = true;
    }
    transaction.Commit();
  }
  if (renamed) StateChanged();
  if (to_read.isEmpty()) return;

  // The files are read again: what counts is what is in them.
  const SharedPtr<TaggerClient> tagger_client = tagger_client_;
  ++saved_reads_;
  const int discarded = discarded_;
  QFutureWatcher<FileValuesMap> *future_watcher = new QFutureWatcher<FileValuesMap>(this);
  QObject::connect(future_watcher, &QFutureWatcher<FileValuesMap>::finished, this, [this, future_watcher, saved, undone, discarded]() {
    const FileValuesMap files = future_watcher->result();
    future_watcher->deleteLater();
    --saved_reads_;
    QHash<qint64, QMap<QString, Staged>> rest = saved;
    SavedFilesRead(files, &rest, undone);
    // What wasn't saved can still be saved while the window has these files.
    if (discarded == discarded_) {
      for (auto it = rest.constBegin(); it != rest.constEnd(); ++it) {
        if (!it.value().isEmpty() && !staged_.contains(it.key())) staged_.insert(it.key(), it.value());
      }
    }
    JournalTimeout();
    StateChanged();
  });
  future_watcher->setFuture(QtConcurrent::run([tagger_client, to_read]() {
    FileValuesMap files;
    for (auto it = to_read.constBegin(); it != to_read.constEnd(); ++it) files.insert(it.key(), ReadFile(tagger_client, it.value(), FileValues()));
    return files;
  }));

}

void TagSyncModule::SavedFilesRead(const FileValuesMap &files, QHash<qint64, QMap<QString, Staged>> *saved, const bool undone) {

  // The fields that are settled here, the journal has the same changes.
  QHash<qint64, QStringList> settled;
  {
    SyncState::Transaction transaction(*services_.state);
    for (auto file = files.constBegin(); file != files.constEnd(); ++file) {
      if (!file->valid) continue;
      const qint64 id = file.key();
      if (undone) {
        const QMap<QString, Undo> fields = undo_.take(id);
        for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
          const Undo &undo = it.value();
          // Only when it really is back, and nothing else happened with the field since.
          if (file->values.value(it.key()) != undo.here || store_->state(id, it.key()).stamp != undo.after.stamp) continue;
          const bool own_change = undo.before.stamp.Time(own_device_id()) != undo.after.stamp.Time(own_device_id());
          store_->SetState(id, it.key(), store_->rules().Undone(undo.before, undo.after, undo.here, own_change ? store_->Now() : SyncTimestamp()));
          if (!own_change) store_->Reopen(id, it.key(), undo.versions);
          settled[id] << it.key();
        }
        continue;
      }
      QMap<QString, Staged> &fields = (*saved)[id];
      const QStringList names = fields.keys();
      for (const QString &field : names) {
        const Staged staged = fields.value(field);
        const QStringList value = file->values.value(field);
        // It wasn't saved, for example because the user removed it from the changes.
        if (value == staged.here) continue;
        fields.remove(field);
        settled[id] << field;
        const TagFieldState before = store_->state(id, field);
        const TagChangeRules rules = store_->rules();
        TagFieldState after;
        // What the user corrected by hand is a change of this device on top of the others.
        if (staged.everywhere || value != staged.value) after = rules.Edited(before, staged.here, value, store_->Now(), staged.decision.versions);
        else after = rules.Applied(before, staged.here, staged.decision);
        // A text that is too long can't be offered.
        if (after.own && !TagFieldValue::IsValid(field, value)) after.own = false;
        store_->SetState(id, field, after);
        undo_[id].insert(field, Undo{before, after, staged.here, staged.decision.versions});
      }
    }
    transaction.Commit();
  }

  if (settled.isEmpty()) return;
  const QList<TagChangeJournal::Entry> entries = journal_->Entries();
  for (const TagChangeJournal::Entry &entry : entries) {
    qint64 id = JournalSong(entry.filename, entry.keys);
    if (id == -1) {
      const auto file = std::find_if(files.constBegin(), files.constEnd(), [&entry](const FileValues &values) { return values.song.url().toLocalFile() == entry.filename; });
      if (file != files.constEnd()) id = file.key();
    }
    if (settled.contains(id)) journal_->RemoveFields(entry, settled.value(id));
  }

}

qint64 TagSyncModule::JournalSong(const QString &filename, const QStringList &keys) const {

  const qint64 id = services_.songs->IdOfFile(QUrl::fromLocalFile(filename));
  if (id != -1) return id;
  // Renamed meanwhile. A file that still exists is not in the collection, it can be a copy of a song that is.
  if (QFileInfo::exists(filename)) return -1;
  SongRef ref;
  ref.keys = keys;
  const SongRefIndex::Match match = services_.songs->Find(ref);
  return match.result == SongRefIndex::Result::Found ? match.id : -1;

}

bool TagSyncModule::IsPending(const qint64 id, const QMap<QString, QStringList> &before, const QMap<QString, QStringList> &after) const {

  const QMap<QString, Staged> staged = staged_.value(id);
  const QMap<QString, Undo> undo = undo_.value(id);
  for (auto it = after.constBegin(); it != after.constEnd(); ++it) {
    const QStringList old_value = before.value(it.key());
    if (it.value() == old_value) continue;
    if (staged.contains(it.key())) return true;
    const auto undo_field = undo.constFind(it.key());
    if (undo_field != undo.constEnd() && undo_field->here == it.value() && undo_field->after.known == old_value) return true;
  }
  return false;

}

QSet<qint64> TagSyncModule::AbsorbJournal() {

  QSet<qint64> changed;
  if (!enabled_ || !loaded_ || saved_reads_ > 0 || !services_.song_tracker->ready()) return changed;
  const QList<TagChangeJournal::Entry> entries = journal_->Entries();
  if (entries.isEmpty()) return changed;

  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  QStringList finished;
  bool pending = false;
  {
    SyncState::Transaction transaction(*services_.state);
    for (const TagChangeJournal::Entry &entry : entries) {
      const qint64 age = now - TagChangeJournal::Time(entry);
      const qint64 id = JournalSong(entry.filename, entry.keys);
      QMap<QString, QStringList> after = entry.after;
      bool readable = true;
      if (id != -1 && !entry.done) {
        // The program ended while the file was written, or it couldn't be read: what counts is what is in it.
        Song song;
        QMap<QString, QStringList> properties;
        readable = tagger_client_->ReadFileBlocking(entry.filename, song, &properties).success() && song.is_valid();
        if (readable) after = TagChangeJournal::Values(song, properties);
      }
      if (id == -1 || !readable) {
        // The file isn't in the collection, or it's gone.
        if (age > kKeepJournalMs) finished << entry.name;
        continue;
      }
      // When it isn't taken back after a while, it was a change like any other.
      if (IsPending(id, entry.before, after) && (staged_.contains(id) || age < kUndoMs)) {
        pending = true;
        continue;
      }
      QList<TagChangeStore::Edit> edits;
      for (auto it = entry.before.constBegin(); it != entry.before.constEnd(); ++it) {
        const auto value = after.constFind(it.key());
        if (value == after.constEnd() || *value == it.value()) continue;
        // The new text only replaced the one of the other kind, because the file has one field for both. Nobody removed it.
        const QString other = it.key() == "lyrics"_L1 ? u"synced_lyrics"_s : it.key() == "synced_lyrics"_L1 ? u"lyrics"_s : QString();
        if (value->isEmpty() && !other.isEmpty() && !after.value(other).isEmpty() && after.value(other) != entry.before.value(other)) continue;
        edits << TagChangeStore::Edit{it.key(), it.value(), *value};
      }
      const TagChange::Cover cover = entry.cover == TagWriteObserver::Cover::Set ? TagChange::Cover::Set : entry.cover == TagWriteObserver::Cover::Removed ? TagChange::Cover::Removed : TagChange::Cover::Unchanged;
      if (!edits.isEmpty() || cover != TagChange::Cover::Unchanged) {
        store_->AddEdits(id, edits, entry.keys, cover);
        changed.insert(id);
      }
      finished << entry.name;
    }
    // Before the commit the entries are still there, so nothing is lost. Twice only makes a newer stamp for the same value.
    transaction.Commit();
  }
  for (const QString &name : std::as_const(finished)) journal_->Remove(name);
  if (pending) journal_timer_->start(kJournalRetryMsec);
  return changed;

}

void TagSyncModule::JournalTimeout() {
  if (!AbsorbJournal().isEmpty()) StateChanged();
}
