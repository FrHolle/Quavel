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
#include <memory>

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include "core/logging.h"
#include "core/settings.h"
#include "playlistsyncmodule.h"
#include "resumesync.h"
#include "syncfolder.h"
#include "syncsongs.h"
#include "syncsongtracker.h"
#include "syncstate.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr int kWriteDelayMsec = 30 * 1000;
// Removing a playlist, and restoring one, are single actions.
constexpr int kActionDelayMsec = 3 * 1000;
constexpr int kBusyDelayMsec = 1000;
constexpr int kSongsChangedDelayMsec = 2000;

constexpr char kStateDevice[] = "playlists/device";
constexpr char kStateJoined[] = "playlists/joined";
constexpr char kStateWritten[] = "playlists/written";
constexpr char kStateLastRun[] = "playlists/last_run";

class PlaylistSyncJob : public SyncJob {
 public:
  struct File {
    File() : index(0), changed(false) {}
    int index;
    bool changed;
    SyncDocument document;
  };

  PlaylistSyncJob(const QList<File> &files, const SyncDocument::FileStamps &file_stamps, const SyncTimestamp &latest) : files_(files), latest_(latest), stamps(file_stamps), device_count(0) {}

  bool Run(const SyncFolder &folder, const Context &context, QString *error) override {
    QStringList names;
    for (int i = 0; i < SyncPlaylists::kFileCount; ++i) names << SyncPlaylists::FileName(i);
    others = SyncDocument::ReadOthers(folder, context.device_id, context.identity, names, QLatin1String(SyncPlaylists::kFormat), SyncPlaylists::kVersion, &stamps);
    device_count = static_cast<int>(folder.OtherDevices(context.device_id).count());
    return Write(folder, context, error);
  }

  bool RunOnQuit(const SyncFolder &folder, const Context &context, QString *error) override { return Write(folder, context, error); }

 private:
  bool Write(const SyncFolder &folder, const Context &context, QString *error) {
    for (const File &file : std::as_const(files_)) {
      const bool exists = folder.HasDeviceFile(context.device_id, file.document.name);
      if (exists ? !file.changed : file.document.content["lists"_L1].toArray().isEmpty() && file.document.content["items"_L1].toArray().isEmpty()) continue;
      const SyncDocument::WriteResult result = file.document.WriteOwn(folder, context.device_id, context.identity, context.app, error);
      if (result == SyncDocument::WriteResult::Error) return false;
      if (result == SyncDocument::WriteResult::Copied) {
        profile_copied = true;
        return true;
      }
    }
    for (const File &file : std::as_const(files_)) written.insert(file.index, file.document.seq);
    if (!files_.isEmpty()) written_time = latest_;
    return true;
  }

 private:
  QList<File> files_;
  SyncTimestamp latest_;

 public:
  SyncDocument::FileStamps stamps;
  QList<SyncDocument::RemoteFile> others;
  QHash<int, qint64> written;
  SyncTimestamp written_time;
  int device_count;
};

bool Exec(QSqlQuery *q) {
  if (q->exec()) return true;
  qLog(Error) << "Sync playlists:" << q->lastError().text();
  return false;
}

}  // namespace

PlaylistSyncModule::PlaylistSyncModule(LocalPlaylists *playlists, QObject *parent)
    : SyncModule(parent),
      playlists_(playlists),
      process_timer_(new QTimer(this)),
      enabled_(false),
      joined_(false),
      loaded_(false),
      processed_(false),
      cleaned_ms_(0),
      missing_(0),
      not_synced_(0),
      changed_(true),
      songs_updated_(true) {

  playlists_->setParent(this);
  written_seqs_.fill(-1);
  process_timer_->setSingleShot(true);
  QObject::connect(process_timer_, &QTimer::timeout, this, &PlaylistSyncModule::ProcessNext);

}

PlaylistSyncModule::~PlaylistSyncModule() = default;

void PlaylistSyncModule::Init(const SyncServices &services) {

  services_ = services;
  lists_.reset(new SyncPlaylists(services_.clock, this, [this](const SongRef &song) { return FindSong(song); }));

  Settings s;
  s.beginGroup(ResumeSync::kSettingsGroup);
  enabled_ = s.value(kPlaylists, false).toBool();
  s.endGroup();

  QObject::connect(services_.song_tracker, &SyncSongTracker::ReadingStarted, this, &PlaylistSyncModule::ReadingStarted);
  QObject::connect(services_.song_tracker, &SyncSongTracker::SongsUpdated, this, &PlaylistSyncModule::SongsUpdated);
  QObject::connect(services_.song_tracker, &SyncSongTracker::Ready, this, &PlaylistSyncModule::EnsureProcessed);
  QObject::connect(playlists_, &LocalPlaylists::Changed, this, &PlaylistSyncModule::PlaylistChanged);
  QObject::connect(playlists_, &LocalPlaylists::Removed, this, &PlaylistSyncModule::PlaylistRemoved);
  QObject::connect(playlists_, &LocalPlaylists::Saved, this, &PlaylistSyncModule::PlaylistSaved);

}

void PlaylistSyncModule::SetEnabled(const bool enabled) {

  Settings s;
  s.beginGroup(ResumeSync::kSettingsGroup);
  s.setValue(kPlaylists, enabled);
  s.endGroup();

  if (enabled == enabled_) return;
  enabled_ = enabled;
  preview_ = Preview();
  // The playlists are read again when it's turned on.
  ReadingStarted();
  Q_EMIT EnabledChanged();
  EnsureProcessed();
  Q_EMIT StatusChanged();

}

bool PlaylistSyncModule::StateOpened(QString *error) {

  if (loaded_) return true;

  if (!services_.state->EnsureSchema(u"playlists"_s, {{
        u"CREATE TABLE playlists_registers (device TEXT NOT NULL, list TEXT NOT NULL, item TEXT NOT NULL, gone INTEGER NOT NULL, register TEXT NOT NULL, PRIMARY KEY (device, list, item)) WITHOUT ROWID"_s,
        u"CREATE TABLE playlists_local (list TEXT PRIMARY KEY, playlist TEXT NOT NULL, name TEXT NOT NULL, hidden INTEGER NOT NULL, shown TEXT NOT NULL)"_s
      }}, error)) {
    return false;
  }

  QList<SyncPlaylists::Row> rows;
  QHash<QString, SyncPlaylists::Local> locals;
  QSqlQuery q(services_.state->db());
  q.setForwardOnly(true);
  if (!q.exec(u"SELECT device, item, gone, register FROM playlists_registers"_s)) {
    if (error) *error = q.lastError().text();
    return false;
  }
  while (q.next()) {
    SyncPlaylists::Row row;
    row.device = q.value(0).toString();
    row.gone_ms = q.value(2).toLongLong();
    row.reg = SyncPlaylists::Register::FromJson(QJsonDocument::fromJson(q.value(3).toString().toUtf8()).object(), q.value(1).toString().isEmpty());
    if (row.reg.is_valid()) rows << row;
  }
  if (!q.exec(u"SELECT list, playlist, name, hidden, shown FROM playlists_local"_s)) {
    if (error) *error = q.lastError().text();
    return false;
  }
  while (q.next()) {
    SyncPlaylists::Local local;
    local.playlist = q.value(1).toString();
    local.name = q.value(2).toString();
    local.hidden = q.value(3).toBool();
    local.shown = q.value(4).toString().split(u' ', Qt::SkipEmptyParts);
    locals.insert(q.value(0).toString(), local);
  }
  q.finish();
  lists_->Load(rows, locals);
  joined_ = services_.state->Value(QLatin1String(kStateJoined)) == "1"_L1;

  const SyncTimestamp latest = lists_->LatestTimestamp();
  if (latest.is_valid()) services_.clock->Restore(SyncTimestamp(latest.ms(), latest.counter(), services_.clock->device_id()));

  loaded_ = true;
  const QString state_device_id = services_.state->Value(QLatin1String(kStateDevice));
  if (state_device_id.isEmpty()) {
    services_.state->SetValue(QLatin1String(kStateDevice), services_.clock->device_id());
  }
  else if (state_device_id != services_.clock->device_id()) {
    // The device got a new id while this was turned off.
    services_.state->ForgetSeqs(u"playlists-"_s);
    DeviceIdChanged(services_.clock->device_id());
  }
  return true;

}

void PlaylistSyncModule::DeviceIdChanged(const QString &device_id) {

  if (!loaded_) return;
  const QString old_device_id = services_.state->Value(QLatin1String(kStateDevice));
  if (old_device_id == device_id) return;
  SyncState::Transaction transaction(*services_.state);
  lists_->ChangeDevice(old_device_id, SyncTimestamp::FromString(services_.state->Value(QLatin1String(kStateWritten))));
  services_.state->SetValue(QLatin1String(kStateDevice), device_id);
  transaction.Commit();
  stamps_.clear();
  written_seqs_.fill(-1);
  changed_ = true;

}

void PlaylistSyncModule::SaveRow(const SyncPlaylists::Row &row) {

  QSqlQuery &q = services_.state->Prepared(u"INSERT OR REPLACE INTO playlists_registers (device, list, item, gone, register) VALUES (?, ?, ?, ?, ?)"_s);
  q.addBindValue(row.device);
  q.addBindValue(row.reg.list);
  q.addBindValue(row.reg.is_head() ? u""_s : row.reg.item);
  q.addBindValue(row.gone_ms);
  q.addBindValue(QString::fromUtf8(QJsonDocument(row.reg.ToJson()).toJson(QJsonDocument::Compact)));
  Exec(&q);

}

void PlaylistSyncModule::RemoveRow(const QString &device, const QString &list, const QString &item) {

  QSqlQuery &q = services_.state->Prepared(u"DELETE FROM playlists_registers WHERE device = ? AND list = ? AND item = ?"_s);
  q.addBindValue(device);
  q.addBindValue(list);
  q.addBindValue(item.isEmpty() ? u""_s : item);
  Exec(&q);

}

void PlaylistSyncModule::SaveLocal(const QString &list, const SyncPlaylists::Local &local) {

  QSqlQuery &q = services_.state->Prepared(u"INSERT OR REPLACE INTO playlists_local (list, playlist, name, hidden, shown) VALUES (?, ?, ?, ?, ?)"_s);
  const auto text = [](const QString &value) { return value.isNull() ? u""_s : value; };
  q.addBindValue(list);
  q.addBindValue(text(local.playlist));
  q.addBindValue(text(local.name));
  q.addBindValue(local.hidden ? 1 : 0);
  q.addBindValue(text(local.shown.join(u' ')));
  Exec(&q);

}

void PlaylistSyncModule::RemoveLocal(const QString &list) {

  QSqlQuery &q = services_.state->Prepared(u"DELETE FROM playlists_local WHERE list = ?"_s);
  q.addBindValue(list);
  Exec(&q);

}

qint64 PlaylistSyncModule::FindSong(const SongRef &song) const {

  const SongRefIndex::Match match = services_.songs->Find(song);
  return match.result == SongRefIndex::Result::Found ? match.id : -1;

}

void PlaylistSyncModule::ReadingStarted() {

  processed_ = false;
  process_timer_->stop();
  contents_.clear();
  dirty_.clear();
  pending_.clear();

}

void PlaylistSyncModule::EnsureProcessed() {

  if (processed_ || !loaded_ || !enabled_ || !services_.song_tracker->ready() || process_timer_->isActive()) return;
  const QStringList playlists = playlists_->playlists();
  dirty_ = QSet<QString>(playlists.begin(), playlists.end());
  // One after the other, so the window doesn't hang with many playlists.
  process_timer_->start(0);

}

void PlaylistSyncModule::ProcessNext() {

  if (!loaded_ || !enabled_ || !services_.song_tracker->ready()) return;

  if (!processed_) {
    for (const QString &playlist : QSet<QString>(dirty_)) {
      const LocalPlaylists::Access access = playlists_->CheckAccess(playlist);
      if (access == LocalPlaylists::Access::Busy) continue;
      dirty_.remove(playlist);
      if (access == LocalPlaylists::Access::Ready) ReadContent(playlist);
      process_timer_->start(0);
      return;
    }
    if (!dirty_.isEmpty()) {
      process_timer_->start(kBusyDelayMsec);
      return;
    }
    processed_ = true;
    if (joined_) {
      {
        SyncState::Transaction transaction(*services_.state);
        CheckLocals();
        const QStringList playlists = contents_.keys();
        for (const QString &playlist : playlists) TakePlaylist(playlist, SyncPlaylists::Joining::No);
        transaction.Commit();
      }
      ProjectAll();
    }
    Q_EMIT Changed(0);
    Q_EMIT StatusChanged();
    return;
  }

  if (!joined_) return;
  TakeChanges();
  const QSet<QString> pending = std::exchange(pending_, QSet<QString>());
  for (const QString &list : pending) Project(list);
  Q_EMIT StatusChanged();

}

void PlaylistSyncModule::SongsUpdated() {

  songs_updated_ = true;
  // Songs that are new or have other tags can fit to items that were missing.
  if (!active()) return;
  const QStringList lists = lists_->lists();
  pending_ = QSet<QString>(lists.begin(), lists.end());
  process_timer_->start(kSongsChangedDelayMsec);

}

void PlaylistSyncModule::ReadContent(const QString &playlist) { contents_.insert(playlist, MakeContent(playlist)); }

PlaylistSyncModule::Content PlaylistSyncModule::MakeContent(const QString &playlist) const {

  const LocalPlaylists::List list = playlists_->Read(playlist);
  Content content;
  content.name = list.name;
  content.items.reserve(list.entries.count());
  for (const LocalPlaylists::Entry &entry : list.entries) {
    Item item;
    item.id = entry.id;
    if (entry.song.source() == Song::Source::Collection) {
      item.song_id = services_.songs->IdOf(entry.song);
      item.song = item.song_id != -1 ? services_.songs->entry(item.song_id).ref : SongRef::FromSong(entry.song);
    }
    else if (entry.song.source() == Song::Source::LocalFile) {
      item.song = SongRef::FromSong(entry.song);
    }
    if (entry.song.url().isLocalFile()) item.file = entry.song.url().toLocalFile();
    content.items << item;
  }
  return content;

}

// Whether an item isn't in the playlist anymore only because its song is missing: then it stays on the other devices.
bool PlaylistSyncModule::IsUnavailable(const QString &playlist, const QString &item, const SongRef &song) const {

  const Content content = contents_.value(playlist);
  const auto it = std::find_if(content.items.begin(), content.items.end(), [&item](const Item &known) { return known.id == item; });
  if (it != content.items.end()) {
    return (it->song_id != -1 && !services_.songs->entry(it->song_id).is_present()) || !playlists_->IsFileThere(it->file);
  }
  // Removed while this didn't run.
  const SongRefIndex::Match match = services_.songs->Find(song);
  return std::none_of(match.candidates.begin(), match.candidates.end(), [this](const qint64 id) {
    return playlists_->IsFileThere(QUrl::fromEncoded(services_.songs->entry(id).location.toUtf8()).toLocalFile());
  });

}

void PlaylistSyncModule::TakeChanges() {

  if (!processed_ || dirty_.isEmpty()) return;
  SyncState::Transaction transaction(*services_.state);
  for (const QString &playlist : QSet<QString>(dirty_)) {
    const LocalPlaylists::Access access = playlists_->CheckAccess(playlist);
    if (access == LocalPlaylists::Access::Busy) continue;
    dirty_.remove(playlist);
    if (access == LocalPlaylists::Access::Gone) continue;
    if (joined_) TakePlaylist(playlist, SyncPlaylists::Joining::No);
    else ReadContent(playlist);
  }
  transaction.Commit();
  if (!dirty_.isEmpty() && !process_timer_->isActive()) process_timer_->start(kBusyDelayMsec);

}

void PlaylistSyncModule::TakePlaylist(const QString &playlist, const SyncPlaylists::Joining joining) {

  QString list = lists_->ListOf(playlist);
  const Content content = MakeContent(playlist);
  QSet<QString> unavailable;
  if (!list.isEmpty()) {
    QSet<QString> missing;
    const QStringList shown = lists_->local(list).shown;
    for (const QString &id : shown) missing << id;
    for (const Item &item : content.items) missing.remove(item.id);
    if (!missing.isEmpty()) {
      const QList<SyncPlaylists::TargetItem> target = lists_->Target(list);
      for (const SyncPlaylists::TargetItem &item : target) {
        if (missing.contains(item.id) && IsUnavailable(playlist, item.id, item.song)) unavailable << item.id;
      }
    }
  }
  contents_.insert(playlist, content);

  if (list.isEmpty()) {
    SyncPlaylists::Local local;
    local.playlist = playlist;
    local.name = content.name;
    if (joining == SyncPlaylists::Joining::Yes) {
      QStringList ids;
      QList<SongRef> songs;
      for (const Item &item : content.items) {
        ids << item.id;
        songs << item.song;
      }
      const auto is_free = [this](const QString &other) { return !other.isEmpty() && lists_->local(other).playlist.isEmpty(); };
      // The same playlist, from before the data of the sync was lost on this computer.
      const QString same = lists_->FindByItems(ids);
      if (is_free(same)) list = same;
      if (list.isEmpty()) {
        const QString twin = lists_->FindTwin(content.name, songs);
        if (is_free(twin)) {
          // It takes over the items of the other one when it's brought up to date. Until then its own are not new ones.
          local.shown = ids;
          lists_->SetLocal(twin, local);
          lists_->SaveLocal(twin);
          return;
        }
      }
    }
    if (list.isEmpty()) list = QUuid::createUuid().toString(QUuid::WithoutBraces);
    lists_->SetLocal(list, local);
    lists_->SaveLocal(list);
  }
  else if (lists_->local(list).hidden) {
    // It got its star back.
    SyncPlaylists::Local local = lists_->local(list);
    local.hidden = false;
    lists_->SetLocal(list, local);
  }

  QList<SyncPlaylists::Entry> entries;
  entries.reserve(content.items.count());
  for (const Item &item : content.items) entries << SyncPlaylists::Entry{ item.id, item.song };
  if (lists_->TakeLocal(list, content.name, entries, unavailable, joining)) changed_ = true;
  playlists_->Save(playlist);

}

// What happened to the playlists while this didn't run.
void PlaylistSyncModule::CheckLocals() {

  const QStringList starred = playlists_->playlists();
  const QStringList lists = lists_->locals().keys();
  for (const QString &list : lists) {
    SyncPlaylists::Local local = lists_->local(list);
    if (local.playlist.isEmpty()) continue;
    bool there = playlists_->Exists(local.playlist);
    if (there && contents_.contains(local.playlist) && !local.shown.isEmpty()) {
      // The number of a deleted playlist can be used for another one.
      const Content content = contents_.value(local.playlist);
      const QSet<QString> shown(local.shown.begin(), local.shown.end());
      if (content.name != local.name && std::none_of(content.items.begin(), content.items.end(), [&shown](const Item &item) { return shown.contains(item.id); })) there = false;
    }
    if (there && starred.contains(local.playlist)) continue;
    // Nobody was asked, so it only goes here.
    if (!there) local.playlist.clear();
    local.hidden = true;
    lists_->SetLocal(list, local);
    lists_->SaveLocal(list);
  }

}

void PlaylistSyncModule::PlaylistChanged(const QString &playlist) {

  if (!loaded_ || !enabled_ || !services_.song_tracker->ready()) return;
  dirty_ << playlist;
  if (processed_) Q_EMIT Changed(kWriteDelayMsec);

}

void PlaylistSyncModule::PlaylistRemoved(const QString &playlist, const bool everywhere) {

  contents_.remove(playlist);
  dirty_.remove(playlist);
  missing_counts_.remove(playlist);
  if (!loaded_ || !enabled_) return;
  const QString list = lists_->ListOf(playlist);
  if (list.isEmpty()) return;
  if (everywhere && !IsFavorites(playlist)) {
    lists_->Delete(list);
    changed_ = true;
    Q_EMIT Changed(kActionDelayMsec);
  }
  else {
    SyncPlaylists::Local local = lists_->local(list);
    // It can stay open without a star.
    if (!playlists_->Exists(playlist)) local.playlist.clear();
    local.hidden = true;
    lists_->SetLocal(list, local);
    lists_->SaveLocal(list);
  }
  Q_EMIT StatusChanged();

}

void PlaylistSyncModule::PlaylistSaved(const QString &playlist) {

  if (!loaded_) return;
  const QString list = lists_->ListOf(playlist);
  if (!list.isEmpty()) lists_->SaveLocal(list);

}

bool PlaylistSyncModule::IsSynced(const QString &playlist) const {
  return active() && !lists_->ListOf(playlist).isEmpty();
}

bool PlaylistSyncModule::IsFavorites(const QString &playlist) const {
  return loaded_ && lists_->ListOf(playlist) == QLatin1String(SyncPlaylists::kFavorites);
}

QList<SyncPlaylists::Removed> PlaylistSyncModule::removed() const {

  if (!active()) return QList<SyncPlaylists::Removed>();
  QList<SyncPlaylists::Removed> result = lists_->removed();
  for (SyncPlaylists::Removed &removed : result) {
    if (removed.list == QLatin1String(SyncPlaylists::kFavorites)) removed.name = tr("Favorites");
  }
  return result;

}

void PlaylistSyncModule::Restore(const QString &list) {

  if (!active()) return;
  const QString playlist = lists_->local(list).playlist;
  lists_->Restore(list);
  changed_ = true;
  // It's still open.
  if (!playlist.isEmpty()) {
    playlists_->AddStar(playlist);
    dirty_ << playlist;
    TakeChanges();
  }
  Project(list);
  Q_EMIT Changed(kActionDelayMsec);
  Q_EMIT StatusChanged();

}

void PlaylistSyncModule::ReplaceTwins() {

  const QStringList lists = lists_->locals().keys();
  for (const QString &list : lists) {
    if (lists_->local(list).playlist.isEmpty() || lists_->local(list).hidden) continue;
    const QString twin = lists_->FindTwin(list);
    if (twin.isEmpty() || !lists_->local(twin).playlist.isEmpty()) continue;
    lists_->Replace(list, twin);
    changed_ = true;
    pending_ << list;
  }

}

void PlaylistSyncModule::ProjectAll() {

  const QStringList lists = lists_->lists();
  for (const QString &list : lists) Project(list);

}

void PlaylistSyncModule::Project(const QString &list) {

  SyncPlaylists::Local local = lists_->local(list);
  const bool favorites = list == QLatin1String(SyncPlaylists::kFavorites);

  if (!lists_->IsAlive(list) && !(favorites && !local.playlist.isEmpty())) {
    if (!lists_->locals().contains(list)) return;
    const QString into = lists_->ReplacedBy(list);
    lists_->RemoveLocal(list);
    if (local.playlist.isEmpty() || local.hidden) return;
    if (!into.isEmpty() && lists_->IsAlive(into) && lists_->local(into).playlist.isEmpty() && !lists_->local(into).hidden) {
      // The playlist stays, it gets the items of the other list, which are the same songs.
      lists_->SetLocal(into, local);
      lists_->SaveLocal(into);
      Project(into);
      return;
    }
    contents_.remove(local.playlist);
    dirty_.remove(local.playlist);
    missing_counts_.remove(local.playlist);
    playlists_->Remove(local.playlist);
    return;
  }
  if (local.hidden) return;

  const QList<SyncPlaylists::TargetItem> target = lists_->Target(list);
  if (local.playlist.isEmpty()) {
    if (favorites && target.isEmpty()) return;
    local.name = favorites ? tr("Favorites") : lists_->name(list);
    local.shown.clear();
    local.playlist = playlists_->Create(local.name);
    if (local.playlist.isEmpty()) return;
    lists_->SetLocal(list, local);
    lists_->SaveLocal(list);
    ReadContent(local.playlist);
  }
  else {
    const LocalPlaylists::Access access = playlists_->CheckAccess(local.playlist);
    if (access == LocalPlaylists::Access::Gone) return;
    // Its own changes have to be taken in first.
    if (access == LocalPlaylists::Access::Busy || dirty_.contains(local.playlist)) {
      pending_ << list;
      if (!process_timer_->isActive()) process_timer_->start(kBusyDelayMsec);
      return;
    }
  }

  const Content content = contents_.value(local.playlist);
  QSet<QString> target_ids;
  for (const SyncPlaylists::TargetItem &item : target) target_ids << item.id;
  QStringList current;
  QSet<QString> present;
  QSet<QString> not_synced;
  // Items that go, but have a song that's needed: the track that plays stays the same then.
  QHash<QString, QStringList> reusable;
  for (const Item &item : content.items) {
    current << item.id;
    present << item.id;
    if (target_ids.contains(item.id)) continue;
    if (!item.song.is_valid()) not_synced << item.id;
    else reusable[lists_->Identity(item.song)] << item.id;
  }

  QHash<QString, LocalPlaylists::Target> targets;
  QStringList wanted;
  int missing = 0;
  for (const SyncPlaylists::TargetItem &item : target) {
    LocalPlaylists::Target entry;
    entry.id = item.id;
    if (present.contains(item.id)) {
      entry.existing = item.id;
    }
    else {
      const auto reuse = reusable.find(lists_->Identity(item.song));
      if (reuse != reusable.end() && !reuse->isEmpty()) {
        entry.existing = reuse->takeFirst();
      }
      else if (item.song_id != -1) {
        entry.collection_id = services_.songs->entry(item.song_id).collection_id;
      }
      else {
        ++missing;
        continue;
      }
    }
    targets.insert(item.id, entry);
    wanted << item.id;
  }

  if (!favorites && content.name != lists_->name(list)) {
    local.name = lists_->name(list);
    playlists_->Rename(local.playlist, local.name);
  }
  const QStringList arranged = SyncPlaylists::Arrange(current, not_synced, wanted);
  if (arranged != current || local.name != content.name || local.shown.count() != wanted.count()) {
    QList<LocalPlaylists::Target> items;
    for (const QString &id : arranged) {
      LocalPlaylists::Target item = targets.value(id);
      if (item.id.isEmpty()) item.id = item.existing = id;
      items << item;
    }
    QStringList result = current;
    if (arranged != current) result = playlists_->Apply(local.playlist, items);
    ReadContent(local.playlist);
    local.shown.clear();
    for (const QString &id : std::as_const(result)) {
      if (target_ids.contains(id)) local.shown << id;
    }
    lists_->SetLocal(list, local);
    playlists_->Save(local.playlist);
  }
  missing_counts_.insert(local.playlist, missing);
  playlists_->SetMissing(local.playlist, missing);

}

SharedPtr<SyncJob> PlaylistSyncModule::CreateJob() {

  EnsureProcessed();
  TakeChanges();

  QList<PlaylistSyncJob::File> files;
  if (active()) {
    SyncState::Transaction transaction(*services_.state);
    if (std::exchange(songs_updated_, false)) {
      const auto current = [this](const SongRef &song) {
        const qint64 id = FindSong(song);
        return id == -1 ? SongRef() : services_.songs->entry(id).ref;
      };
      if (lists_->UpdateSongs(current)) changed_ = true;
    }
    for (size_t i = 0; i < SyncPlaylists::kFileCount; ++i) {
      SyncDocument &document = documents_[i];
      if (changed_ || document.name.isEmpty()) {
        document.name = SyncPlaylists::FileName(static_cast<int>(i));
        document.format = QLatin1String(SyncPlaylists::kFormat);
        document.content = lists_->OwnFile(static_cast<int>(i));
        document.seq = services_.state->ReserveSeq(document.name, SyncDocument::ContentHash(document.content));
      }
      if (document.seq == -1) {
        document.name.clear();
        continue;
      }
      PlaylistSyncJob::File file;
      file.index = static_cast<int>(i);
      file.changed = written_seqs_[i] != document.seq;
      file.document = document;
      files << file;
    }
    changed_ = false;
    // Without the seq the files would look like those of a copied profile next time.
    if (!transaction.Commit()) {
      files.clear();
      changed_ = true;
    }
  }
  return std::make_shared<PlaylistSyncJob>(files, stamps_, services_.clock->Last());

}

void PlaylistSyncModule::Finish(SharedPtr<SyncJob> job, int *other_devices, QStringList *errors) {

  const PlaylistSyncJob &playlist_job = static_cast<const PlaylistSyncJob&>(*job);
  *other_devices = std::max(*other_devices, playlist_job.device_count);
  if (!loaded_ || !enabled_) return;

  for (auto it = playlist_job.written.constBegin(); it != playlist_job.written.constEnd(); ++it) written_seqs_[static_cast<size_t>(it.key())] = it.value();
  stamps_ = playlist_job.stamps;

  // What was changed here in the meantime, before the changes of the others are put in.
  TakeChanges();

  QStringList file_errors;
  {
    SyncState::Transaction transaction(*services_.state);
    if (playlist_job.written_time.is_valid()) services_.state->SetValue(QLatin1String(kStateWritten), playlist_job.written_time.ToString());
    QSet<QString> changed_lists;
    for (const SyncDocument::RemoteFile &file : playlist_job.others) {
      if (!file.error.isEmpty()) {
        file_errors << file.error;
        continue;
      }
      changed_lists += lists_->TakeIn(file.device_id, file.document.name.right(1).toInt(nullptr, 16), SyncPlaylists::ReadFile(file.document.content, file.device_id));
    }
    const qint64 now = services_.clock->WallMs();
    if (now - cleaned_ms_ > SyncPlaylists::kDayMs) {
      const qint64 last_run = services_.state->Value(QLatin1String(kStateLastRun)).toLongLong();
      // Nothing that is unreadable may be taken for deleted.
      lists_->Clean(file_errors.isEmpty() && last_run > 0 && now - last_run > SyncPlaylists::kKeepDeletionsMs);
      const QStringList lists = lists_->lists() + lists_->locals().keys();
      changed_lists += QSet<QString>(lists.begin(), lists.end());
      cleaned_ms_ = now;
      changed_ = true;
    }
    services_.state->SetValue(QLatin1String(kStateLastRun), QString::number(now));
    if (active()) {
      pending_ += changed_lists;
      ReplaceTwins();
    }
    transaction.Commit();
  }
  if (!file_errors.isEmpty()) {
    *errors << QCoreApplication::translate("ResumeSync", "Could not read the playlists of other devices: %1").arg(file_errors.first());
  }

  if (active()) {
    const QSet<QString> pending = std::exchange(pending_, QSet<QString>());
    for (const QString &list : pending) Project(list);
    if (changed_) {
      // Something that follows from the files of the others, like a list that was replaced.
      bool write = false;
      for (size_t i = 0; i < SyncPlaylists::kFileCount && !write; ++i) write = documents_[i].content != lists_->OwnFile(static_cast<int>(i));
      if (write) Q_EMIT Changed(kActionDelayMsec);
      else changed_ = false;
    }
  }
  UpdatePreview();
  Q_EMIT StatusChanged();

}

void PlaylistSyncModule::UpdatePreview() {

  missing_ = 0;
  not_synced_ = 0;
  for (const int missing : std::as_const(missing_counts_)) missing_ += missing;
  for (const Content &content : std::as_const(contents_)) {
    not_synced_ += static_cast<int>(std::count_if(content.items.begin(), content.items.end(), [](const Item &item) { return !item.song.is_valid(); }));
  }

  preview_ = Preview();
  if (!processed_ || joined_) return;
  preview_.valid = true;
  QSet<QString> same;
  for (const Content &content : std::as_const(contents_)) {
    QStringList ids;
    QList<SongRef> songs;
    for (const Item &item : content.items) {
      ids << item.id;
      songs << item.song;
    }
    QString list = lists_->FindByItems(ids);
    if (list.isEmpty()) list = lists_->FindTwin(content.name, songs);
    if (list.isEmpty() || same.contains(list)) ++preview_.lists_out;
    else same << list;
  }
  const QStringList lists = lists_->lists();
  for (const QString &list : lists) {
    if (!lists_->IsAlive(list) || same.contains(list)) continue;
    ++preview_.lists_in;
    const QList<SyncPlaylists::TargetItem> target = lists_->Target(list);
    preview_.missing += static_cast<int>(std::count_if(target.begin(), target.end(), [](const SyncPlaylists::TargetItem &item) { return item.song_id == -1; }));
  }

}

void PlaylistSyncModule::Confirm() {

  if (!processed_ || !preview_.is_valid()) return;
  preview_ = Preview();
  TakeChanges();
  joined_ = true;
  {
    SyncState::Transaction transaction(*services_.state);
    services_.state->SetValue(QLatin1String(kStateJoined), u"1"_s);
    QStringList playlists = contents_.keys();
    playlists.sort();
    for (const QString &playlist : std::as_const(playlists)) TakePlaylist(playlist, SyncPlaylists::Joining::Yes);
    transaction.Commit();
  }
  ProjectAll();
  changed_ = true;
  UpdatePreview();
  Q_EMIT StatusChanged();
  Q_EMIT Changed(0);

}
