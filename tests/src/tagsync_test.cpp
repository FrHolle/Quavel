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

#include "gtest_include.h"

#include <algorithm>
#include <functional>
#include <memory>

#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTreeWidget>
#include <QUrl>

#include "collection/collectionbackend.h"
#include "core/database.h"
#include "core/song.h"
#include "includes/shared_ptr.h"
#include "sync/syncdocument.h"
#include "sync/syncfolder.h"
#include "sync/syncsongs.h"
#include "sync/syncsongtracker.h"
#include "sync/syncstate.h"
#include "sync/tagchangejournal.h"
#include "sync/tagchangelist.h"
#include "sync/tagchangevalues.h"
#include "sync/tagsyncdialog.h"
#include "sync/tagsyncmodule.h"
#include "tagger/taggerclient.h"
#include "tagger/taggertaglib.h"
#include "tagtable/tagtableeditor.h"
#include "tagtable/tagtablemodel.h"

using namespace Qt::Literals::StringLiterals;
using Result = TagDecision::Result;
using Reason = TagDecision::Reason;
using Match = TagProposal::Match;

// clazy:excludeall=returning-void-expression

class TagTableEditorTestAccess {
 public:
  static void Save(TagTableEditor &editor) { editor.Save(); }
  static void UndoLastSave(TagTableEditor &editor) { editor.UndoLastSave(); }
  static bool IsSaving(const TagTableEditor &editor) { return editor.save_pending_ > 0; }
  static void Change(TagTableEditor &editor, const QString &field, const QString &value) { editor.model_->ApplyChanges({{0, field, value}}, u"test"_s); }
  static void Close(TagTableEditor &editor) { editor.CloseWindow(); }
};

class TagSyncDialogTestAccess {
 public:
  using Action = TagSyncDialog::Action;
  using Filter = TagSyncDialog::Filter;
  static QTreeWidgetItem *Item(const TagSyncDialog &dialog, const QString &title) {
    for (QTreeWidgetItem *item : dialog.DecisionItems()) {
      if (item->text(0) == title) return item;
    }
    return nullptr;
  }
  static bool IsAction(const TagSyncDialog &dialog, const QString &title, const Action action) {
    const QTreeWidgetItem *item = Item(dialog, title);
    return item && dialog.CurrentOption(item) && dialog.CurrentOption(item)->action == action;
  }
  static void SetAll(TagSyncDialog &dialog, const Action action) { dialog.SetAction(dialog.tree_->topLevelItem(0), action); }
  static void SetFilter(TagSyncDialog &dialog, const Filter filter) { dialog.filter_->setCurrentIndex(static_cast<int>(filter)); }
  static void Apply(TagSyncDialog &dialog) { dialog.Apply(); }
  static QTreeWidget *Tree(const TagSyncDialog &dialog) { return dialog.tree_; }
};

namespace {

const QString kPc = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
const QString kPhone = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
const QString kTablet = u"cccccccccccccccccccccccccccccccc"_s;
constexpr qint64 kDay = 24LL * 60 * 60 * 1000;

bool WaitFor(const std::function<bool()> &condition) {
  for (int i = 0; i < 1000 && !condition(); ++i) QTest::qWait(5);
  return condition();
}

QStringList V(const QString &value) { return QStringList() << value; }

}  // namespace

// This computer with real files, the real tag table and the module. The other devices are only their files in the sync folder.
class TagSyncTest : public ::testing::Test {
 protected:
  void SetUp() override {
    QString error;
    SyncFolder folder(sync_dir_.path());
    ASSERT_TRUE(folder.Create(QString(), nullptr, &error)) << error.toStdString();

    tagger_ = std::make_shared<TaggerClient>();
    thread_ = new QThread();
    tagger_->moveToThread(thread_);
    thread_->start();

    // The files are read in another thread, so it can't be a database in memory.
    database_ = std::make_shared<Database>(nullptr, nullptr, dir_.filePath(u"collection.db"_s));
    backend_ = std::make_shared<CollectionBackend>();
    backend_->Init(database_, nullptr, Song::Source::Collection, u"songs"_s, u"directories"_s, u"subdirectories"_s);
    backend_->AddDirectory(dir_.path());
    Start();
  }

  void TearDown() override {
    editor_.reset();
    Stop();
    backend_->Close();
    database_->Close();
    thread_->exit();
    thread_->wait(5000);
    delete thread_;
  }

  void Start() {
    state_ = std::make_unique<SyncState>(dir_.filePath(u"state.db"_s));
    songs_ = std::make_unique<SyncSongs>(&*state_);
    tracker_ = std::make_unique<SyncSongTracker>(&*songs_, &*state_, backend_);
    module_ = std::make_unique<TagSyncModule>(backend_, tagger_, nullptr, dir_.filePath(u"journal"_s));
    SyncServices services;
    services.clock = &clock_;
    services.state = &*state_;
    services.songs = &*songs_;
    services.song_tracker = &*tracker_;
    module_->Init(services);
    module_->SetEnabled(true);
    QString error;
    ASSERT_TRUE(state_->Open(&error) && songs_->Load(&error) && module_->StateOpened(&error)) << error.toStdString();
    tracker_->set_process_delay(0);
    tracker_->Start();
    ASSERT_TRUE(WaitFor([this]() { return tracker_->ready(); }));

    editor_ = std::make_unique<TagTableEditor>(nullptr, tagger_, backend_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    QObject::connect(&*editor_, &TagTableEditor::TagsSaved, &*module_, &TagSyncModule::TagsSaved);
    QObject::connect(&*editor_, &TagTableEditor::EditsDiscarded, &*module_, &TagSyncModule::EditsDiscarded);
  }

  void Stop() {
    editor_.reset();
    QTest::qWait(50);
    module_.reset();
    tracker_.reset();
    songs_.reset();
    state_.reset();
  }

  // Adds a copy of a test file to the collection.
  Song Add(const QString &name, const QMap<QString, QString> &tags, const QString &resource = u"strawberry.mp3"_s) {
    const QString filename = dir_.filePath(name);
    EXPECT_TRUE(QFile::copy(u":/audio/"_s + resource, filename));
    QFile::setPermissions(filename, QFile::ReadOwner | QFile::WriteOwner);
    // The test files have these, here they are only there when they are asked for.
    QMap<QString, QString> all_tags{{u"lyrics_text"_s, QString()}, {u"disc"_s, QString()}};
    all_tags.insert(tags);
    Write(filename, all_tags);
    return Scan(filename);
  }

  // Like another program, the tagger of this one doesn't get to know it.
  static void Write(const QString &filename, const QMap<QString, QString> &tags) {
    const TaggerTagLib tagger;
    Song song;
    EXPECT_TRUE(tagger.ReadFile(filename, song).success());
    for (auto it = tags.constBegin(); it != tags.constEnd(); ++it) TagTableModel::SetFieldValue(&song, it.key(), it.value());
    EXPECT_TRUE(tagger.WriteFile(filename, song, SaveTagsOption::Tags, SaveTagCoverData(), TagID3v2Version::Default).success());
  }
  // Like any other part of this program.
  void Edit(const QString &name, const QMap<QString, QString> &tags) {
    const QString filename = dir_.filePath(name);
    Song song;
    EXPECT_TRUE(tagger_->ReadFileBlocking(filename, song).success());
    for (auto it = tags.constBegin(); it != tags.constEnd(); ++it) TagTableModel::SetFieldValue(&song, it.key(), it.value());
    EXPECT_TRUE(tagger_->WriteFileBlocking(filename, song).success());
  }
  TagVersion OwnVersion(const QString &field) {
    const QList<TagChange> changes = OwnChanges();
    return changes.isEmpty() ? TagVersion() : changes.first().fields.value(field);
  }
  qsizetype JournalCount() const { return QDir(dir_.filePath(u"journal"_s)).entryList(QDir::Files).count(); }

  // Like the collection watcher.
  Song Scan(const QString &filename) {
    const QUrl url = QUrl::fromLocalFile(filename);
    Song song(Song::Source::Collection);
    const Song old = backend_->GetSongByUrl(url);
    if (old.is_valid()) song = old;
    EXPECT_TRUE(tagger_->ReadFileBlocking(filename, song).success());
    song.set_source(Song::Source::Collection);
    song.set_directory_id(1);
    backend_->AddOrUpdateSongs(SongList() << song);
    Settle();
    return backend_->GetSongByUrl(url);
  }

  QMap<QString, QStringList> Read(const QString &name) const {
    Song song;
    QMap<QString, QStringList> properties;
    EXPECT_TRUE(tagger_->ReadFileBlocking(dir_.filePath(name), song, &properties).success());
    return TagChangeValues::FromTableSong(TagTableEditor::TableSong(song, properties));
  }

  static void Settle() { QTest::qWait(150); }

  SyncTimestamp Time(const QString &device) { return SyncTimestamp(now_ += 1000, 0, device); }

  static TagStamp Stamp(const QList<SyncTimestamp> &times) {
    TagStamp stamp;
    for (const SyncTimestamp &time : times) stamp.Add(time);
    return stamp;
  }

  static TagVersion Version(const QString &device, const QStringList &value, const QList<QStringList> &old, const TagStamp &stamp) {
    TagVersion version;
    version.device_id = device;
    version.value = value;
    version.old = old;
    version.stamp = stamp;
    return version;
  }

  // A change of the song, as a device offers it that had the same file.
  static TagChange Change(const Song &song, const QString &id, const QMap<QString, TagVersion> &fields) {
    TagChange change;
    change.ids << id.repeated(32);
    change.song = SongRef::FromSong(song);
    change.fields = fields;
    return change;
  }

  void Offer(const QString &device, const QList<TagChange> &changes) {
    WriteDocument(device, QLatin1String(TagChangeList::kChangesName), QLatin1String(TagChangeList::kChangesFormat), TagChangeList::ChangesToJson(changes));
  }

  void WriteDocument(const QString &device, const QString &name, const QString &format, const QJsonObject &content) {
    SyncDocument document;
    document.name = name;
    document.format = format;
    document.content = content;
    document.seq = ++seq_;
    QString error;
    EXPECT_EQ(SyncDocument::WriteResult::Written, document.WriteOwn(SyncFolder(sync_dir_.path()), device, QByteArray(), u"test"_s, &error)) << error.toStdString();
  }

  QStringList Sync() {
    now_ += 1000;
    SharedPtr<SyncJob> job = module_->CreateJob();
    SyncJob::Context context;
    context.device_id = clock_.device_id();
    context.app = u"test"_s;
    QString error;
    EXPECT_TRUE(job->Run(SyncFolder(sync_dir_.path()), context, &error)) << error.toStdString();
    EXPECT_FALSE(job->profile_copied);
    int devices = 0;
    QStringList errors;
    module_->Finish(job, &devices, &errors);
    Settle();
    return errors;
  }

  QList<TagAck> OwnAcks() {
    SyncDocument document;
    QFile file(sync_dir_.filePath(u"Strawberrytag-Sync/devices/"_s + clock_.device_id() + u"/tags-ack.json"_s));
    if (!file.open(QIODevice::ReadOnly)) return QList<TagAck>();
    EXPECT_EQ(SyncDocument::DecodeResult::Success, SyncDocument::Decode(file.readAll(), clock_.device_id(), QLatin1String(TagChangeList::kAcksFormat), 1, &document));
    QList<TagAck> acks;
    int skipped = 0;
    EXPECT_TRUE(TagChangeList::AcksFromJson(document.content, &acks, &skipped));
    return acks;
  }

  TagAckResult AckOf(const QString &field) {
    const QList<TagAck> acks = OwnAcks();
    return acks.isEmpty() ? TagAckResult::None : acks.first().fields.value(field).result;
  }

  QList<TagChange> OwnChanges() {
    SyncDocument document;
    QFile file(sync_dir_.filePath(u"Strawberrytag-Sync/devices/"_s + clock_.device_id() + u"/tags.json"_s));
    if (!file.open(QIODevice::ReadOnly)) return QList<TagChange>();
    EXPECT_EQ(SyncDocument::DecodeResult::Success, SyncDocument::Decode(file.readAll(), clock_.device_id(), QLatin1String(TagChangeList::kChangesFormat), 1, &document));
    QList<TagChange> changes;
    int skipped = 0;
    EXPECT_TRUE(TagChangeList::ChangesFromJson(document.content, clock_.device_id(), &changes, &skipped));
    return changes;
  }

  const TagProposal::Field *Field(const QString &name, const int index = 0) const {
    if (module_->proposals().count() <= index) return nullptr;
    const TagProposal &proposal = module_->proposals().at(index);
    const auto it = std::find_if(proposal.fields.begin(), proposal.fields.end(), [&name](const TagProposal::Field &field) { return field.field == name; });
    return it == proposal.fields.end() ? nullptr : &*it;
  }

  // What the dialog does: opens the files, and then takes over the values. Returns how many were left out.
  int Take(const QList<TagSyncModule::Choice> &choices) {
    SongList songs;
    for (const TagProposal &proposal : module_->proposals()) songs << proposal.song;
    int left_out = 0;
    EXPECT_TRUE(editor_->SetSongs(songs, [this, &choices, &left_out]() { left_out = editor_->ApplyTagChanges(module_->Accept(choices)); }));
    return left_out;
  }
  // Takes over everything that is no conflict.
  void TakeAll() {
    QList<TagSyncModule::Choice> choices;
    for (const TagProposal &proposal : module_->proposals()) {
      for (const TagProposal::Field &field : proposal.fields) {
        if (field.decision.result == Result::Successor && field.supported) choices << TagSyncModule::Choice{proposal.song_id, field.field, field.decision.value};
      }
    }
    EXPECT_EQ(0, Take(choices));
  }

  void Save() {
    TagTableEditorTestAccess::Save(*editor_);
    EXPECT_TRUE(WaitFor([this]() { return !TagTableEditorTestAccess::IsSaving(*editor_); }));
    Settle();
  }
  void UndoSave() {
    TagTableEditorTestAccess::UndoLastSave(*editor_);
    EXPECT_TRUE(WaitFor([this]() { return !TagTableEditorTestAccess::IsSaving(*editor_); }));
    Settle();
  }

  qint64 now_ = 1798812000000;
  qint64 seq_ = 0;
  SyncClock clock_{kPc, [this]() { return now_; }};
  QTemporaryDir dir_;
  QTemporaryDir sync_dir_;
  SharedPtr<TaggerClient> tagger_;
  QThread *thread_ = nullptr;
  SharedPtr<Database> database_;
  SharedPtr<CollectionBackend> backend_;
  std::unique_ptr<SyncState> state_;
  std::unique_ptr<SyncSongs> songs_;
  std::unique_ptr<SyncSongTracker> tracker_;
  std::unique_ptr<TagSyncModule> module_;
  std::unique_ptr<TagTableEditor> editor_;
};

TEST_F(TagSyncTest, TakesOverAndTakesBack) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"One"_s}, {u"artist"_s, u"Band"_s}, {u"album"_s, u"Album"_s}, {u"genre"_s, u"Rock"_s}, {u"track"_s, u"1"_s}});
  EXPECT_TRUE(Sync().isEmpty());
  // Without any change only the file that tells that this device takes part.
  EXPECT_TRUE(OwnAcks().isEmpty());
  EXPECT_TRUE(OwnChanges().isEmpty());

  const TagStamp stamp = Stamp({Time(kPhone)});
  Offer(kPhone, {Change(song, u"1"_s, {
    {u"title"_s, Version(kPhone, V(u"Two"_s), {V(u"One"_s)}, stamp)},
    {u"genre"_s, Version(kPhone, {u"Pop"_s, u"Jazz"_s}, {V(u"Rock"_s)}, stamp)},
    {u"position"_s, Version(kPhone, {u"2"_s, u"1"_s}, {{u"1"_s, QString()}}, stamp)},
    {u"lyrics"_s, Version(kPhone, V(u"Line 1\nLine 2"_s), {QStringList()}, stamp)},
    {u"filename"_s, Version(kPhone, V(u"02"_s), {V(u"01"_s)}, stamp)}
  })});
  EXPECT_TRUE(Sync().isEmpty());
  ASSERT_EQ(1, module_->proposals().count());
  EXPECT_EQ(Match::Certain, module_->proposals().first().match);
  EXPECT_EQ(5, module_->proposals().first().fields.count());
  EXPECT_EQ(1, module_->open_count());
  EXPECT_EQ(Result::Successor, Field(u"title"_s)->decision.result);

  // Nothing is written before saving.
  TakeAll();
  Settle();
  EXPECT_EQ(V(u"One"_s), Read(u"01.mp3"_s).value(u"title"_s));
  Sync();
  EXPECT_TRUE(OwnAcks().isEmpty());

  Save();
  const QMap<QString, QStringList> values = Read(u"02.mp3"_s);
  EXPECT_EQ(V(u"Two"_s), values.value(u"title"_s));
  EXPECT_EQ(QStringList({u"Pop"_s, u"Jazz"_s}), values.value(u"genre"_s));
  EXPECT_EQ(QStringList({u"2"_s, u"1"_s}), values.value(u"position"_s));
  EXPECT_FALSE(QFile::exists(dir_.filePath(u"01.mp3"_s)));
  EXPECT_TRUE(module_->proposals().isEmpty());
  Sync();
  for (const QString &field : {u"title"_s, u"genre"_s, u"position"_s, u"lyrics"_s, u"filename"_s}) EXPECT_EQ(TagAckResult::Applied, AckOf(field)) << field.toStdString();
  // The change of another device is not a change of this one.
  EXPECT_TRUE(OwnChanges().isEmpty());

  // Also after the phone removed it from its list, it's open again.
  Offer(kPhone, {});
  Sync();
  UndoSave();
  EXPECT_EQ(V(u"One"_s), Read(u"01.mp3"_s).value(u"title"_s));
  ASSERT_EQ(1, module_->proposals().count());
  EXPECT_EQ(5, module_->proposals().first().fields.count());
  Sync();
  EXPECT_TRUE(OwnAcks().isEmpty());
  EXPECT_TRUE(OwnChanges().isEmpty());
  Stop();
  Start();
  Sync();
  ASSERT_EQ(1, module_->proposals().count());
  EXPECT_EQ(5, module_->proposals().first().fields.count());

}

TEST_F(TagSyncTest, SameValueIsSilent) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"Two"_s}, {u"artist"_s, u"Band"_s}});
  Offer(kPhone, {Change(song, u"1"_s, {{u"title"_s, Version(kPhone, V(u"Two"_s), {V(u"One"_s)}, Stamp({Time(kPhone)}))}})});
  Sync();
  EXPECT_TRUE(module_->proposals().isEmpty());
  Sync();
  EXPECT_EQ(TagAckResult::Applied, AckOf(u"title"_s));

  // Without a readable list of the phone the acknowledgement stays.
  QFile file(sync_dir_.filePath(u"Strawberrytag-Sync/devices/"_s + kPhone + u"/tags.json"_s));
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write("{");
  file.close();
  Stop();
  Start();
  EXPECT_EQ(1, Sync().count());
  Sync();
  EXPECT_EQ(TagAckResult::Applied, AckOf(u"title"_s));

}

TEST_F(TagSyncTest, Conflicts) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"Mine"_s}, {u"artist"_s, u"Band"_s}, {u"album"_s, u"Mine"_s}, {u"comment"_s, u"Mine"_s}});
  const TagStamp stamp = Stamp({Time(kPhone)});
  const TagStamp other = Stamp({Time(kTablet)});
  Offer(kPhone, {Change(song, u"1"_s, {
    {u"title"_s, Version(kPhone, V(u"Phone"_s), {V(u"Old"_s)}, stamp)},
    {u"album"_s, Version(kPhone, V(u"Phone"_s), {V(u"Old"_s)}, stamp)},
    {u"comment"_s, Version(kPhone, V(u"Phone"_s), {V(u"Mine"_s)}, stamp)}
  })});
  // Both take part, so a change is offered until both have it.
  for (const QString &device : {kPhone, kTablet}) {
    WriteDocument(device, QLatin1String(TagChangeList::kAcksName), QLatin1String(TagChangeList::kAcksFormat), TagChangeList::AcksToJson(QList<TagAck>()));
  }
  Offer(kTablet, {Change(song, u"2"_s, {{u"comment"_s, Version(kTablet, V(u"Tablet"_s), {V(u"Mine"_s)}, other)}})});
  Sync();
  ASSERT_EQ(1, module_->proposals().count());
  const qint64 id = module_->proposals().first().song_id;
  EXPECT_TRUE(module_->proposals().first().has_conflict());
  EXPECT_EQ(Reason::UnknownStart, Field(u"title"_s)->decision.reason);
  EXPECT_EQ(Reason::Independent, Field(u"comment"_s)->decision.reason);
  EXPECT_EQ(2, Field(u"comment"_s)->decision.versions.count());

  // The value here for all devices, without writing a file.
  EXPECT_EQ(0, Take({{id, u"title"_s, V(u"Mine"_s)}}));
  Settle();
  EXPECT_EQ(nullptr, Field(u"title"_s));
  // Only here.
  module_->Decline({{id, u"album"_s, QStringList()}});
  Settle();
  EXPECT_EQ(nullptr, Field(u"album"_s));
  // One of the others for all.
  EXPECT_EQ(0, Take({{id, u"comment"_s, V(u"Tablet"_s)}}));
  Save();
  EXPECT_EQ(V(u"Tablet"_s), Read(u"01.mp3"_s).value(u"comment"_s));
  EXPECT_EQ(V(u"Mine"_s), Read(u"01.mp3"_s).value(u"album"_s));
  EXPECT_TRUE(module_->proposals().isEmpty());

  Sync();
  ASSERT_EQ(1, OwnChanges().count());
  const TagChange own = OwnChanges().first();
  EXPECT_EQ(QStringList({u"1"_s.repeated(32), u"2"_s.repeated(32)}), own.ids);
  EXPECT_EQ(QStringList({u"comment"_s, u"title"_s}), own.fields.keys());
  EXPECT_TRUE(own.fields.value(u"comment"_s).stamp.Contains(stamp) && own.fields.value(u"comment"_s).stamp.Contains(other));
  EXPECT_EQ(V(u"Mine"_s), own.fields.value(u"title"_s).value);

  // A decision for all may be on the others already, so taking it back is a new change and not an open one.
  const SyncTimestamp before = own.fields.value(u"comment"_s).stamp.Time(kPc);
  UndoSave();
  Sync();
  EXPECT_TRUE(module_->proposals().isEmpty());
  const TagVersion undone = OwnChanges().first().fields.value(u"comment"_s);
  EXPECT_EQ(V(u"Mine"_s), undone.value);
  EXPECT_TRUE(undone.stamp.Time(kPc) > before);

  // Both have it now, so nothing is offered anymore.
  for (const QString &device : {kPhone, kTablet}) {
    TagAck ack;
    ack.device_id = kPc;
    ack.id = own.ids.at(1);
    for (const QString &field : {u"comment"_s, u"title"_s}) {
      ack.fields[field].stamp = OwnChanges().first().fields.value(field).stamp;
      ack.fields[field].result = TagAckResult::Applied;
    }
    EXPECT_EQ(1, OwnChanges().count());
    WriteDocument(device, QLatin1String(TagChangeList::kAcksName), QLatin1String(TagChangeList::kAcksFormat), TagChangeList::AcksToJson({ack}));
    Sync();
    Sync();
  }
  EXPECT_TRUE(OwnChanges().isEmpty());

}

TEST_F(TagSyncTest, ChangedByAnotherProgram) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"One"_s}, {u"artist"_s, u"Band"_s}, {u"album"_s, u"Album"_s}});
  const SyncTimestamp first = Time(kPhone);
  Offer(kPhone, {Change(song, u"1"_s, {{u"title"_s, Version(kPhone, V(u"Two"_s), {V(u"One"_s)}, Stamp({first}))}})});
  Sync();

  // After the preview was made: the value isn't taken over.
  Write(dir_.filePath(u"01.mp3"_s), {{u"title"_s, u"Other"_s}});
  const qint64 id = module_->proposals().first().song_id;
  EXPECT_EQ(1, Take({{id, u"title"_s, V(u"Two"_s)}}));
  Scan(dir_.filePath(u"01.mp3"_s));
  Settle();
  ASSERT_NE(nullptr, Field(u"title"_s));
  EXPECT_EQ(Result::Conflict, Field(u"title"_s)->decision.result);

  // After it was taken over: the next version is no successor.
  Write(dir_.filePath(u"01.mp3"_s), {{u"title"_s, u"One"_s}});
  Scan(dir_.filePath(u"01.mp3"_s));
  Settle();
  TakeAll();
  Save();
  Write(dir_.filePath(u"01.mp3"_s), {{u"title"_s, u"Other"_s}});
  const Song changed = Scan(dir_.filePath(u"01.mp3"_s));
  Offer(kPhone, {Change(changed, u"1"_s, {{u"title"_s, Version(kPhone, V(u"Three"_s), {V(u"One"_s), V(u"Two"_s)}, Stamp({Time(kPhone)}))}})});
  Sync();
  ASSERT_NE(nullptr, Field(u"title"_s));
  EXPECT_EQ(Reason::ChangedOutside, Field(u"title"_s)->decision.reason);

}

TEST_F(TagSyncTest, CorrectedByHand) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"One"_s}, {u"artist"_s, u"Band"_s}});
  const TagStamp stamp = Stamp({Time(kPhone)});
  Offer(kPhone, {Change(song, u"1"_s, {{u"title"_s, Version(kPhone, V(u"Two"_s), {V(u"One"_s)}, stamp)}})});
  Sync();
  TakeAll();
  TagTableEditorTestAccess::Change(*editor_, u"title"_s, u"Two!"_s);
  Save();
  Sync();
  EXPECT_TRUE(module_->proposals().isEmpty());
  ASSERT_EQ(1, OwnChanges().count());
  const TagVersion version = OwnChanges().first().fields.value(u"title"_s);
  EXPECT_EQ(V(u"Two!"_s), version.value);
  EXPECT_TRUE(version.stamp.Contains(stamp));

}

TEST_F(TagSyncTest, DiscardedIsOpenAgain) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"One"_s}, {u"artist"_s, u"Band"_s}});
  Offer(kPhone, {Change(song, u"1"_s, {{u"title"_s, Version(kPhone, V(u"Two"_s), {V(u"One"_s)}, Stamp({Time(kPhone)}))}})});
  Sync();
  TakeAll();
  TagTableEditorTestAccess::Close(*editor_);
  // The same file again, for something else.
  EXPECT_TRUE(editor_->SetSongs(SongList() << song));
  TagTableEditorTestAccess::Change(*editor_, u"title"_s, u"Something"_s);
  Save();
  Sync();
  EXPECT_TRUE(OwnAcks().isEmpty());
  // It's an own change that knows nothing of the other one.
  EXPECT_EQ(V(u"Something"_s), OwnVersion(u"title"_s).value);
  Sync();
  ASSERT_EQ(1, module_->proposals().count());
  EXPECT_EQ(Result::Conflict, Field(u"title"_s)->decision.result);
  EXPECT_EQ(Reason::Independent, Field(u"title"_s)->decision.reason);

}

TEST_F(TagSyncTest, FindsTheSong) {

  // Two songs of an album whose titles were swapped on the phone. The files have the same length.
  const QMap<QString, QString> tags{{u"artist"_s, u"Band"_s}, {u"album"_s, u"Album"_s}, {u"track"_s, u"1"_s}};
  QMap<QString, QString> a_tags = tags;
  a_tags.insert(u"title"_s, u"A"_s);
  QMap<QString, QString> b_tags = tags;
  b_tags.insert(u"title"_s, u"B"_s);
  const Song a = Add(u"a.mp3"_s, a_tags);
  const Song b = Add(u"b.mp3"_s, b_tags);
  const auto swapped = [this](const Song &song, const Song &other, const QString &id, const QStringList &files) {
    TagChange change = Change(song, id, {{u"title"_s, Version(kPhone, V(other.title()), {V(song.title())}, Stamp({Time(kPhone)}))}});
    change.song.keys = SongRef::FromSong(other).keys + change.song.keys;
    change.song.files = files;
    return change;
  };
  const QStringList a_files = SongRef::FromSong(a).files;
  const QStringList b_files = SongRef::FromSong(b).files;
  Offer(kPhone, {swapped(a, b, u"1"_s, a_files), swapped(b, a, u"2"_s, b_files)});
  Sync();
  ASSERT_EQ(2, module_->proposals().count());
  for (const TagProposal &proposal : module_->proposals()) {
    EXPECT_EQ(Match::Certain, proposal.match);
    ASSERT_EQ(1, proposal.fields.count());
    EXPECT_EQ(Result::Successor, proposal.fields.first().decision.result);
    EXPECT_EQ(proposal.changes.first().ids.first() == u"1"_s.repeated(32) ? a.url() : b.url(), proposal.song.url());
  }

  // Without a known path the old values are enough.
  Offer(kPhone, {swapped(a, b, u"1"_s, {u"x/y.mp3"_s})});
  Sync();
  ASSERT_EQ(1, module_->proposals().count());
  EXPECT_EQ(a.url(), module_->proposals().first().song.url());

  // The path and the values contradict each other.
  Offer(kPhone, {swapped(a, b, u"1"_s, b_files)});
  Sync();
  ASSERT_EQ(1, module_->proposals().count());
  const TagProposal proposal = module_->proposals().first();
  EXPECT_EQ(Match::Uncertain, proposal.match);
  EXPECT_EQ(2, proposal.candidates.count());
  module_->ChooseSong(proposal.changes.first(), songs_->IdOf(a));
  Settle();
  ASSERT_EQ(1, module_->proposals().count());
  EXPECT_EQ(a.url(), module_->proposals().first().song.url());

  // A song that isn't here isn't something to decide.
  TagChange missing = Change(a, u"3"_s, {{u"title"_s, Version(kPhone, V(u"C"_s), {V(u"D"_s)}, Stamp({Time(kPhone)}))}});
  missing.song.keys = QStringList() << u"meta:nobody|nothing|0|9|d|100"_s;
  Offer(kPhone, {missing});
  Sync();
  ASSERT_EQ(1, module_->proposals().count());
  EXPECT_EQ(Match::Missing, module_->proposals().first().match);
  EXPECT_EQ(0, module_->open_count());
  Sync();
  EXPECT_TRUE(OwnAcks().isEmpty());

}

TEST_F(TagSyncTest, CoverAndUnknownFields) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"One"_s}, {u"artist"_s, u"Band"_s}});
  TagChange change = Change(song, u"1"_s, {});
  change.cover = TagChange::Cover::Set;
  change.cover_time = Time(kPhone);
  Offer(kPhone, {change});
  Sync();
  ASSERT_EQ(1, module_->proposals().count());
  EXPECT_EQ(TagChange::Cover::Set, module_->proposals().first().cover);
  module_->CoverSeen(module_->proposals().first().song_id);
  EXPECT_TRUE(module_->proposals().isEmpty());
  Stop();
  Start();
  Sync();
  EXPECT_TRUE(module_->proposals().isEmpty());
  change.cover_time = Time(kPhone);
  Offer(kPhone, {change});
  Sync();
  EXPECT_EQ(1, module_->proposals().count());

}

TEST_F(TagSyncTest, EveryFormat) {

  // The value of the file has to be recognized as the old one, and the new one after saving.
  const QMap<QString, QStringList> old{{u"title"_s, V(u"Größe ♥"_s)}, {u"artist"_s, V(u"Jemand"_s)}, {u"album"_s, V(u"Älbum"_s)}, {u"albumartist"_s, V(u"Alle"_s)}, {u"position"_s, {u"3"_s, u"2"_s}},
                                       {u"year"_s, V(u"2023"_s)}, {u"genre"_s, V(u"Rock"_s)}, {u"composer"_s, V(u"Bach"_s)}, {u"grouping"_s, V(u"Gruppe"_s)}, {u"comment"_s, V(u"Kommentar"_s)}};
  const QMap<QString, QStringList> values{{u"title"_s, V(u"Neu"_s)}, {u"artist"_s, {u"Eins"_s, u"Zwei"_s}}, {u"album"_s, V(u"Neu"_s)}, {u"albumartist"_s, V(u"Neu"_s)}, {u"position"_s, {u"4"_s, u"1"_s}},
                                          {u"year"_s, V(u"1999"_s)}, {u"genre"_s, {u"Pop"_s, u"Jazz"_s}}, {u"composer"_s, QStringList()}, {u"grouping"_s, V(u"Neu"_s)}, {u"comment"_s, V(u"Neu"_s)},
                                          {u"lyrics"_s, V(u"Zeile 1\nZeile 2"_s)}, {u"synced_lyrics"_s, V(u"[00:01.00]Zeile"_s)}};
  const QStringList formats = QStringList() << u"mp3"_s << u"flac"_s << u"ogg"_s << u"opus"_s << u"m4a"_s << u"wav"_s;
  QList<TagChange> changes;
  for (const QString &format : formats) {
    QMap<QString, QString> tags{{u"track"_s, u"3"_s}, {u"disc"_s, u"2"_s}};
    for (auto it = old.constBegin(); it != old.constEnd(); ++it) {
      if (it.key() != "position"_L1) tags.insert(it.key(), it.key() == "title"_L1 ? it.value().first() + format : it.value().first());
    }
    const Song song = Add(format + u'.' + format, tags, u"strawberry."_s + format);
    QMap<QString, TagVersion> fields;
    const TagStamp stamp = Stamp({Time(kPhone)});
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
      fields.insert(it.key(), Version(kPhone, it.value(), {it.key() == "title"_L1 ? V(tags.value(u"title"_s)) : old.value(it.key())}, stamp));
    }
    TagChange change = Change(song, QString::number(changes.count() + 1), fields);
    changes << change;
  }
  Offer(kPhone, changes);
  Sync();
  ASSERT_EQ(formats.count(), module_->proposals().count());
  for (const TagProposal &proposal : module_->proposals()) {
    EXPECT_FALSE(proposal.has_conflict()) << proposal.song.url().fileName().toStdString();
    for (const TagProposal::Field &field : proposal.fields) {
      if (field.decision.result == Result::Conflict) ADD_FAILURE() << field.field.toStdString() << ": " << field.here.join(u'|').toStdString();
      EXPECT_TRUE(field.supported) << field.field.toStdString();
    }
  }
  TakeAll();
  Save();
  Sync();
  for (const TagProposal &proposal : module_->proposals()) {
    for (const TagProposal::Field &field : proposal.fields) ADD_FAILURE() << proposal.song.url().fileName().toStdString() << ' ' << field.field.toStdString() << ": " << field.here.join(u'|').toStdString();
  }
  EXPECT_EQ(formats.count(), OwnAcks().count());
  // Nothing comes back from here.
  for (const TagChange &change : OwnChanges()) {
    for (auto it = change.fields.constBegin(); it != change.fields.constEnd(); ++it) ADD_FAILURE() << change.song.title.toStdString() << ' ' << it.key().toStdString() << ": " << it.value().value.join(u'|').toStdString();
  }

}

TEST_F(TagSyncTest, CopiedProfile) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"Mine"_s}, {u"artist"_s, u"Mine"_s}});
  const TagStamp stamp = Stamp({Time(kPhone)});
  Offer(kPhone, {Change(song, u"1"_s, {{u"title"_s, Version(kPhone, V(u"Phone"_s), {V(u"Old"_s)}, stamp)}, {u"artist"_s, Version(kPhone, V(u"Phone"_s), {V(u"Old"_s)}, stamp)}})});
  Sync();
  const qint64 id = module_->proposals().first().song_id;
  Take({{id, u"title"_s, V(u"Mine"_s)}});
  Settle();
  Sync();
  Take({{id, u"artist"_s, V(u"Mine"_s)}});
  Settle();

  const SyncTimestamp last = clock_.Last();
  clock_ = SyncClock(kTablet, [this]() { return now_; });
  clock_.Restore(SyncTimestamp(last.ms(), last.counter(), kTablet));
  state_->ForgetSeqs();
  module_->DeviceIdChanged(kTablet);
  Sync();
  // The title is offered by the folder of the old id, only the artist is new.
  ASSERT_EQ(1, OwnChanges().count());
  EXPECT_EQ(V(u"artist"_s), OwnChanges().first().fields.keys());
  Sync();
  EXPECT_TRUE(module_->proposals().isEmpty());

}

TEST_F(TagSyncTest, OldChangesEnd) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"Mine"_s}, {u"artist"_s, u"Band"_s}});
  Offer(kPhone, {Change(song, u"1"_s, {{u"title"_s, Version(kPhone, V(u"Phone"_s), {V(u"Old"_s)}, Stamp({Time(kPhone)}))}})});
  Sync();
  Take({{module_->proposals().first().song_id, u"title"_s, V(u"Mine"_s)}});
  Settle();
  Sync();
  ASSERT_EQ(1, OwnChanges().count());
  WriteDocument(kTablet, QLatin1String(TagChangeList::kAcksName), QLatin1String(TagChangeList::kAcksFormat), TagChangeList::AcksToJson({}));
  now_ += 91 * kDay;
  Sync();
  Sync();
  // Nobody has it, so it stays.
  ASSERT_EQ(1, OwnChanges().count());
  TagAck ack;
  ack.device_id = kPc;
  ack.id = OwnChanges().first().ids.first();
  ack.fields[u"title"_s].stamp = OwnChanges().first().fields.value(u"title"_s).stamp;
  ack.fields[u"title"_s].result = TagAckResult::Declined;
  WriteDocument(kPhone, QLatin1String(TagChangeList::kAcksName), QLatin1String(TagChangeList::kAcksFormat), TagChangeList::AcksToJson({ack}));
  Sync();
  Sync();
  EXPECT_TRUE(OwnChanges().isEmpty());

}

TEST_F(TagSyncTest, Dialog) {

  using Access = TagSyncDialogTestAccess;
  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"One"_s}, {u"artist"_s, u"Mine"_s}, {u"album"_s, u"Album"_s}});
  const TagStamp stamp = Stamp({Time(kPhone)});
  TagChange missing = Change(song, u"2"_s, {{u"title"_s, Version(kPhone, V(u"<b>C</b>"_s), {V(u"D"_s)}, stamp)}});
  missing.song.keys = QStringList() << u"meta:nobody|nothing|0|9|d|100"_s;
  Offer(kPhone, {Change(song, u"1"_s, {
    {u"title"_s, Version(kPhone, V(u"Two"_s), {V(u"One"_s)}, stamp)},
    {u"artist"_s, Version(kPhone, V(u"Phone"_s), {V(u"Old"_s)}, stamp)}
  }), missing});
  Sync();

  TagSyncDialog dialog(&*module_, backend_);
  QObject::connect(&dialog, &TagSyncDialog::TakeOver, &dialog, [this](const SongList &songs, const QList<TagSyncModule::Choice> &choices) {
    EXPECT_TRUE(editor_->SetSongs(songs, [this, &choices]() { EXPECT_EQ(0, editor_->ApplyTagChanges(module_->Accept(choices))); }));
  });
  ASSERT_EQ(2, Access::Tree(dialog)->topLevelItemCount());
  const QString title = TagSyncDialog::FieldTitle(u"title"_s);
  const QString artist = TagSyncDialog::FieldTitle(u"artist"_s);
  // A conflict is never chosen before.
  EXPECT_TRUE(Access::IsAction(dialog, title, Access::Action::TakeOver));
  EXPECT_TRUE(Access::IsAction(dialog, artist, Access::Action::Later));

  // What is hidden is not applied.
  Access::SetFilter(dialog, Access::Filter::Conflicts);
  Access::Apply(dialog);
  EXPECT_FALSE(editor_->isVisible());
  Save();
  EXPECT_EQ(V(u"One"_s), Read(u"01.mp3"_s).value(u"title"_s));

  // The choice stays when the proposals are made again.
  Access::SetAll(dialog, Access::Action::KeepForAll);
  Access::SetFilter(dialog, Access::Filter::All);
  module_->Refresh();
  Settle();
  EXPECT_TRUE(Access::IsAction(dialog, artist, Access::Action::KeepForAll));
  Access::Apply(dialog);
  Save();
  EXPECT_EQ(V(u"Two"_s), Read(u"01.mp3"_s).value(u"title"_s));
  EXPECT_EQ(V(u"Mine"_s), Read(u"01.mp3"_s).value(u"artist"_s));
  EXPECT_EQ(1, Access::Tree(dialog)->topLevelItemCount());
  Sync();
  ASSERT_EQ(1, OwnChanges().count());
  EXPECT_EQ(V(u"artist"_s), OwnChanges().first().fields.keys());

  EXPECT_EQ(u"a<U+202E>b c"_s, TagSyncDialog::DisplayText(u"title"_s, V(QString(u"a"_s + QChar(0x202E) + u"b\nc"_s))));

}

TEST_F(TagSyncTest, RecordsOwnChanges) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"One"_s}, {u"artist"_s, u"Band"_s}, {u"album"_s, u"Album"_s}});
  Sync();
  EXPECT_TRUE(OwnChanges().isEmpty());

  Edit(u"01.mp3"_s, {{u"title"_s, u"Two"_s}});
  Edit(u"01.mp3"_s, {{u"title"_s, u"Three"_s}, {u"track"_s, u"7"_s}});
  // Nothing changed, and nothing the other devices have to know.
  Edit(u"01.mp3"_s, {});
  EXPECT_TRUE(tagger_->SaveSongRatingBlocking(dir_.filePath(u"01.mp3"_s), 0.5F).success());
  EXPECT_EQ(2, JournalCount());
  Sync();
  EXPECT_EQ(0, JournalCount());
  ASSERT_EQ(1, OwnChanges().count());
  EXPECT_EQ(QStringList({u"position"_s, u"title"_s}), OwnChanges().first().fields.keys());
  EXPECT_EQ(V(u"Three"_s), OwnVersion(u"title"_s).value);
  EXPECT_EQ(QList<QStringList>({V(u"One"_s), V(u"Two"_s)}), OwnVersion(u"title"_s).old);
  // Other devices know the song by its old name.
  const QStringList keys = SongRef::FromSong(song).keys;
  EXPECT_TRUE(std::any_of(keys.begin(), keys.end(), [this](const QString &key) { return OwnChanges().first().song.keys.contains(key); }));

  // Only the hint, never the picture.
  QFile cover(u":/covers/animated.png"_s);
  ASSERT_TRUE(cover.open(QIODevice::ReadOnly));
  EXPECT_TRUE(tagger_->SaveCoverBlocking(dir_.filePath(u"01.mp3"_s), SaveTagCoverData(cover.readAll(), u"image/png"_s)).success());
  Sync();
  EXPECT_EQ(TagChange::Cover::Set, OwnChanges().first().cover);

  // A phone that had seen the last one goes on from there.
  const SyncTimestamp own = OwnVersion(u"title"_s).stamp.Time(kPc);
  Offer(kPhone, {Change(song, u"1"_s, {{u"title"_s, Version(kPhone, V(u"Four"_s), {V(u"Three"_s)}, Stamp({own, Time(kPhone)}))}})});
  Sync();
  ASSERT_NE(nullptr, Field(u"title"_s));
  EXPECT_EQ(Result::Successor, Field(u"title"_s)->decision.result);

}

TEST_F(TagSyncTest, RecordsOnlyWhenTurnedOn) {

  Add(u"01.mp3"_s, {{u"title"_s, u"One"_s}, {u"artist"_s, u"Band"_s}});
  module_->SetEnabled(false);
  Edit(u"01.mp3"_s, {{u"title"_s, u"Two"_s}});
  EXPECT_EQ(0, JournalCount());
  module_->SetEnabled(true);
  Sync();
  EXPECT_TRUE(OwnChanges().isEmpty());

}

TEST_F(TagSyncTest, RecordsRenaming) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"One"_s}, {u"artist"_s, u"Band"_s}});
  EXPECT_TRUE(editor_->SetSongs(SongList() << song));
  TagTableEditorTestAccess::Change(*editor_, u"filename"_s, u"First"_s);
  Save();
  Sync();
  EXPECT_EQ(V(u"First"_s), OwnVersion(u"filename"_s).value);
  const SyncTimestamp before = OwnVersion(u"filename"_s).stamp.Time(kPc);
  UndoSave();
  Sync();
  EXPECT_EQ(V(u"01"_s), OwnVersion(u"filename"_s).value);
  EXPECT_TRUE(OwnVersion(u"filename"_s).stamp.Time(kPc) > before);

}

TEST_F(TagSyncTest, InterruptedWriting) {

  // The program ended after the file was written, before it was noted, and once before writing.
  const Song a = Add(u"a.mp3"_s, {{u"title"_s, u"A"_s}, {u"artist"_s, u"Band"_s}});
  const Song b = Add(u"b.mp3"_s, {{u"title"_s, u"B"_s}, {u"artist"_s, u"Band"_s}});
  {
    TagChangeJournal journal(dir_.filePath(u"journal"_s));
    for (const Song &song : {a, b}) {
      QMap<QString, QStringList> properties;
      Song read_song;
      EXPECT_TRUE(tagger_->ReadFileBlocking(song.url().toLocalFile(), read_song, &properties).success());
      EXPECT_FALSE(journal.Started(song.url().toLocalFile(), read_song, properties).isEmpty());
      // While it runs it's not a change.
      EXPECT_TRUE(journal.Entries().isEmpty());
    }
  }
  Write(dir_.filePath(u"a.mp3"_s), {{u"title"_s, u"A2"_s}});
  Scan(dir_.filePath(u"a.mp3"_s));
  EXPECT_EQ(2, JournalCount());
  Sync();
  EXPECT_EQ(0, JournalCount());
  ASSERT_EQ(1, OwnChanges().count());
  EXPECT_EQ(V(u"A2"_s), OwnVersion(u"title"_s).value);

}

TEST_F(TagSyncTest, ClosedRightAfterSaving) {

  const Song song = Add(u"01.mp3"_s, {{u"title"_s, u"One"_s}, {u"artist"_s, u"Band"_s}});
  Offer(kPhone, {Change(song, u"1"_s, {{u"title"_s, Version(kPhone, V(u"Two"_s), {V(u"One"_s)}, Stamp({Time(kPhone)}))}})});
  Sync();
  TakeAll();
  // In the same moment as the files are saved, before they are read again.
  QObject::connect(&*editor_, &TagTableEditor::TagsSaved, &*module_, &TagSyncModule::EditsDiscarded);
  Save();
  Sync();
  EXPECT_TRUE(module_->proposals().isEmpty());
  EXPECT_EQ(TagAckResult::Applied, AckOf(u"title"_s));
  EXPECT_TRUE(OwnChanges().isEmpty());

}
