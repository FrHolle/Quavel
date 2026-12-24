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
#include "test_utils.h"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QMap>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUndoStack>
#include <QtDebug>

#include "includes/shared_ptr.h"
#include "core/memorydatabase.h"
#include "core/song.h"
#include "core/taskmanager.h"
#include "collection/collectionbackend.h"
#include "collection/collectionmanager.h"
#include "covermanager/confirmedcoverfiles.h"
#include "lyrics/lyricsprovider.h"
#include "lyrics/lyricsproviders.h"
#include "lyrics/lyricssearchrequest.h"
#include "lyrics/lyricssearchresult.h"
#include "songeditor/lyricstab.h"
#include "tagger/savetagcoverdata.h"
#include "tagger/taggerclient.h"
#include "utilities/lrcutils.h"
#include "widgets/textedit.h"
#include "tagtable/tagcoverfiles.h"
#include "tagtable/taglyricspanel.h"
#include "tagtable/tagmoretab.h"
#include "tagtable/tagmultivalues.h"
#include "tagtable/tagsaveundo.h"
#include "tagtable/tagtableeditor.h"
#include "tagtable/tagtablemodel.h"

using namespace Qt::Literals::StringLiterals;
using std::make_shared;

// clazy:excludeall=returning-void-expression,non-pod-global-static

// The tabs of the tag table with the cover, the lyrics and all other tags.
class TagTableEditorTestAccess {
 public:
  static QString StageCover(TagTableEditor &editor, const QList<int> &rows, const QByteArray &image_data, const bool embed, const bool cover_file) {
    QString error;
    editor.model_->ApplyChanges(editor.CoverChanges(rows, image_data, u"image/png"_s, embed, cover_file, &error), u"cover"_s);
    return error;
  }
  static void StageAction(TagTableEditor &editor, const QList<int> &rows, const TagCover &cover) { editor.StageCoverAction(rows, cover, u"cover"_s); }
  static TagTableModel *Model(const TagTableEditor &editor) { return editor.model_; }
  static TagLyricsPanel *Lyrics(const TagTableEditor &editor) { return editor.lyrics_panel_; }
  static TagMoreTab *More(const TagTableEditor &editor) { return editor.more_tab_; }
  static void Save(TagTableEditor &editor) { editor.Save(); }
  static bool IsSaving(const TagTableEditor &editor) { return editor.save_pending_ > 0; }
  static bool CanUndoLastSave(const TagTableEditor &editor) { return editor.action_undo_save_->isEnabled(); }
  static void UndoLastSave(TagTableEditor &editor) { editor.action_undo_save_->trigger(); }
  static void SelectRows(TagTableEditor &editor, const QList<int> &rows) { editor.SelectRows(rows); }
  static bool CanSave(const TagTableEditor &editor) { return editor.action_save_->isEnabled(); }
};

namespace {

using Access = TagTableEditorTestAccess;

QByteArray PngData(const QColor &color) {
  QImage image(17, 11, QImage::Format_RGB32);
  image.fill(color);
  QByteArray data;
  QBuffer buffer(&data);
  buffer.open(QIODevice::WriteOnly);
  image.save(&buffer, "PNG");
  return data;
}

QByteArray FileData(const QString &filename) {
  QFile file(filename);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void WriteData(const QString &filename, const QByteArray &data) {
  QFile file(filename);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  ASSERT_EQ(data.size(), file.write(data));
}

// Answers the message boxes: questions with the given button, warnings with OK.
class MessageBoxAnswer {
 public:
  explicit MessageBoxAnswer(const QMessageBox::StandardButton answer) {
    timer_.setInterval(10);
    QObject::connect(&timer_, &QTimer::timeout, &timer_, [this, answer]() {
      QMessageBox *message_box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
      if (!message_box) return;
      if (message_box->button(answer)) {
        ++questions_;
        message_box->button(answer)->click();
      }
      else {
        ++warnings_;
        texts_ << message_box->text();
        message_box->accept();
      }
    });
    timer_.start();
  }
  int questions() const { return questions_; }
  int warnings() const { return warnings_; }
  std::string text() const { return texts_.join(u'\n').toStdString(); }

 private:
  QTimer timer_;
  int questions_ = 0;
  int warnings_ = 0;
  QStringList texts_;
};

class FakeLyricsProvider : public LyricsProvider {
 public:
  explicit FakeLyricsProvider(QObject *parent = nullptr) : LyricsProvider(u"Fake"_s, true, false, true, nullptr, parent) {}

 protected:
  void StartSearch(const int id, const LyricsSearchRequest &request) override {
    LyricsSearchResult result(u"Found lyrics"_s);
    result.synced_lyrics = u"[00:01.00]Found synced lyrics"_s;
    result.artist = request.artist;
    result.title = request.title;
    QTimer::singleShot(0, this, [this, id, result]() { Q_EMIT SearchFinished(id, LyricsSearchResults() << result); });
  }
};

class TagTablePartsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.isValid());
    tagger_client_ = make_shared<TaggerClient>();
    thread_ = new QThread();
    tagger_client_->moveToThread(thread_);
    thread_->start();
    task_manager_ = make_shared<TaskManager>();
    database_ = make_shared<MemoryDatabase>(nullptr);
    collection_backend_ = make_shared<CollectionBackend>();
    collection_backend_->Init(database_, task_manager_, Song::Source::Collection, QLatin1String(CollectionManager::kSongsTable), QLatin1String(CollectionManager::kDirsTable), QLatin1String(CollectionManager::kSubdirsTable));
    collection_backend_->AddDirectory(dir_.path());
  }

  void TearDown() override {
    thread_->exit();
    thread_->wait(5000);
    delete thread_;
  }

  QString CopyFile(const QString &extension, const QString &basename) const {
    const QString filename = dir_.filePath(basename + u'.' + extension);
    EXPECT_TRUE(QFile::copy(u":/audio/strawberry."_s + extension, filename));
    QFile::setPermissions(filename, QFile::ReadOwner | QFile::WriteOwner);
    return filename;
  }

  // Some of the test files have lyrics.
  QString CopyFileWithoutLyrics(const QString &extension, const QString &basename) const {
    const QString filename = CopyFile(extension, basename);
    EXPECT_TRUE(tagger_client_->SaveSongLyricsBlocking(filename, QString()).success());
    return filename;
  }

  Song ReadSong(const QString &filename) const {
    Song song(Song::Source::LocalFile);
    EXPECT_TRUE(tagger_client_->ReadFileBlocking(filename, song).success());
    return song;
  }

  // Adds the songs to the collection, and returns them from it.
  SongList CollectionSongs(SongList songs) const {
    for (Song &song : songs) {
      song.set_source(Song::Source::Collection);
      song.set_directory_id(1);
    }
    collection_backend_->AddOrUpdateSongs(songs);
    SongList collection_songs;
    for (const Song &song : std::as_const(songs)) collection_songs << CollectionSong(song.url().toLocalFile());
    return collection_songs;
  }

  Song CollectionSong(const QString &filename) const {
    const SongList songs = collection_backend_->GetSongsByUrl(QUrl::fromLocalFile(filename));
    return songs.isEmpty() ? Song() : songs.first();
  }

  QMap<QString, QStringList> Properties(const QString &filename) const {
    QMap<QString, QStringList> properties;
    EXPECT_TRUE(tagger_client_->ReadPropertiesBlocking(filename, &properties).success());
    return properties;
  }

  QByteArray EmbeddedCover(const QString &filename) const {
    QByteArray data;
    tagger_client_->LoadCoverDataBlocking(filename, data);
    return data;
  }

  void Embed(const QString &filename, const QByteArray &data) const {
    SaveTagCoverData cover_data(data, u"image/png"_s);
    cover_data.cover_format = u"png"_s;
    ASSERT_TRUE(tagger_client_->SaveCoverBlocking(filename, cover_data).success());
  }

  template <typename Condition>
  static bool WaitFor(Condition condition, const qint64 timeout = 10000) {
    QElapsedTimer timer;
    timer.start();
    while (!condition()) {
      if (timer.elapsed() > timeout) return false;
      QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    return true;
  }

  // Saving many files takes longer than 10 seconds with a debug build on a slow machine.
  static void WaitForSaving(TagTableEditor *editor) {
    ASSERT_TRUE(WaitFor([editor]() { return !Access::IsSaving(*editor); }, 60000));
    for (int i = 0; i < 5; ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  }

  static void Save(TagTableEditor *editor) {
    Access::Save(*editor);
    WaitForSaving(editor);
  }

  static void UndoLastSave(TagTableEditor *editor) {
    Access::UndoLastSave(*editor);
    WaitForSaving(editor);
  }

  static void Change(TagTableEditor *editor, const int row, const QString &field, const QString &value) {
    Access::Model(*editor)->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{row, field, value}, u"test"_s);
  }

  static void ChangeLyrics(TagTableEditor *editor, const int row, const bool synced, const QString &text, const Song::StorageType storage_type) {
    const QString prefix = synced ? u"synced_lyrics_"_s : u"lyrics_"_s;
    Access::Model(*editor)->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{row, prefix + u"text"_s, text} << TagTableModel::Change{row, prefix + u"storage"_s, QString::number(static_cast<int>(storage_type))}, u"test"_s);
  }

  QTemporaryDir dir_;
  SharedPtr<TaggerClient> tagger_client_;
  QThread *thread_ = nullptr;
  SharedPtr<TaskManager> task_manager_;
  SharedPtr<Database> database_;
  SharedPtr<CollectionBackend> collection_backend_;
};

// The tag, the cover, the lyrics and the name are written with one saving, and taken back with one step, for all formats.
TEST_F(TagTablePartsTest, SavesAndTakesBackAllParts) {

  const QStringList formats = QStringList() << u"mp3"_s << u"flac"_s << u"ogg"_s << u"opus"_s << u"m4a"_s << u"wav"_s << u"aif"_s;
  SongList songs;
  QList<QMap<QString, QStringList>> properties;
  for (int i = 0; i < formats.count(); ++i) {
    const QString filename = CopyFile(formats.at(i), u"a"_s);
    // The first files have a cover before, the others have none.
    if (i < 3) Embed(filename, PngData(Qt::green));
    properties << Properties(filename);
    songs << ReadSong(filename);
  }
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  TagTableModel *model = Access::Model(editor);
  const int count = static_cast<int>(formats.count());
  QList<int> rows;
  for (int row = 0; row < count; ++row) {
    rows << row;
    Change(&editor, row, u"title"_s, u"New title"_s);
    Change(&editor, row, u"filename"_s, u"b"_s);
    ChangeLyrics(&editor, row, false, u"New lyrics\nLine 2"_s, Song::StorageType::Tag);
  }
  EXPECT_EQ(QString(), Access::StageCover(editor, rows, PngData(Qt::red), true, false));
  model->ApplyExtended(rows, u"MOOD"_s, u"Happy"_s, u"test"_s);
  for (int row = 0; row < count; ++row) EXPECT_FALSE(QFile::exists(dir_.filePath(u"b."_s + formats.at(row))));

  MessageBoxAnswer answer(QMessageBox::Cancel);
  Save(&editor);
  EXPECT_EQ(0, answer.warnings()) << answer.text();
  EXPECT_FALSE(model->HasChanges());
  for (int row = 0; row < count; ++row) {
    SCOPED_TRACE(formats.at(row).toStdString());
    const QString filename = dir_.filePath(u"b."_s + formats.at(row));
    ASSERT_TRUE(QFile::exists(filename));
    const Song song = ReadSong(filename);
    EXPECT_EQ(u"New title"_s, song.title());
    EXPECT_EQ(u"New lyrics\nLine 2"_s, song.lyrics());
    EXPECT_EQ(u"New lyrics\nLine 2"_s, model->entry(row).original.lyrics());
    EXPECT_FALSE(QImage::fromData(EmbeddedCover(filename)).isNull());
    EXPECT_TRUE(model->entry(row).original.art_embedded());
    EXPECT_EQ(QStringList(u"Happy"_s), Properties(filename).value(u"MOOD"_s));
  }

  UndoLastSave(&editor);
  EXPECT_EQ(0, answer.warnings()) << answer.text();
  for (int row = 0; row < count; ++row) {
    SCOPED_TRACE(formats.at(row).toStdString());
    const QString filename = dir_.filePath(u"a."_s + formats.at(row));
    ASSERT_TRUE(QFile::exists(filename));
    EXPECT_EQ(properties.at(row), Properties(filename));
    EXPECT_EQ(songs.at(row).lyrics(), ReadSong(filename).lyrics());
    EXPECT_EQ(row < 3 ? PngData(Qt::green) : QByteArray(), EmbeddedCover(filename));
    EXPECT_EQ(row < 3, model->entry(row).original.art_embedded());
    EXPECT_EQ(songs.at(row).lyrics(), model->entry(row).original.lyrics());
  }
  EXPECT_FALSE(model->HasChanges());
  EXPECT_FALSE(Access::CanUndoLastSave(editor));

}

// Several values, a full date, the BPM and a text tag which had no value before are taken back exactly.
TEST_F(TagTablePartsTest, ExtendedTagsAreSavedAndTakenBack) {

  for (const QString &format : {u"mp3"_s, u"flac"_s, u"ogg"_s, u"opus"_s, u"m4a"_s, u"wav"_s}) {
    SCOPED_TRACE(format.toStdString());
    const QString filename = CopyFile(format, u"x_"_s + format);
    QMap<QString, QStringList> properties = Properties(filename);
    properties.insert(u"DATE"_s, QStringList(u"2003-04-05"_s));
    properties.insert(u"BPM"_s, QStringList(u"120"_s));
    properties.insert(u"ARTIST"_s, QStringList() << u"One"_s << u"Two"_s);
    properties.insert(u"MOOD"_s, QStringList() << u"Calm"_s << u"Sad"_s);
    ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(filename, properties).success());
    properties = Properties(filename);
    TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(filename)));
    TagTableModel *model = Access::Model(editor);
    const QList<int> rows = QList<int>() << 0;
    const QString separator = TagMultiValues::Separator();

    // The fields of the table follow the text tags.
    model->ApplyExtended(rows, u"ARTIST"_s, u"Three"_s + separator + u"Four"_s, u"test"_s);
    EXPECT_EQ(u"Three"_s + separator + u"Four"_s, model->Value(0, u"artist"_s));
    model->ApplyExtended(rows, u"DATE"_s, u"2010-11-12"_s, u"test"_s);
    EXPECT_EQ(u"2010"_s, model->Value(0, u"year"_s));
    EXPECT_EQ(QStringList(u"2010-11-12"_s), model->CurrentProperties(0).value(u"DATE"_s));
    model->ApplyExtended(rows, u"MOOD"_s, QString(), u"test"_s);
    EXPECT_FALSE(model->CurrentProperties(0).contains(u"MOOD"_s));
    model->ApplyExtended(rows, u"ISRC"_s, u"DEABC1234567"_s, u"test"_s);
    model->ApplyExtended(rows, u"BPM"_s, u"98"_s, u"test"_s);
    EXPECT_EQ(u"98"_s, model->Value(0, u"bpm"_s));

    MessageBoxAnswer answer(QMessageBox::Cancel);
    Save(&editor);
    EXPECT_EQ(0, answer.warnings()) << answer.text();
    EXPECT_FALSE(model->HasChanges());
    const QMap<QString, QStringList> saved = Properties(filename);
    EXPECT_EQ(QStringList(u"2010-11-12"_s), saved.value(u"DATE"_s));
    EXPECT_EQ(QStringList() << u"Three"_s << u"Four"_s, saved.value(u"ARTIST"_s));
    EXPECT_EQ(QStringList(u"DEABC1234567"_s), saved.value(u"ISRC"_s));
    EXPECT_EQ(QStringList(u"98"_s), saved.value(u"BPM"_s));
    EXPECT_FALSE(saved.contains(u"MOOD"_s));

    UndoLastSave(&editor);
    EXPECT_EQ(0, answer.warnings()) << answer.text();
    EXPECT_EQ(properties, Properties(filename));
  }

}

// A field of the table is the text tag it's shown for, for every format.
TEST_F(TagTablePartsTest, TagKeysOfTheFields) {

  for (const QString &format : {u"mp3"_s, u"flac"_s, u"ogg"_s, u"opus"_s, u"m4a"_s, u"wav"_s, u"wv"_s}) {
    const QString filename = CopyFile(format, u"x"_s);
    TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(filename)));
    TagTableModel *model = Access::Model(editor);
    const Song::FileType filetype = model->entry(0).original.filetype();
    const QMap<QString, QStringList> before = Properties(filename);
    QStringList fields;
    for (const QString &field : TagTableModel::EditableFields()) {
      if (TagMultiValues::TagKey(filetype, field).isEmpty() || !TagTableModel::IsFieldSupported(model->entry(0).current, field)) continue;
      fields << field;
      const bool number = field == "track"_L1 || field == "disc"_L1 || field == "year"_L1 || field == "bpm"_L1;
      Change(&editor, 0, field, number ? u"99"_s : field == "compilation"_L1 ? u"1"_s : u"New "_s + field);
    }
    EXPECT_GE(fields.count(), 12);
    const QMap<QString, QStringList> expected = model->CurrentProperties(0);
    Save(&editor);
    const QMap<QString, QStringList> saved = Properties(filename);
    for (const QString &field : std::as_const(fields)) {
      const QString key = TagMultiValues::TagKey(filetype, field);
      EXPECT_EQ(field, TagMultiValues::FieldForTagKey(filetype, key)) << format.toStdString();
      EXPECT_NE(before.value(key), saved.value(key)) << format.toStdString() << " " << field.toStdString() << " " << key.toStdString();
      // The total of a track or disc number can be kept.
      if (field == "track"_L1 || field == "disc"_L1) continue;
      EXPECT_EQ(expected.value(key), saved.value(key)) << format.toStdString() << " " << field.toStdString();
    }
  }

}

// Editing the field replaces the text tag which was set by hand before.
TEST_F(TagTablePartsTest, FieldReplacesTheTextTag) {

  const QString filename = CopyFile(u"flac"_s, u"a"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(filename)));
  TagTableModel *model = Access::Model(editor);
  model->ApplyExtended(QList<int>() << 0, u"DATE"_s, u"2010-11-12"_s, u"test"_s);
  Change(&editor, 0, u"year"_s, u"1999"_s);
  EXPECT_EQ(QStringList(u"1999"_s), model->CurrentProperties(0).value(u"DATE"_s));
  model->undo_stack()->undo();
  EXPECT_EQ(QStringList(u"2010-11-12"_s), model->CurrentProperties(0).value(u"DATE"_s));
  EXPECT_EQ(u"2010"_s, model->Value(0, u"year"_s));
  model->undo_stack()->undo();
  EXPECT_FALSE(model->HasChanges());

}

TEST_F(TagTablePartsTest, Id3v2Version) {

  const QString filename = CopyFile(u"mp3"_s, u"a"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(filename)));
  editor.show();
  editor.ShowTab(TagTableEditor::Tab::More);
  QComboBox *combobox = editor.findChild<QComboBox*>(u"combobox_id3v2_version"_s);
  ASSERT_NE(nullptr, combobox);
  ASSERT_TRUE(combobox->isVisibleTo(&editor));
  const int before = ReadSong(filename).id3v2_version();
  const int after = combobox->currentData().toInt() == 3 ? 4 : 3;
  const QString title = ReadSong(filename).title();

  combobox->setCurrentIndex(combobox->findData(after));
  Q_EMIT combobox->activated(combobox->currentIndex());
  EXPECT_TRUE(Access::Model(editor)->IsFieldModified(0, u"id3v2_version"_s));
  Save(&editor);
  EXPECT_FALSE(Access::Model(editor)->HasChanges());
  EXPECT_EQ(after, ReadSong(filename).id3v2_version());
  EXPECT_EQ(title, ReadSong(filename).title());
  if (before == 0) return;
  UndoLastSave(&editor);
  EXPECT_EQ(before, ReadSong(filename).id3v2_version());
  EXPECT_EQ(title, ReadSong(filename).title());

}

// Only the part which can't be saved is still a change.
TEST_F(TagTablePartsTest, OnlyTheFailedPartStaysAChange) {

  const QString filename = CopyFile(u"mp3"_s, u"a"_s);
  Song song = CollectionSongs(SongList() << ReadSong(filename)).first();
  TagTableEditor editor(nullptr, tagger_client_, collection_backend_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << song));
  TagTableModel *model = Access::Model(editor);
  Change(&editor, 0, u"title"_s, u"New title"_s);
  ChangeLyrics(&editor, 0, false, u"New lyrics"_s, Song::StorageType::Tag);
  ChangeLyrics(&editor, 0, true, u"[00:01.00]New"_s, Song::StorageType::File);
  // A directory with the name of the LRC file, it can't be written.
  const QString lrc_filename = Utilities::LRCFilename(filename);
  ASSERT_TRUE(QDir().mkpath(lrc_filename + u"/sub"_s));

  MessageBoxAnswer answer(QMessageBox::Cancel);
  Save(&editor);
  EXPECT_EQ(1, answer.warnings());
  EXPECT_EQ(u"New title"_s, ReadSong(filename).title());
  EXPECT_EQ(u"New lyrics"_s, ReadSong(filename).lyrics());
  EXPECT_EQ(QStringList() << u"synced_lyrics_text"_s << u"synced_lyrics_storage"_s, model->ModifiedFields(0));
  EXPECT_EQ(u"[00:01.00]New"_s, model->entry(0).current.synced_lyrics());

  // It's saved with the next saving.
  ASSERT_TRUE(QDir(lrc_filename).removeRecursively());
  Save(&editor);
  EXPECT_EQ(1, answer.warnings());
  EXPECT_FALSE(model->HasChanges());
  EXPECT_EQ("[00:01.00]New", FileData(lrc_filename));

}

// A file which doesn't exist anymore keeps all its changes, and gives one error.
TEST_F(TagTablePartsTest, MissingFileKeepsAllChanges) {

  const QString filename = CopyFile(u"mp3"_s, u"a"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(filename)));
  TagTableModel *model = Access::Model(editor);
  Change(&editor, 0, u"title"_s, u"New title"_s);
  Change(&editor, 0, u"filename"_s, u"b"_s);
  ChangeLyrics(&editor, 0, false, u"New lyrics"_s, Song::StorageType::Tag);
  Access::StageCover(editor, QList<int>() << 0, PngData(Qt::red), true, true);
  model->ApplyExtended(QList<int>() << 0, u"MOOD"_s, u"Happy"_s, u"test"_s);
  const QStringList modified_fields = model->ModifiedFields(0);
  ASSERT_TRUE(QFile::rename(filename, dir_.filePath(u"hidden"_s)));

  MessageBoxAnswer answer(QMessageBox::Cancel);
  Save(&editor);
  EXPECT_EQ(1, answer.warnings());
  EXPECT_EQ(modified_fields, model->ModifiedFields(0));
  EXPECT_TRUE(QDir(dir_.path()).entryList(QStringList(u"cover.*"_s), QDir::Files).isEmpty());
  EXPECT_FALSE(Access::CanUndoLastSave(editor));

}

// A cover file in the album folder is replaced after asking, and the previous one is there again after taking the saving back, unless something else changed it since.
TEST_F(TagTablePartsTest, CoverFileIsTakenBack) {

  SongList songs;
  for (const QString &name : {u"a"_s, u"b"_s}) songs << ReadSong(CopyFile(u"flac"_s, name));
  songs = CollectionSongs(songs);
  TagTableEditor editor(nullptr, tagger_client_, collection_backend_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  const QList<int> rows = QList<int>() << 0 << 1;
  MessageBoxAnswer answer(QMessageBox::Yes);

  // There is no cover file before.
  Access::StageCover(editor, rows, PngData(Qt::red), false, true);
  Save(&editor);
  const QStringList cover_files = QDir(dir_.path()).entryList(QStringList(u"cover.*"_s), QDir::Files);
  ASSERT_EQ(1, cover_files.count());
  const QString cover_file = dir_.filePath(cover_files.first());
  EXPECT_EQ(0, answer.questions());
  EXPECT_EQ(QUrl::fromLocalFile(cover_file), Access::Model(editor)->entry(1).original.art_manual());
  ASSERT_TRUE(WaitFor([this, &songs, &cover_file]() { return CollectionSong(songs.last().url().toLocalFile()).art_manual() == QUrl::fromLocalFile(cover_file); }));
  EXPECT_TRUE(EmbeddedCover(songs.first().url().toLocalFile()).isEmpty());
  UndoLastSave(&editor);
  EXPECT_FALSE(QFile::exists(cover_file));
  EXPECT_TRUE(Access::Model(editor)->entry(1).original.art_manual().isEmpty());
  ASSERT_TRUE(WaitFor([this, &songs]() { return CollectionSong(songs.last().url().toLocalFile()).art_manual().isEmpty(); }));

  // The previous file is written again.
  WriteData(cover_file, "previous cover");
  Access::StageCover(editor, rows, PngData(Qt::blue), false, true);
  Save(&editor);
  EXPECT_EQ(1, answer.questions());
  const QByteArray new_data = FileData(cover_file);
  EXPECT_NE("previous cover", new_data);
  UndoLastSave(&editor);
  EXPECT_EQ("previous cover", FileData(cover_file));
  EXPECT_FALSE(Access::CanUndoLastSave(editor));
  EXPECT_EQ(0, answer.warnings()) << answer.text();

  // Changed by something else after saving.
  Access::StageCover(editor, rows, PngData(Qt::blue), false, true);
  Save(&editor);
  WriteData(cover_file, "other cover");
  UndoLastSave(&editor);
  EXPECT_EQ(1, answer.warnings());
  EXPECT_EQ("other cover", FileData(cover_file));
  // It can be tried again.
  EXPECT_TRUE(Access::CanUndoLastSave(editor));
  WriteData(cover_file, new_data);
  UndoLastSave(&editor);
  EXPECT_EQ("previous cover", FileData(cover_file));
  EXPECT_FALSE(Access::CanUndoLastSave(editor));
  EXPECT_TRUE(Access::Model(editor)->entry(0).original.art_manual().isEmpty());

}

// Different covers for the same cover file are found before anything is written.
TEST_F(TagTablePartsTest, DifferentCoversForOneFile) {

  SongList songs;
  for (const QString &name : {u"a"_s, u"b"_s}) songs << ReadSong(CopyFile(u"flac"_s, name));
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  Access::StageCover(editor, QList<int>() << 0, PngData(Qt::red), true, true);
  Access::StageCover(editor, QList<int>() << 1, PngData(Qt::blue), true, true);
  MessageBoxAnswer answer(QMessageBox::Yes);
  Save(&editor);
  EXPECT_EQ(1, answer.warnings());
  EXPECT_EQ(2, Access::Model(editor)->ModifiedCount());
  EXPECT_TRUE(EmbeddedCover(songs.first().url().toLocalFile()).isEmpty());
  EXPECT_TRUE(QDir(dir_.path()).entryList(QStringList(u"cover.*"_s), QDir::Files).isEmpty());

}

// Deletes the cover files with the embedded covers, also for the other open files with the same cover file, and takes it back.
TEST_F(TagTablePartsTest, DeletedCoverFilesAreTakenBack) {

  const QString cover_file = dir_.filePath(u"front.png"_s);
  WriteData(cover_file, PngData(Qt::green));
  SongList songs;
  for (const QString &name : {u"a"_s, u"b"_s}) {
    const QString filename = CopyFile(u"flac"_s, name);
    Embed(filename, PngData(Qt::red));
    Song song = ReadSong(filename);
    song.set_art_automatic(QUrl::fromLocalFile(cover_file));
    songs << song;
  }
  songs = CollectionSongs(songs);
  TagTableEditor editor(nullptr, tagger_client_, collection_backend_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  TagTableModel *model = Access::Model(editor);
  const QString file_a = songs.first().url().toLocalFile();
  const QString file_b = songs.last().url().toLocalFile();
  MessageBoxAnswer answer(QMessageBox::Yes);

  // Not confirmed, or changed since: the file is kept, and the change too.
  TagCover cover;
  cover.action = TagCover::Action::Delete;
  Access::StageAction(editor, QList<int>() << 0, cover);
  Save(&editor);
  EXPECT_EQ(1, answer.warnings());
  EXPECT_TRUE(QFile::exists(cover_file));
  EXPECT_TRUE(model->IsFieldModified(0, u"cover_change"_s));
  UndoLastSave(&editor);
  EXPECT_EQ(PngData(Qt::red), EmbeddedCover(file_a));
  model->DiscardChanges();

  cover.confirmed_files = ConfirmedCoverFiles(QStringList(cover_file));
  Access::StageAction(editor, QList<int>() << 0, cover);
  Save(&editor);
  EXPECT_EQ(1, answer.warnings()) << answer.text();
  EXPECT_FALSE(QFile::exists(cover_file));
  EXPECT_TRUE(EmbeddedCover(file_a).isEmpty());
  EXPECT_FALSE(EmbeddedCover(file_b).isEmpty());
  EXPECT_FALSE(model->HasChanges());
  EXPECT_TRUE(model->entry(0).original.art_automatic().isEmpty());
  EXPECT_TRUE(model->entry(1).original.art_automatic().isEmpty());
  ASSERT_TRUE(WaitFor([this, &file_a, &file_b]() { return CollectionSong(file_a).art_automatic().isEmpty() && CollectionSong(file_b).art_automatic().isEmpty(); }));

  UndoLastSave(&editor);
  EXPECT_EQ(1, answer.warnings()) << answer.text();
  EXPECT_EQ(PngData(Qt::green), FileData(cover_file));
  EXPECT_EQ(PngData(Qt::red), EmbeddedCover(file_a));
  EXPECT_EQ(QUrl::fromLocalFile(cover_file), model->entry(0).original.art_automatic());
  EXPECT_EQ(QUrl::fromLocalFile(cover_file), model->entry(1).original.art_automatic());
  ASSERT_TRUE(WaitFor([this, &file_a, &file_b, &cover_file]() { return CollectionSong(file_a).art_automatic().toLocalFile() == cover_file && CollectionSong(file_b).art_automatic().toLocalFile() == cover_file; }));
  EXPECT_FALSE(Access::CanUndoLastSave(editor));

}

// The cover can be unset and reset in the collection, the file is not changed.
TEST_F(TagTablePartsTest, UnsetAndResetCover) {

  const QString filename = CopyFile(u"flac"_s, u"a"_s);
  Embed(filename, PngData(Qt::red));
  const Song song = CollectionSongs(SongList() << ReadSong(filename)).first();
  const QByteArray data = FileData(filename);
  TagTableEditor editor(nullptr, tagger_client_, collection_backend_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << song));
  TagTableModel *model = Access::Model(editor);

  ASSERT_TRUE(QMetaObject::invokeMethod(&editor, "UnsetCover"));
  EXPECT_FALSE(CollectionSong(filename).art_unset());
  Save(&editor);
  EXPECT_TRUE(model->entry(0).original.art_unset());
  ASSERT_TRUE(WaitFor([this, &filename]() { return CollectionSong(filename).art_unset(); }));
  UndoLastSave(&editor);
  ASSERT_TRUE(WaitFor([this, &filename]() { return !CollectionSong(filename).art_unset(); }));
  EXPECT_TRUE(CollectionSong(filename).art_embedded());

  ASSERT_TRUE(QMetaObject::invokeMethod(&editor, "UnsetCover"));
  Save(&editor);
  ASSERT_TRUE(QMetaObject::invokeMethod(&editor, "ResetCover"));
  Save(&editor);
  EXPECT_FALSE(model->entry(0).original.art_unset());
  ASSERT_TRUE(WaitFor([this, &filename]() { return !CollectionSong(filename).art_unset(); }));
  EXPECT_EQ(data, FileData(filename));

}

// The lyrics are saved to the collection, the tag or the LRC file, and are taken back from there.
TEST_F(TagTablePartsTest, LyricsStorages) {

  const QString filename = CopyFile(u"mp3"_s, u"a"_s);
  const QString lrc_filename = Utilities::LRCFilename(filename);
  const Song song = CollectionSongs(SongList() << ReadSong(filename)).first();
  TagTableEditor editor(nullptr, tagger_client_, collection_backend_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << song));
  TagTableModel *model = Access::Model(editor);
  const Song::StorageType original_storage = model->entry(0).original.synced_lyrics_storage_type();
  MessageBoxAnswer answer(QMessageBox::Cancel);

  ChangeLyrics(&editor, 0, false, u"In the collection"_s, Song::StorageType::Database);
  ChangeLyrics(&editor, 0, true, u"[00:01.00]In the file"_s, Song::StorageType::File);
  const QByteArray data = FileData(filename);
  Save(&editor);
  EXPECT_FALSE(model->HasChanges());
  EXPECT_EQ(data, FileData(filename));
  EXPECT_EQ("[00:01.00]In the file", FileData(lrc_filename));
  ASSERT_TRUE(WaitFor([this, &filename]() { return CollectionSong(filename).lyrics() == u"In the collection"_s; }));
  EXPECT_EQ(Song::StorageType::Database, CollectionSong(filename).lyrics_storage_type());
  EXPECT_EQ(Song::StorageType::File, CollectionSong(filename).synced_lyrics_storage_type());
  EXPECT_GT(CollectionSong(filename).lrc_mtime(), 0);

  // The LRC file is renamed with the file.
  Change(&editor, 0, u"filename"_s, u"b"_s);
  Save(&editor);
  EXPECT_FALSE(QFile::exists(lrc_filename));
  EXPECT_TRUE(QFile::exists(dir_.filePath(u"b.lrc"_s)));
  UndoLastSave(&editor);
  EXPECT_TRUE(QFile::exists(lrc_filename));
  EXPECT_TRUE(QFile::exists(filename));
  EXPECT_EQ(u"[00:01.00]In the file"_s, model->entry(0).original.synced_lyrics());

  // Another LRC file, renamed with the same saving.
  ChangeLyrics(&editor, 0, true, u"[00:02.00]Other"_s, Song::StorageType::File);
  Change(&editor, 0, u"filename"_s, u"b"_s);
  Save(&editor);
  EXPECT_EQ("[00:02.00]Other", FileData(dir_.filePath(u"b.lrc"_s)));
  UndoLastSave(&editor);
  EXPECT_EQ("[00:01.00]In the file", FileData(lrc_filename));
  EXPECT_EQ(u"[00:01.00]In the file"_s, model->entry(0).original.synced_lyrics());

  // Removing the lyrics removes the LRC file.
  ChangeLyrics(&editor, 0, true, QString(), Song::StorageType::File);
  Save(&editor);
  EXPECT_FALSE(QFile::exists(lrc_filename));
  EXPECT_TRUE(model->entry(0).original.synced_lyrics().isEmpty());
  UndoLastSave(&editor);
  EXPECT_EQ("[00:01.00]In the file", FileData(lrc_filename));
  EXPECT_EQ(Song::StorageType::File, model->entry(0).original.synced_lyrics_storage_type());
  EXPECT_EQ(0, answer.warnings()) << answer.text();
  EXPECT_EQ(Song::StorageType::None, original_storage);

}

// The button of the toolbar for the actions which have no space is created by Qt.
TEST_F(TagTablePartsTest, ToolbarExtensionHasAName) {

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  const QToolButton *button = editor.findChild<QToolButton*>(u"qt_toolbar_ext_button"_s);
  ASSERT_TRUE(button);
  EXPECT_FALSE(button->accessibleName().isEmpty());

}

// An LRC file which can't be read before is not replaced, it could not be taken back.
TEST_F(TagTablePartsTest, UnreadableLrcFileIsKept) {

  const QString filename = CopyFile(u"flac"_s, u"a"_s);
  const QString lrc_filename = Utilities::LRCFilename(filename);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(filename)));
  ChangeLyrics(&editor, 0, true, u"[00:01.00]New"_s, Song::StorageType::File);
  constexpr qint64 kSize = 65LL * 1024 * 1024;
  QFile file(lrc_filename);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly) && file.resize(kSize));
  file.close();
  MessageBoxAnswer answer(QMessageBox::Cancel);
  Save(&editor);
  EXPECT_EQ(1, answer.warnings());
  EXPECT_TRUE(Access::Model(editor)->HasChanges());
  EXPECT_EQ(kSize, QFileInfo(lrc_filename).size());

}

#ifndef Q_OS_WIN32
// Links are only used when they point to an LRC file.
TEST_F(TagTablePartsTest, LrcFileLinks) {

  const QString filename = CopyFile(u"flac"_s, u"a"_s);
  const QString lrc_filename = dir_.filePath(u"a.lrc"_s);
  const QString text_filename = dir_.filePath(u"text"_s);
  const QString other_lrc_filename = dir_.filePath(u"other.lrc"_s);
  WriteData(text_filename, "text");
  WriteData(other_lrc_filename, "[00:01.00]Other");
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(filename)));
  ChangeLyrics(&editor, 0, true, u"[00:01.00]New"_s, Song::StorageType::File);
  ASSERT_TRUE(QFile::link(text_filename, lrc_filename));
  {
    MessageBoxAnswer answer(QMessageBox::Cancel);
    Save(&editor);
    EXPECT_EQ(1, answer.warnings());
  }
  EXPECT_TRUE(Access::Model(editor)->HasChanges());
  EXPECT_EQ("text", FileData(text_filename));

  ASSERT_TRUE(QFile::remove(lrc_filename));
  ASSERT_TRUE(QFile::link(other_lrc_filename, lrc_filename));
  Save(&editor);
  EXPECT_FALSE(Access::Model(editor)->HasChanges());
  EXPECT_EQ("[00:01.00]New", FileData(other_lrc_filename));

  // A link which was created with the previous name since the file was renamed is kept.
  ASSERT_TRUE(QFile::remove(lrc_filename));
  WriteData(lrc_filename, "[00:01.00]New");
  Change(&editor, 0, u"filename"_s, u"b"_s);
  Save(&editor);
  ASSERT_TRUE(QFile::exists(dir_.filePath(u"b.flac"_s)));
  ASSERT_TRUE(QFile::exists(dir_.filePath(u"b.lrc"_s)));
  const QString missing_filename = dir_.filePath(u"missing"_s);
  ASSERT_TRUE(QFile::link(missing_filename, lrc_filename));
  MessageBoxAnswer answer(QMessageBox::Cancel);
  UndoLastSave(&editor);
  EXPECT_EQ(1, answer.warnings());
  EXPECT_TRUE(QFile::exists(dir_.filePath(u"b.lrc"_s)));
  EXPECT_FALSE(QFile::exists(missing_filename));

}
#endif

// Lyrics which were changed by something else since the saving are kept.
TEST_F(TagTablePartsTest, LyricsChangedSinceAreKept) {

  const QString filename = CopyFile(u"flac"_s, u"a"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(filename)));
  ChangeLyrics(&editor, 0, false, u"New lyrics"_s, Song::StorageType::Tag);
  Access::StageCover(editor, QList<int>() << 0, PngData(Qt::red), true, false);
  Save(&editor);
  ASSERT_TRUE(tagger_client_->SaveSongLyricsBlocking(filename, u"Other lyrics"_s).success());
  Embed(filename, PngData(Qt::yellow));
  MessageBoxAnswer answer(QMessageBox::Cancel);
  UndoLastSave(&editor);
  EXPECT_EQ(1, answer.warnings());
  EXPECT_EQ(u"Other lyrics"_s, ReadSong(filename).lyrics());
  EXPECT_EQ(PngData(Qt::yellow), EmbeddedCover(filename));

}

// Synced lyrics without times are not saved, and are shown to correct them.
TEST_F(TagTablePartsTest, InvalidSyncedLyricsAreNotSaved) {

  SongList songs;
  for (const QString &name : {u"a"_s, u"b"_s}) songs << ReadSong(CopyFile(u"flac"_s, name));
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  editor.show();
  Change(&editor, 0, u"title"_s, u"New title"_s);
  ChangeLyrics(&editor, 1, true, u"No time"_s, Song::StorageType::Tag);
  MessageBoxAnswer answer(QMessageBox::Cancel);
  Save(&editor);
  EXPECT_EQ(1, answer.warnings());
  EXPECT_NE(u"New title"_s, ReadSong(songs.first().url().toLocalFile()).title());
  EXPECT_EQ(static_cast<int>(TagTableEditor::Tab::Lyrics), editor.findChild<QTabWidget*>(u"tabs"_s)->currentIndex());
  const LyricsTab *tab = Access::Lyrics(editor)->lyrics_tab(true);
  EXPECT_TRUE(tab->isVisible());
  EXPECT_EQ(u"No time"_s, tab->lyrics()->toPlainText());

}

// The text is one change when the field is left, and is only for the files it was typed for.
TEST_F(TagTablePartsTest, TypedLyrics) {

  SongList songs;
  for (const QString &name : {u"a"_s, u"b"_s}) songs << ReadSong(CopyFileWithoutLyrics(u"flac"_s, name));
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  editor.show();
  TagTableModel *model = Access::Model(editor);
  Access::SelectRows(editor, QList<int>() << 0);
  editor.ShowTab(TagTableEditor::Tab::Lyrics);
  LyricsTab *tab = Access::Lyrics(editor)->lyrics_tab(false);
  EXPECT_FALSE(Access::CanSave(editor));
  tab->lyrics()->setPlainText(u"Typed"_s);
  EXPECT_TRUE(Access::CanSave(editor));
  EXPECT_FALSE(model->HasChanges());

  // Selecting another file.
  Access::SelectRows(editor, QList<int>() << 1);
  EXPECT_EQ(u"Typed"_s, model->entry(0).current.lyrics());
  EXPECT_EQ(Song::StorageType::Tag, model->entry(0).current.lyrics_storage_type());
  EXPECT_FALSE(model->IsModified(1));
  EXPECT_TRUE(tab->lyrics()->toPlainText().isEmpty());

  // Different lyrics are only replaced when something is typed.
  Access::SelectRows(editor, QList<int>() << 0 << 1);
  EXPECT_TRUE(tab->lyrics()->toPlainText().isEmpty());
  EXPECT_FALSE(tab->lyrics()->placeholderText().isEmpty());
  Access::SelectRows(editor, QList<int>() << 1);
  EXPECT_EQ(u"Typed"_s, model->entry(0).current.lyrics());
  EXPECT_FALSE(model->IsModified(1));

  // Removing all of the text again is no change.
  Access::SelectRows(editor, QList<int>() << 0);
  EXPECT_EQ(u"Typed"_s, tab->lyrics()->toPlainText());
  tab->lyrics()->clear();
  Access::SelectRows(editor, QList<int>() << 1);
  EXPECT_FALSE(model->HasChanges());

  // Closing asks for text which was typed.
  tab->lyrics()->setPlainText(u"Typed again"_s);
  {
    MessageBoxAnswer answer(QMessageBox::Cancel);
    editor.close();
    EXPECT_EQ(1, answer.questions());
    EXPECT_TRUE(editor.isVisible());
  }
  MessageBoxAnswer answer(QMessageBox::Save);
  editor.close();
  WaitForSaving(&editor);
  EXPECT_EQ(1, answer.questions());
  EXPECT_FALSE(editor.isVisible());
  EXPECT_EQ(u"Typed again"_s, ReadSong(songs.last().url().toLocalFile()).lyrics());

}

// The lyrics which are missing are found online, and are changes too.
TEST_F(TagTablePartsTest, FetchedLyrics) {

  SharedPtr<LyricsProviders> lyrics_providers = make_shared<LyricsProviders>();
  FakeLyricsProvider *provider = new FakeLyricsProvider();
  lyrics_providers->AddProvider(provider);
  SongList songs;
  for (const QString &name : {u"a"_s, u"b"_s}) songs << ReadSong(CopyFileWithoutLyrics(u"flac"_s, name));
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, lyrics_providers, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  editor.show();
  TagTableModel *model = Access::Model(editor);
  ChangeLyrics(&editor, 0, false, u"My lyrics"_s, Song::StorageType::Tag);
  Access::SelectRows(editor, QList<int>() << 0 << 1);
  editor.ShowTab(TagTableEditor::Tab::Lyrics);
  const LyricsTab *tab = Access::Lyrics(editor)->lyrics_tab(false);
  ASSERT_TRUE(tab->fetch_button()->isEnabled());
  EXPECT_FALSE(tab->search_button()->isEnabled());
  tab->fetch_button()->click();
  ASSERT_TRUE(WaitFor([model]() { return !model->entry(1).current.lyrics().isEmpty() && !model->entry(1).current.synced_lyrics().isEmpty() && !model->entry(0).current.synced_lyrics().isEmpty(); }));
  EXPECT_EQ(u"My lyrics"_s, model->entry(0).current.lyrics());
  EXPECT_EQ(u"Found lyrics"_s, model->entry(1).current.lyrics());
  EXPECT_TRUE(ReadSong(songs.last().url().toLocalFile()).lyrics().isEmpty());

}

// All tags of the selected files, different values are kept, and a removed tag is still shown.
TEST_F(TagTablePartsTest, MoreTab) {

  SongList songs;
  for (const QString &name : {u"a"_s, u"b"_s}) {
    const QString filename = CopyFile(u"flac"_s, name);
    QMap<QString, QStringList> properties = Properties(filename);
    properties.insert(u"MOOD"_s, QStringList(u"Mood "_s + name));
    properties.insert(u"LYRICS"_s, QStringList(u"Lyrics"_s));
    ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(filename, properties).success());
    songs << ReadSong(filename);
  }
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  editor.show();
  editor.findChild<QAction*>(u"action_extended_tags"_s)->trigger();
  EXPECT_EQ(static_cast<int>(TagTableEditor::Tab::More), editor.findChild<QTabWidget*>(u"tabs"_s)->currentIndex());
  Access::SelectRows(editor, QList<int>() << 0 << 1);
  TagTableModel *model = Access::Model(editor);
  QTableWidget *table = editor.findChild<QTableWidget*>(u"table_extended_tags"_s);
  ASSERT_NE(nullptr, table);
  const auto row_of = [table](const QString &key) {
    for (int row = 0; row < table->rowCount(); ++row) {
      if (table->item(row, 0)->text() == key) return row;
    }
    return -1;
  };
  const auto process_events = []() { for (int i = 0; i < 3; ++i) QCoreApplication::processEvents(); };
  ASSERT_NE(-1, row_of(u"MOOD"_s));
  EXPECT_EQ(u"<keep>"_s, table->item(row_of(u"MOOD"_s), 1)->text());
  EXPECT_EQ(-1, row_of(u"LYRICS"_s));
  EXPECT_FALSE(Access::More(editor)->AddField(u"LYRICS"_s).isEmpty());

  // An added field without a value is no change.
  EXPECT_TRUE(Access::More(editor)->AddField(u"ISRC"_s).isEmpty());
  ASSERT_NE(-1, row_of(u"ISRC"_s));
  EXPECT_FALSE(model->HasChanges());
  Access::More(editor)->Commit();
  table->item(row_of(u"ISRC"_s), 1)->setText(u"DEABC1234567"_s);
  process_events();
  EXPECT_EQ(QStringList(u"DEABC1234567"_s), model->CurrentProperties(1).value(u"ISRC"_s));
  EXPECT_TRUE(table->item(row_of(u"ISRC"_s), 0)->font().bold());

  table->selectRow(row_of(u"MOOD"_s));
  editor.findChild<QPushButton*>(u"button_remove_field"_s)->click();
  EXPECT_FALSE(model->CurrentProperties(0).contains(u"MOOD"_s));
  ASSERT_NE(-1, row_of(u"MOOD"_s));
  EXPECT_TRUE(table->item(row_of(u"MOOD"_s), 0)->font().strikeOut());
  model->undo_stack()->undo();
  EXPECT_EQ(u"<keep>"_s, table->item(row_of(u"MOOD"_s), 1)->text());

  // The table of the files follows, and the changes in the tab are marked.
  table->item(row_of(u"TITLE"_s), 1)->setText(u"New title"_s);
  process_events();
  EXPECT_EQ(u"New title"_s, model->Value(0, u"title"_s));
  EXPECT_TRUE(editor.findChild<QTabWidget*>(u"tabs"_s)->tabText(3).endsWith(u'*'));
  EXPECT_FALSE(editor.findChild<QLabel*>(u"label_file_details"_s)->text().isEmpty());

}

// The play statistics are reset with the saving, and can be taken back.
TEST_F(TagTablePartsTest, ResetStatistics) {

  const QString filename = CopyFile(u"mp3"_s, u"a"_s);
  ASSERT_TRUE(tagger_client_->SaveSongPlaycountBlocking(filename, 5).success());
  Song song = ReadSong(filename);
  ASSERT_EQ(5U, song.playcount());
  song.set_skipcount(2);
  song.set_lastplayed(1700000000);
  song = CollectionSongs(SongList() << song).first();
  TagTableEditor editor(nullptr, tagger_client_, collection_backend_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << song));
  editor.show();
  editor.ShowTab(TagTableEditor::Tab::More);
  QPushButton *button = editor.findChild<QPushButton*>(u"button_reset_statistics"_s);
  ASSERT_NE(nullptr, button);
  ASSERT_TRUE(button->isEnabled());
  button->click();
  EXPECT_FALSE(button->isEnabled());
  EXPECT_EQ(5U, CollectionSong(filename).playcount());
  QSet<QUrl> statistics_files;
  QObject::connect(&editor, &TagTableEditor::SongsSaved, &editor, [&statistics_files](const QList<QUrl>&, const SongList&, const QSet<QUrl>&, const QSet<QUrl>&, const QSet<QUrl> &files) { statistics_files = files; });
  Save(&editor);
  EXPECT_EQ(1, statistics_files.count());
  ASSERT_TRUE(WaitFor([this, &filename]() { return CollectionSong(filename).playcount() == 0; }));
  EXPECT_EQ(0U, CollectionSong(filename).skipcount());
  EXPECT_EQ(0U, ReadSong(filename).playcount());
  EXPECT_LE(CollectionSong(filename).lastplayed(), 0);

  UndoLastSave(&editor);
  ASSERT_TRUE(WaitFor([this, &filename]() { return CollectionSong(filename).playcount() == 5; }));
  EXPECT_EQ(2U, CollectionSong(filename).skipcount());
  EXPECT_EQ(5U, ReadSong(filename).playcount());
  EXPECT_EQ(1700000000, CollectionSong(filename).lastplayed());

}

// Files from the file browser are opened in the tag table, also from directories.
TEST_F(TagTablePartsTest, OpenFiles) {

  const QString file_a = CopyFile(u"mp3"_s, u"a"_s);
  ASSERT_TRUE(QDir(dir_.path()).mkpath(u"sub"_s));
  const QString file_b = CopyFile(u"flac"_s, u"sub/b"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  int opened = 0;
  EXPECT_TRUE(editor.OpenFiles(QStringList() << file_a << dir_.filePath(u"sub"_s), [&opened]() { ++opened; }));
  EXPECT_EQ(1, opened);
  EXPECT_EQ(2, Access::Model(editor)->rowCount());

}

// The window stays usable while many files are saved.
TEST_F(TagTablePartsTest, ManyFiles) {

  SongList songs;
  QList<int> rows;
  QImage image(1500, 1500, QImage::Format_RGB32);
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) image.setPixel(x, y, qRgb((x * y) % 251, (x * 7 + y) % 241, (x ^ y) & 255));
  }
  QByteArray data;
  QBuffer buffer(&data);
  ASSERT_TRUE(buffer.open(QIODevice::WriteOnly));
  ASSERT_TRUE(image.save(&buffer, "PNG"));
  for (int i = 0; i < 100; ++i) {
    const QString filename = CopyFile(u"flac"_s, QString::number(i));
    songs << ReadSong(filename);
    rows << i;
  }
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  editor.show();
  for (const int row : rows) Change(&editor, row, u"title"_s, u"New title"_s);
  Access::StageCover(editor, rows, data, true, true);
  QElapsedTimer timer;
  qint64 longest = 0;
  QTimer beat;
  beat.setInterval(0);
  QObject::connect(&beat, &QTimer::timeout, &beat, [&timer, &longest]() {
    longest = std::max(longest, timer.elapsed());
    timer.start();
  });
  QElapsedTimer total;
  total.start();
  timer.start();
  beat.start();
  Save(&editor);
  qInfo() << "saved" << total.elapsed() << "ms, longest block" << longest << "ms";
  EXPECT_FALSE(Access::Model(editor)->HasChanges());
  longest = 0;
  timer.start();
  total.start();
  UndoLastSave(&editor);
  qInfo() << "taken back" << total.elapsed() << "ms, longest block" << longest << "ms";
  for (const int row : rows) EXPECT_FALSE(Access::Model(editor)->entry(row).original.art_embedded());

}

// The cover files are only restored when they are as they were written.
TEST_F(TagTablePartsTest, RestoreFile) {

  const QString filename = dir_.filePath(u"file"_s);
  WriteData(filename, "before");
  std::optional<TagSaveUndo::FileChange> change = TagSaveUndo::FileBefore(filename);
  ASSERT_TRUE(change.has_value());
  WriteData(filename, "after");
  TagSaveUndo::SetFileAfter(&*change);
  WriteData(filename, "other");
  EXPECT_FALSE(TagSaveUndo::RestoreFile(*change).isEmpty());
  EXPECT_EQ("other", FileData(filename));
  WriteData(filename, "after");
  EXPECT_TRUE(TagSaveUndo::RestoreFile(*change).isEmpty());
  EXPECT_EQ("before", FileData(filename));

#ifndef Q_OS_WIN32
  // A deleted link is a link again.
  const QString link = dir_.filePath(u"link"_s);
  ASSERT_TRUE(QFile::link(filename, link));
  change = TagSaveUndo::FileBefore(link);
  ASSERT_TRUE(change.has_value());
  ASSERT_TRUE(QFile::remove(link));
  TagSaveUndo::SetFileAfter(&*change);
  EXPECT_TRUE(TagSaveUndo::RestoreFile(*change).isEmpty());
  EXPECT_TRUE(QFileInfo(link).isSymLink());
  EXPECT_EQ("before", FileData(link));
#endif

}

}  // namespace
