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

#include "gtest_include.h"

#include <chrono>
#include <future>
#include <memory>
#include <utility>

#include <iostream>

#include <QFile>
#include <QDir>
#include <QTemporaryDir>
#include <QThread>
#include <QEventLoop>
#include <QElapsedTimer>
#include <QTimer>
#include <QTableView>
#include <QTest>
#include <QHeaderView>
#include <QStandardItemModel>
#include <QComboBox>
#include <QUndoStack>
#include <QCompleter>
#include <QAbstractItemView>
#include <QThreadPool>
#include <QSortFilterProxyModel>
#include <QAction>
#include <QMenu>
#include <QItemSelectionModel>
#include <QUrl>
#include <QLabel>
#include <QLineEdit>
#include <QImage>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QWheelEvent>
#include <QMessageBox>
#include <QPushButton>
#include <QToolButton>
#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QFileInfo>
#include <QBuffer>
#include <QColor>
#include <QList>
#include <QStringList>
#include <QByteArray>
#include <QMap>
#include <QPair>

#ifdef Q_OS_UNIX
#  include <sys/types.h>
#  include <sys/stat.h>
#  include <fcntl.h>
#  include <unistd.h>
#endif

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "core/settings.h"
#include "core/networkaccessmanager.h"
#include "core/database.h"
#include "core/taskmanager.h"
#include "collection/collectionbackend.h"
#include "collection/collectionmanager.h"
#include "tagger/taggerclient.h"
#include "collection/collectionplaylistitem.h"
#include "playlist/playlist.h"
#include "playlist/songplaylistitem.h"
#include "tagtable/tagtableplaylist.h"
#include "tagger/savetagcoverdata.h"
#include "tagger/tagid3v2version.h"
#include "tagtable/tagtableeditor.h"
#include "widgets/marqueetoolbutton.h"
#include "tagtable/tagmultivalues.h"
#include "tagtable/tagtablemodel.h"
#include "tagtable/tagtablefiltermodel.h"
#include "tagtable/tagconverterdialog.h"
#include "tagtable/tagexport.h"
#include "core/mimedata.h"

#include "animatedcoveranswer.h"

using namespace Qt::Literals::StringLiterals;
using std::make_shared;

// clazy:excludeall=returning-void-expression

class TagTableEditorTestAccess {
 public:
  // Adds the cover to the changes, returns the error.
  static QString StageCover(TagTableEditor &editor, const QList<int> &rows, const QByteArray &image_data, const QString &mimetype, const bool embed, const bool cover_file) {
    QString error;
    editor.model_->ApplyChanges(editor.CoverChanges(rows, image_data, mimetype, embed, cover_file, &error), u"cover"_s);
    return error;
  }
  static void RefreshRows(TagTableEditor &editor, const QList<int> &rows) { editor.RefreshRows(rows); }
  static QList<int> SelectedOrAllRows(const TagTableEditor &editor) { return editor.SelectedOrAllRows(); }
  static QList<int> RowsForOnlineSearch(const TagTableEditor &editor) { return editor.RowsForOnlineSearch(); }
  static TagTableFilterModel *Proxy(const TagTableEditor &editor) { return editor.proxy_; }
  static void ApplyChecks(TagTableEditor &editor) { editor.ApplyChecks(); }
  static void ShowAllFiles(TagTableEditor &editor) { editor.ShowAllFiles(); }
  static QComboBox *FieldCombo(const TagTableEditor &editor, const QString &field) { return editor.field_combos_.value(field); }
  static QString StatusText(const TagTableEditor &editor) { return editor.label_status_->text(); }
  static bool CanUndoLastSave(const TagTableEditor &editor) { return editor.action_undo_save_->isEnabled(); }
  static void UndoLastSave(TagTableEditor &editor) { editor.action_undo_save_->trigger(); }
  static void ApplyIdentifiedSongs(TagTableEditor &editor, const QList<std::pair<Song, Song>> &songs) { editor.ApplyIdentifiedSongs(songs); }
  static void ShowSongs(TagTableEditor &editor, const SongList &songs) { editor.ShowSongs(songs); }
  static bool IsCompact(const TagTableEditor &editor) { return editor.compact_; }
  static bool IsSaving(const TagTableEditor &editor) { return editor.save_pending_ > 0; }
  static void Save(TagTableEditor &editor) { editor.Save(); }
  static bool ApplyInput(TagTableEditor &editor) { return editor.ApplyInput(); }
  static bool CanUndo(const TagTableEditor &editor) { return editor.action_undo_->isEnabled(); }
  // Opens the menu and clicks on the check, returns the text it had in the menu.
  static QString ToggleCheck(TagTableEditor &editor, const TagTableFilterModel::Check check) {
    editor.UpdateChecksMenu();
    const QList<QAction*> actions = editor.menu_checks_->actions();
    for (QAction *action : actions) {
      if (action->data().toInt() != static_cast<int>(check)) continue;
      const QString text = action->text();
      action->trigger();
      return text;
    }
    return QString();
  }
};

namespace {

// Answers the message boxes of the tag table: questions with the given button, warnings with OK.
class MessageBoxAnswer {
 public:
  explicit MessageBoxAnswer(const QMessageBox::StandardButton answer) : questions_(0), warnings_(0) {
    timer_.setInterval(10);
    QObject::connect(&timer_, &QTimer::timeout, &timer_, [this, answer]() {
      QMessageBox *message_box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
      if (!message_box) return;
      if (message_box->icon() == QMessageBox::Question) {
        ++questions_;
        ASSERT_NE(message_box->button(answer), nullptr);
        message_box->button(answer)->click();
      }
      else {
        ++warnings_;
        message_box->accept();
      }
    });
    timer_.start();
  }

  int questions() const { return questions_; }
  int warnings() const { return warnings_; }

 private:
  QTimer timer_;
  int questions_;
  int warnings_;
};

class TagTableEditorTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.isValid());
    tagger_client_ = make_shared<TaggerClient>();
    thread_ = new QThread();
    tagger_client_->moveToThread(thread_);
    thread_->start();
  }

  void TearDown() override {
    thread_->exit();
    thread_->wait(5000);
    delete thread_;
  }

  QString CopyResource(const QString &resource, const QString &name) const {
    const QString filename = dir_.filePath(name);
    QFile::copy(resource, filename);
    QFile::setPermissions(filename, QFile::ReadOwner | QFile::WriteOwner);
    return filename;
  }

  Song ReadSong(const QString &filename) const {
    Song song;
    tagger_client_->ReadFileBlocking(filename, song);
    return song;
  }

  static TagTableModel *Model(TagTableEditor *editor) {
    QTableView *table = editor->findChild<QTableView*>();
    return qobject_cast<TagTableModel*>(qobject_cast<QSortFilterProxyModel*>(table->model())->sourceModel());
  }

  static void SaveAndWait(TagTableEditor *editor) {
    QEventLoop loop;
    QObject::connect(editor, &TagTableEditor::SongsSaved, &loop, &QEventLoop::quit);
    QTimer::singleShot(10000, &loop, &QEventLoop::quit);
    for (QAction *action : editor->findChildren<QAction*>()) {
      if (action->shortcut() == QKeySequence(QKeySequence::Save)) {
        action->trigger();
        break;
      }
    }
    loop.exec();
  }

  // Processes events until the saving is finished, and the action which waited for it was continued.
  static void WaitForSaving(TagTableEditor *editor) {
    QElapsedTimer timer;
    timer.start();
    while (TagTableEditorTestAccess::IsSaving(*editor) && timer.elapsed() < 10000) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    ASSERT_FALSE(TagTableEditorTestAccess::IsSaving(*editor));
    for (int i = 0; i < 5; ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  }

  static void WriteCover(TagTableEditor *editor, const QList<int> &rows, const QByteArray &image_data, const QString &mimetype, const bool embed, const bool cover_file) {
    EXPECT_EQ(QString(), TagTableEditorTestAccess::StageCover(*editor, rows, image_data, mimetype, embed, cover_file));
    TagTableEditorTestAccess::Save(*editor);
    WaitForSaving(editor);
  }

  static void UndoLastSaveAndWait(TagTableEditor *editor) {
    TagTableEditorTestAccess::UndoLastSave(*editor);
    QElapsedTimer timer;
    timer.start();
    while (TagTableEditorTestAccess::IsSaving(*editor) && timer.elapsed() < 10000) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    ASSERT_FALSE(TagTableEditorTestAccess::IsSaving(*editor));
  }

  QMap<QString, QStringList> ReadProperties(const QString &filename) const {
    QMap<QString, QStringList> properties;
    EXPECT_TRUE(tagger_client_->ReadPropertiesBlocking(filename, &properties).success());
    return properties;
  }

  void WriteProperties(const QString &filename, const QMap<QString, QStringList> &properties) const {
    ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(filename, properties).success());
  }

  static void Change(TagTableEditor *editor, const int row, const QString &field, const QString &value) {
    Model(editor)->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{row, field, value}, u"test"_s);
  }

  // Closes the window like the user does, and waits until a saving started by it is finished.
  static void CloseAndWait(TagTableEditor *editor) {
    editor->close();
    QElapsedTimer timer;
    timer.start();
    while (TagTableEditorTestAccess::IsSaving(*editor) && timer.elapsed() < 10000) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    ASSERT_FALSE(TagTableEditorTestAccess::IsSaving(*editor));
  }

  QTemporaryDir dir_;
  SharedPtr<TaggerClient> tagger_client_;
  QThread *thread_ = nullptr;
};

// TagLib 1 joins several values with a space, TagLib 2 with " / ", the table shows the separator in both cases.
TEST(TagMultiValuesTest, JoinedValuesOfTheTagger) {

  const QStringList joined = QStringList() << u"A1 A2"_s << u"A1, A2"_s << u"A1 / A2"_s << u"A1"_s;
  for (const QString &artist : joined) {
    Song song;
    song.set_filetype(Song::FileType::FLAC);
    song.set_artist(artist);
    TagMultiValues::ApplyProperties({ { u"ARTIST"_s, QStringList() << u"A1"_s << u"A2"_s } }, &song);
    EXPECT_EQ(song.artist(), u"A1\\\\A2"_s);
  }

}

TEST_F(TagTableEditorTest, FilenameToTagAndRename) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"03 - Air - Sexy Boy.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.flac"_s, u"04 - Air - Kelly Watch the Stars.flac"_s);

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a) << ReadSong(file_b)));
  TagTableModel *model = Model(&editor);
  ASSERT_EQ(model->rowCount(), 2);

  // Filename - Tag for all rows.
  TagConverterDialog converter(TagConverterDialog::Mode::FilenameToTag, model, QList<int>() << 0 << 1);
  QComboBox *pattern = converter.findChild<QComboBox*>();
  ASSERT_NE(pattern, nullptr);
  pattern->setEditText(u"%track% - %artist% - %title%"_s);
  const QList<TagTableModel::Change> changes = converter.Changes();
  model->ApplyChanges(changes, u"test"_s);
  EXPECT_EQ(model->Value(0, u"title"_s), u"Sexy Boy"_s);
  EXPECT_EQ(model->Value(1, u"track"_s), u"4"_s);
  EXPECT_TRUE(model->HasChanges());

  // Undo and redo.
  model->undo_stack()->undo();
  EXPECT_FALSE(model->HasChanges());
  model->undo_stack()->redo();
  EXPECT_TRUE(model->HasChanges());

  // Rename the first file through the model.
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"filename"_s, u"Air - Sexy Boy"_s}, u"rename"_s);

  SaveAndWait(&editor);

  EXPECT_FALSE(model->HasChanges());
  const QString renamed = dir_.filePath(u"Air - Sexy Boy.mp3"_s);
  EXPECT_TRUE(QFile::exists(renamed));
  EXPECT_FALSE(QFile::exists(file_a));

  const Song song_a = ReadSong(renamed);
  EXPECT_EQ(song_a.title(), u"Sexy Boy"_s);
  EXPECT_EQ(song_a.artist(), u"Air"_s);
  EXPECT_EQ(song_a.track(), 3);

  const Song song_b = ReadSong(file_b);
  EXPECT_EQ(song_b.title(), u"Kelly Watch the Stars"_s);
  EXPECT_EQ(song_b.track(), 4);

}

TEST_F(TagTableEditorTest, FilenameCantLeaveTheDirectory) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a)));
  TagTableModel *model = Model(&editor);

  // Names which are only a path are ignored, path separators are replaced.
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"filename"_s, u".."_s}, u"rename"_s);
  EXPECT_FALSE(model->HasChanges());
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"filename"_s, u"../escaped"_s}, u"rename"_s);
  EXPECT_EQ(model->Value(0, u"filename"_s), u"..\u2215escaped"_s);

  SaveAndWait(&editor);

  EXPECT_TRUE(QFile::exists(dir_.filePath(u"..\u2215escaped.mp3"_s)));
  EXPECT_FALSE(QFile::exists(QFileInfo(dir_.path()).dir().filePath(u"escaped.mp3"_s)));

}

TEST_F(TagTableEditorTest, TagToFilenameReplacesCharacters) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  TagTableModel *model = Model(&editor);
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"Live: Who?"_s}, u"test"_s);

  TagConverterDialog converter(TagConverterDialog::Mode::TagToFilename, model, QList<int>() << 0);
  const QList<QComboBox*> comboboxes = converter.findChildren<QComboBox*>();
  ASSERT_EQ(comboboxes.count(), 2);
  comboboxes.at(0)->setEditText(u"%title%"_s);
  // The similar characters are the default.
  EXPECT_EQ(comboboxes.at(1)->currentIndex(), 0);
  const QStringList expected = QStringList() << u"Live\uA789 Who\uFF1F"_s << u"Live - Who"_s << u"Live_ Who_"_s;
  ASSERT_EQ(comboboxes.at(1)->count(), expected.count());
  for (int i = 0; i < expected.count(); ++i) {
    comboboxes.at(1)->setCurrentIndex(i);
    const QList<TagTableModel::Change> preview = converter.Changes();
    ASSERT_EQ(preview.count(), 1);
    EXPECT_EQ(preview.first().value, expected.at(i));
  }
  comboboxes.at(1)->setCurrentIndex(0);
  const QList<TagTableModel::Change> changes = converter.Changes();

  // The file is really renamed to this name.
  model->ApplyChanges(changes, u"rename"_s);
  SaveAndWait(&editor);
  EXPECT_TRUE(QFile::exists(dir_.filePath(u"Live\uA789 Who\uFF1F.mp3"_s)));

}

TEST_F(TagTableEditorTest, ConverterDialogShowsAllTexts) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  TagTableModel *model = Model(&editor);

  const QList<TagConverterDialog::Mode> modes = QList<TagConverterDialog::Mode>() << TagConverterDialog::Mode::FilenameToTag << TagConverterDialog::Mode::TagToFilename << TagConverterDialog::Mode::TagToTag;
  for (const TagConverterDialog::Mode mode : modes) {
    TagConverterDialog converter(mode, model, QList<int>() << 0);
    converter.show();
    QCoreApplication::processEvents();
    const QList<QLabel*> labels = converter.findChildren<QLabel*>();
    for (const QLabel *label : labels) {
      const int height = label->wordWrap() ? label->heightForWidth(label->width()) : label->sizeHint().height();
      EXPECT_GE(label->height(), height) << qPrintable(label->text());
    }
  }

}

TEST_F(TagTableEditorTest, TagToTagKeepsOtherFields) {

  const QString file = CopyResource(u":/audio/strawberry.ogg"_s, u"song.ogg"_s);
  Song song = ReadSong(file);
  song.set_title(u"Title"_s);
  song.set_album(u"Album"_s);
  song.set_year(1998);
  ASSERT_TRUE(tagger_client_->WriteFileBlocking(file, song).success());

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  TagTableModel *model = Model(&editor);

  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"comment"_s, u"%album% (%year%)"_s}, u"test"_s);
  // Tag - Tag uses the format of the converter.
  const std::optional<QString> album = TagConverterDialog::FormatValue(model, 0, u"album"_s);
  ASSERT_TRUE(album.has_value());
  EXPECT_EQ(album.value(), u"Album"_s);
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"track"_s, u"7"_s}, u"track"_s);
  EXPECT_EQ(TagConverterDialog::FormatValue(model, 0, u"track2"_s).value_or(u"x"_s), u"07"_s);
  EXPECT_EQ(TagConverterDialog::FormatValue(model, 0, u"track3"_s).value_or(u"x"_s), u"007"_s);
  EXPECT_EQ(TagConverterDialog::FormatValue(model, 0, u"track4"_s).value_or(u"x"_s), u"0007"_s);
  EXPECT_FALSE(TagConverterDialog::FormatValue(model, 0, u"track5"_s).has_value());

  SaveAndWait(&editor);

  const Song saved = ReadSong(file);
  EXPECT_EQ(saved.comment(), u"%album% (%year%)"_s);
  EXPECT_EQ(saved.title(), u"Title"_s);
  EXPECT_EQ(saved.album(), u"Album"_s);
  EXPECT_EQ(saved.year(), 1998);
  EXPECT_EQ(saved.track(), 7);

}

// Fields with several values are shown with the separator \\ and are exported like this, saving keeps them as separate values in the file.
TEST_F(TagTableEditorTest, SeveralValuesOfAField) {

  const QList<QPair<QString, QString>> files = QList<QPair<QString, QString>>()
    << qMakePair(u":/audio/strawberry.flac"_s, u"PERFORMER"_s)
    << qMakePair(u":/audio/strawberry.opus"_s, u"PERFORMER"_s)
    << qMakePair(u":/audio/strawberry.wv"_s, u"PERFORMER"_s)
    << qMakePair(u":/audio/strawberry.mp3"_s, u"ORIGINALARTIST"_s)
    << qMakePair(u":/audio/strawberry.m4a"_s, QString());

  for (const QPair<QString, QString> &file_resource : files) {
    const QString resource = file_resource.first;
    const QString performer_key = file_resource.second;
    SCOPED_TRACE(resource.toStdString());
    const QString file = CopyResource(resource, u"several_"_s + QFileInfo(resource).fileName());

    QMap<QString, QStringList> properties;
    ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(file, &properties).success());
    properties.insert(u"TITLE"_s, QStringList() << u"Title"_s);
    properties.insert(u"ARTIST"_s, QStringList() << u"A1"_s << u"A2"_s);
    properties.insert(u"GENRE"_s, QStringList() << u"Rock"_s << u"Pop"_s);
    properties.insert(u"COMPOSER"_s, QStringList() << u"C1"_s << u"C2"_s);
    if (!performer_key.isEmpty()) properties.insert(performer_key, QStringList() << u"P1"_s << u"P2"_s);
    ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(file, properties).success());

    TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
    TagTableModel *model = Model(&editor);
    ASSERT_EQ(model->rowCount(), 1);
    EXPECT_EQ(model->Value(0, u"artist"_s), u"A1\\\\A2"_s);
    EXPECT_EQ(model->Value(0, u"genre"_s), u"Rock\\\\Pop"_s);
    EXPECT_EQ(model->Value(0, u"composer"_s), u"C1\\\\C2"_s);
    if (!performer_key.isEmpty()) {
      EXPECT_EQ(model->Value(0, u"performer"_s), u"P1\\\\P2"_s);
    }
    EXPECT_FALSE(model->HasChanges());

    // The export has the values with the separator too, it's not a special character in CSV.
    const QList<int> columns = QList<int>() << TagTableModel::Column_Title << TagTableModel::Column_Artist << TagTableModel::Column_Genre;
    EXPECT_EQ(TagExport::ToCsv(model, QList<int>() << 0, columns, u';').section(u"\r\n"_s, 1, 1), u"Title;A1\\\\A2;Rock\\\\Pop"_s);
    EXPECT_TRUE(TagExport::ToHtml(model, QList<int>() << 0, columns, u"Export"_s).contains(u"<td>A1\\\\A2</td><td>Rock\\\\Pop</td>"_s));

    // Saving another field keeps the values.
    model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"New title"_s}, u"test"_s);
    SaveAndWait(&editor);
    ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(file, &properties).success());
    EXPECT_EQ(properties.value(u"TITLE"_s), QStringList() << u"New title"_s);
    EXPECT_EQ(properties.value(u"ARTIST"_s), QStringList() << u"A1"_s << u"A2"_s);
    EXPECT_EQ(properties.value(u"GENRE"_s), QStringList() << u"Rock"_s << u"Pop"_s);
    EXPECT_EQ(properties.value(u"COMPOSER"_s), QStringList() << u"C1"_s << u"C2"_s);
    if (!performer_key.isEmpty()) {
      EXPECT_EQ(properties.value(performer_key), QStringList() << u"P1"_s << u"P2"_s);
    }
    EXPECT_EQ(model->Value(0, u"genre"_s), u"Rock\\\\Pop"_s);

    // A value with the separator is written as several values, a value without it as one value.
    SongList saved_songs;
    QObject::connect(&editor, &TagTableEditor::SongsSaved, &editor, [&saved_songs](const QList<QUrl>&, const SongList &songs) { saved_songs = songs; });
    model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"genre"_s, u"Jazz\\\\Blues\\\\Soul"_s} << TagTableModel::Change{0, u"artist"_s, u"Solo"_s}, u"test"_s);
    SaveAndWait(&editor);
    ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(file, &properties).success());
    EXPECT_EQ(properties.value(u"GENRE"_s), QStringList() << u"Jazz"_s << u"Blues"_s << u"Soul"_s);
    EXPECT_EQ(properties.value(u"ARTIST"_s), QStringList() << u"Solo"_s);
    EXPECT_EQ(properties.value(u"COMPOSER"_s), QStringList() << u"C1"_s << u"C2"_s);
    EXPECT_EQ(model->Value(0, u"genre"_s), u"Jazz\\\\Blues\\\\Soul"_s);
    EXPECT_EQ(model->Value(0, u"artist"_s), u"Solo"_s);
    EXPECT_FALSE(model->HasChanges());

    // The collection gets the song as the tagger reads it, without the separator.
    ASSERT_EQ(saved_songs.count(), 1);
    EXPECT_FALSE(saved_songs.first().genre().contains(u"\\\\"_s));
    EXPECT_FALSE(saved_songs.first().composer().contains(u"\\\\"_s));
  }

}

// A text with the separator which is one value in the file stays one value when it's not changed.
TEST_F(TagTableEditorTest, UnchangedValueWithSeparatorStaysOneValue) {

  const QString file = CopyResource(u":/audio/strawberry.flac"_s, u"separator.flac"_s);
  QMap<QString, QStringList> properties;
  ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(file, &properties).success());
  properties.insert(u"ARTIST"_s, QStringList() << u"X\\\\Y"_s);
  ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(file, properties).success());

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  TagTableModel *model = Model(&editor);
  EXPECT_EQ(model->Value(0, u"artist"_s), u"X\\\\Y"_s);
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"New title"_s}, u"test"_s);
  SaveAndWait(&editor);

  ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(file, &properties).success());
  EXPECT_EQ(properties.value(u"ARTIST"_s), QStringList() << u"X\\\\Y"_s);
  EXPECT_EQ(properties.value(u"TITLE"_s), QStringList() << u"New title"_s);

}

// The cover in the tag table can be changed: an image dropped on it is embedded in the selected files, and the embedded cover can be removed.
using Check = TagTableFilterModel::Check;

TEST(TagTableModelTest, BpmTextAndParsing) {

  EXPECT_EQ(TagTableModel::BpmText(128.0), u"128"_s);
  EXPECT_EQ(TagTableModel::BpmText(static_cast<double>(127.96F)), u"127.96"_s);
  EXPECT_EQ(TagTableModel::BpmText(120.5), u"120.5"_s);
  EXPECT_EQ(TagTableModel::BpmText(100.0), u"100"_s);
  EXPECT_EQ(TagTableModel::BpmText(-1.0), QString());
  EXPECT_EQ(TagTableModel::BpmText(0.0), QString());
  EXPECT_DOUBLE_EQ(TagTableModel::ParseBpm(u" 127,5 "_s), 127.5);
  EXPECT_DOUBLE_EQ(TagTableModel::ParseBpm(u"999"_s), 999.0);
  const QStringList invalid_texts = QStringList() << QString() << u"abc"_s << u"0"_s << u"-5"_s << u"1000"_s << u"nan"_s << u"inf"_s;
  for (const QString &text : invalid_texts) {
    EXPECT_DOUBLE_EQ(TagTableModel::ParseBpm(text), -1.0) << text.toStdString();
  }

}

// The BPM are written and removed for all file types, and the other tags are kept.
TEST_F(TagTableEditorTest, BpmIsSaved) {

  const QStringList suffixes = QStringList() << u"mp3"_s << u"flac"_s << u"ogg"_s << u"opus"_s << u"m4a"_s << u"wav"_s << u"aif"_s << u"wv"_s << u"asf"_s;
  SongList songs;
  for (const QString &suffix : suffixes) {
    songs << ReadSong(CopyResource(u":/audio/strawberry."_s + suffix, u"song."_s + suffix));
  }

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  TagTableModel *model = Model(&editor);
  ASSERT_EQ(model->rowCount(), suffixes.count());

  const auto set_all = [model, &suffixes](const QString &field, const QString &value) {
    QList<TagTableModel::Change> changes;
    for (int row = 0; row < suffixes.count(); ++row) changes << TagTableModel::Change{row, field, value};
    model->ApplyChanges(changes, u"test"_s);
  };
  const auto check_all = [this, model, &suffixes](const QString &bpm) {
    for (int row = 0; row < suffixes.count(); ++row) {
      const std::string suffix = suffixes.at(row).toStdString();
      EXPECT_FALSE(model->IsModified(row)) << suffix;
      EXPECT_EQ(model->Value(row, u"bpm"_s), bpm) << suffix;
      EXPECT_EQ(model->Value(row, u"artist"_s), u"Artist"_s) << suffix;
      QMap<QString, QStringList> properties;
      Song song;
      tagger_client_->ReadFileBlocking(dir_.filePath(u"song."_s + suffixes.at(row)), song, &properties);
      EXPECT_EQ(properties.value(u"BPM"_s).join(u'|'), bpm) << suffix;
    }
  };

  set_all(u"artist"_s, u"Artist"_s);
  set_all(u"bpm"_s, u"128"_s);
  SaveAndWait(&editor);
  check_all(u"128"_s);

  // Saving another field keeps the BPM.
  set_all(u"title"_s, u"Title"_s);
  SaveAndWait(&editor);
  check_all(u"128"_s);

  set_all(u"bpm"_s, QString());
  SaveAndWait(&editor);
  check_all(QString());

}

// The state of the table which was saved before the table had the BPM has fewer columns.
TEST_F(TagTableEditorTest, ColumnsFromOlderSettings) {

  for (const bool moved : { false, true }) {
    {
      QTableView old_table;
      QStandardItemModel old_model(1, TagTableModel::Column_Bpm);
      old_table.setModel(&old_model);
      QHeaderView *header = old_table.horizontalHeader();
      header->setSectionsMovable(true);
      header->resizeSection(TagTableModel::Column_Title, 234);
      old_table.setColumnHidden(TagTableModel::Column_Comment, true);
      if (moved) header->moveSection(TagTableModel::Column_Album, 0);
      Settings s;
      s.beginGroup(u"TagTableEditor"_s);
      s.remove(QString());
      s.setValue("table_state", header->saveState());
      s.endGroup();
    }

    // The second time the columns are restored from the state which the first editor saved.
    for (int i = 0; i < 2; ++i) {
      TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
      const QTableView *table = editor.findChild<QTableView*>();
      const QHeaderView *header = table->horizontalHeader();
      EXPECT_EQ(header->count(), TagTableModel::ColumnCount);
      EXPECT_FALSE(table->isColumnHidden(TagTableModel::Column_Bpm));
      EXPECT_GT(table->columnWidth(TagTableModel::Column_Bpm), 10);
      EXPECT_EQ(header->visualIndex(TagTableModel::Column_Bpm), header->visualIndex(TagTableModel::Column_Genre) + 1);
      EXPECT_TRUE(table->isColumnHidden(TagTableModel::Column_Comment));
      EXPECT_FALSE(table->isColumnHidden(TagTableModel::Column_Path));
      EXPECT_EQ(table->columnWidth(TagTableModel::Column_Title), 234);
      EXPECT_EQ(header->visualIndex(TagTableModel::Column_Album), moved ? 0 : static_cast<int>(TagTableModel::Column_Album));
      editor.close();
    }
  }

  Settings s;
  s.beginGroup(u"TagTableEditor"_s);
  s.remove(QString());
  s.endGroup();

}

// The state which was saved before the table had the additional fields is used, their columns are hidden at first.
TEST_F(TagTableEditorTest, AdditionalColumnsFromOlderSettings) {

  const auto clear = []() {
    Settings s;
    s.beginGroup(u"TagTableEditor"_s);
    s.remove(QString());
  };
  const QStringList fields = TagTableModel::AdditionalFields();
  for (const bool old_state : { false, true }) {
    clear();
    if (old_state) {
      QTableView old_table;
      QStandardItemModel old_model(1, TagTableModel::Column_TitleSort);
      old_table.setModel(&old_model);
      QHeaderView *header = old_table.horizontalHeader();
      header->setSectionsMovable(true);
      header->resizeSection(TagTableModel::Column_Title, 234);
      header->moveSection(TagTableModel::Column_Bpm, 0);
      old_table.setColumnHidden(TagTableModel::Column_Comment, true);
      Settings s;
      s.beginGroup(u"TagTableEditor"_s);
      s.setValue("columns_state", header->saveState());
    }
    for (int i = 0; i < 2; ++i) {
      TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
      QTableView *table = editor.findChild<QTableView*>();
      const QHeaderView *header = table->horizontalHeader();
      ASSERT_EQ(header->count(), TagTableModel::ColumnCount);
      for (const QString &field : fields) {
        const int column = TagTableModel::ColumnForField(field);
        // The rating is shown by the first editor and stays shown.
        EXPECT_EQ(i == 0 || field != "rating"_L1, table->isColumnHidden(column)) << field.toStdString();
        EXPECT_GE(column, static_cast<int>(TagTableModel::Column_TitleSort));
      }
      EXPECT_EQ(old_state, table->isColumnHidden(TagTableModel::Column_Comment));
      EXPECT_EQ(old_state ? 0 : header->visualIndex(TagTableModel::Column_Genre) + 1, header->visualIndex(TagTableModel::Column_Bpm));
      if (old_state) {
        EXPECT_EQ(234, table->columnWidth(TagTableModel::Column_Title));
      }
      table->setColumnHidden(TagTableModel::Column_Rating, false);
      EXPECT_GT(table->columnWidth(TagTableModel::Column_Rating), 10);
      editor.close();
    }
  }
  clear();

}

TEST(TagTableFilterModelTest, Checks) {

  Song complete;
  complete.set_url(QUrl::fromLocalFile(u"/music/01 Sexy Boy.mp3"_s));
  complete.set_title(u"Sexy Boy"_s);
  complete.set_artist(u"Air"_s);
  complete.set_album(u"Moon Safari"_s);
  complete.set_track(1);
  complete.set_year(1998);
  complete.set_genre(u"Electronic"_s);
  complete.set_art_embedded(true);

  Song blank;
  blank.set_url(QUrl::fromLocalFile(u"/music/some_file.mp3"_s));
  blank.set_artist(u"  "_s);

  Song underscores(complete);
  underscores.set_url(QUrl::fromLocalFile(u"/music/Kelly_Watch.mp3"_s));
  underscores.set_title(u"Kelly_Watch"_s);

  Song with_extension(complete);
  with_extension.set_url(QUrl::fromLocalFile(u"/music/Talisman.mp3"_s));
  with_extension.set_title(u"Talisman.mp3"_s);

  Song artist_underscore(complete);
  artist_underscore.set_artist(u"Air_France"_s);

  TagTableModel model;
  model.SetSongs(SongList() << complete << blank << underscores << with_extension << artist_underscore);

  const auto found = [&model](const int row) {
    QList<Check> checks;
    for (const Check check : TagTableFilterModel::Checks()) {
      if (TagTableFilterModel::Matches(&model, row, check)) checks << check;
    }
    return checks;
  };

  EXPECT_EQ(found(0), QList<Check>());
  EXPECT_EQ(found(1), QList<Check>() << Check::NoTitle << Check::NoArtist << Check::NoAlbum << Check::NoTrack << Check::NoYear << Check::NoGenre << Check::NoCover << Check::UnderscoresInFilename);
  EXPECT_EQ(found(2), QList<Check>() << Check::TitleIsFilename << Check::UnderscoresInTags << Check::UnderscoresInFilename);
  EXPECT_EQ(found(3), QList<Check>() << Check::TitleIsFilename);
  EXPECT_EQ(found(4), QList<Check>() << Check::UnderscoresInTags);

  // The case doesn't matter when the title is compared with the file name.
  Song different_case(complete);
  different_case.set_url(QUrl::fromLocalFile(u"/music/ÄRZTE live.MP3"_s));
  different_case.set_title(u"Ärzte Live"_s);
  Song different_case_with_extension(different_case);
  different_case_with_extension.set_title(u"ärzte live.mp3"_s);
  TagTableModel case_model;
  case_model.SetSongs(SongList() << different_case << different_case_with_extension);
  EXPECT_TRUE(TagTableFilterModel::Matches(&case_model, 0, Check::TitleIsFilename));
  EXPECT_TRUE(TagTableFilterModel::Matches(&case_model, 1, Check::TitleIsFilename));

  // The edited values are checked, also before they are saved.
  model.ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"genre"_s, QString()} << TagTableModel::Change{2, u"filename"_s, u"Kelly"_s}, u"test"_s);
  EXPECT_EQ(found(0), QList<Check>() << Check::NoGenre);
  EXPECT_EQ(found(2), QList<Check>() << Check::UnderscoresInTags);

}

TEST_F(TagTableEditorTest, ChecksLimitTheTable) {

  SongList songs;
  for (int i = 0; i < 4; ++i) {
    songs << ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, u"%1.mp3"_s.arg(i)));
  }
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  TagTableModel *model = Model(&editor);
  TagTableFilterModel *proxy = TagTableEditorTestAccess::Proxy(editor);
  QTableView *table = editor.findChild<QTableView*>();

  // The files 1 and 3 have no genre, the other ones have one.
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"genre"_s, u"Pop"_s} << TagTableModel::Change{1, u"genre"_s, QString()} << TagTableModel::Change{2, u"genre"_s, u"Pop"_s} << TagTableModel::Change{3, u"genre"_s, QString()}, u"genre"_s);
  SaveAndWait(&editor);
  ASSERT_FALSE(model->HasChanges());

  // The selected file 0 is hidden, so nothing is selected, and the actions use only the shown files.
  EXPECT_TRUE(TagTableEditorTestAccess::ToggleCheck(editor, Check::NoGenre).endsWith(u"(2)"_s));
  EXPECT_EQ(proxy->rowCount(), 2);
  EXPECT_FALSE(table->selectionModel()->hasSelection());
  EXPECT_EQ(TagTableEditorTestAccess::SelectedOrAllRows(editor), QList<int>() << 1 << 3);

  // Select all only selects the shown files, also when the table is sorted.
  table->sortByColumn(TagTableModel::Column_Filename, Qt::DescendingOrder);
  table->selectAll();
  EXPECT_EQ(TagTableEditorTestAccess::SelectedOrAllRows(editor), QList<int>() << 1 << 3);

  // A corrected file stays in the table, also after saving, until the files are checked again.
  ASSERT_TRUE(proxy->setData(proxy->mapFromSource(model->index(1, TagTableModel::Column_Genre)), u"Rock"_s));
  EXPECT_EQ(proxy->rowCount(), 2);
  EXPECT_EQ(proxy->MatchCount(Check::NoGenre), 1);
  SaveAndWait(&editor);
  EXPECT_EQ(proxy->rowCount(), 2);
  EXPECT_EQ(ReadSong(dir_.filePath(u"1.mp3"_s)).genre(), u"Rock"_s);
  EXPECT_EQ(ReadSong(dir_.filePath(u"0.mp3"_s)).genre(), u"Pop"_s);
  TagTableEditorTestAccess::ApplyChecks(editor);
  EXPECT_EQ(proxy->rowCount(), 1);
  EXPECT_EQ(TagTableEditorTestAccess::SelectedOrAllRows(editor), QList<int>() << 3);

  // Changes of hidden files are kept and saved too.
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"Hidden"_s}, u"title"_s);
  ASSERT_FALSE(proxy->IsRowShown(0));
  SaveAndWait(&editor);
  EXPECT_FALSE(model->HasChanges());
  EXPECT_EQ(ReadSong(dir_.filePath(u"0.mp3"_s)).title(), u"Hidden"_s);

  // Several checks show the files found by any of them.
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{2, u"artist"_s, u"A_B"_s}, u"artist"_s);
  TagTableEditorTestAccess::ToggleCheck(editor, Check::UnderscoresInTags);
  EXPECT_TRUE(proxy->IsRowShown(2));
  EXPECT_TRUE(proxy->IsRowShown(3));
  EXPECT_EQ(proxy->rowCount(), 2);

  // Showing all files keeps the selection.
  TagTableEditorTestAccess::ShowAllFiles(editor);
  EXPECT_EQ(proxy->rowCount(), 4);
  EXPECT_EQ(TagTableEditorTestAccess::SelectedOrAllRows(editor), QList<int>() << 3);

  // Other files are opened without the checks.
  TagTableEditorTestAccess::ToggleCheck(editor, Check::NoGenre);
  model->undo_stack()->undo();
  ASSERT_FALSE(model->HasChanges());
  ASSERT_TRUE(editor.SetSongs(SongList() << songs.first()));
  EXPECT_FALSE(proxy->is_filtered());
  EXPECT_EQ(proxy->rowCount(), 1);

}

TEST_F(TagTableEditorTest, CheckManyFiles) {

  // Every second file is found, which is the slowest case for the table.
  SongList songs;
  for (int i = 0; i < 2000; ++i) {
    Song song;
    song.set_url(QUrl::fromLocalFile(u"/music/%1.mp3"_s.arg(i)));
    if (i % 2 == 0) song.set_genre(u"Pop"_s);
    songs << song;
  }
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  Model(&editor)->SetSongs(songs);
  TagTableFilterModel *proxy = TagTableEditorTestAccess::Proxy(editor);
  editor.findChild<QTableView*>()->selectAll();

  TagTableEditorTestAccess::ToggleCheck(editor, Check::NoGenre);
  EXPECT_EQ(proxy->rowCount(), 1000);
  EXPECT_EQ(TagTableEditorTestAccess::SelectedOrAllRows(editor).count(), 1000);
  TagTableEditorTestAccess::ShowAllFiles(editor);
  EXPECT_EQ(proxy->rowCount(), 2000);

}

TEST_F(TagTableEditorTest, CoverCanBeDroppedAndRemoved) {

  const QString file = CopyResource(u":/audio/strawberry.ogg"_s, u"song.ogg"_s);

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  QTableView *table = editor.findChild<QTableView*>();
  ASSERT_NE(nullptr, table);
  table->selectRow(0);

  QLabel *label_cover = editor.findChild<QLabel*>(u"label_cover"_s);
  ASSERT_NE(nullptr, label_cover);
  ASSERT_TRUE(label_cover->acceptDrops());

  // An image without its data, like one dropped from a browser.
  QImage dropped_cover(37, 23, QImage::Format_RGB32);
  dropped_cover.fill(Qt::red);
  QMimeData mime_data;
  mime_data.setImageData(dropped_cover);
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
  QDragEnterEvent drag_enter_event(QPointF(1, 1), Qt::CopyAction, &mime_data, Qt::LeftButton, Qt::NoModifier);
#else
  QDragEnterEvent drag_enter_event(QPoint(1, 1), Qt::CopyAction, &mime_data, Qt::LeftButton, Qt::NoModifier);
#endif
  QCoreApplication::sendEvent(label_cover, &drag_enter_event);
  ASSERT_TRUE(drag_enter_event.isAccepted());
  QDropEvent drop_event(QPointF(1, 1), Qt::CopyAction, &mime_data, Qt::LeftButton, Qt::NoModifier);
  QCoreApplication::sendEvent(label_cover, &drop_event);

  // Not written before saving.
  QImage saved_cover;
  tagger_client_->LoadCoverImageBlocking(file, saved_cover);
  EXPECT_TRUE(saved_cover.isNull());
  EXPECT_TRUE(Model(&editor)->IsFieldModified(0, u"cover_change"_s));
  EXPECT_TRUE(Model(&editor)->entry(0).current.art_embedded());
  SaveAndWait(&editor);

  ASSERT_TRUE(tagger_client_->LoadCoverImageBlocking(file, saved_cover).success());
  ASSERT_FALSE(saved_cover.isNull());
  EXPECT_EQ(dropped_cover.size(), saved_cover.size());
  EXPECT_TRUE(Model(&editor)->entry(0).current.art_embedded());

  ASSERT_TRUE(QMetaObject::invokeMethod(&editor, "RemoveCover"));
  EXPECT_TRUE(ReadSong(file).art_embedded());
  EXPECT_FALSE(Model(&editor)->entry(0).current.art_embedded());
  SaveAndWait(&editor);

  QImage removed_cover;
  tagger_client_->LoadCoverImageBlocking(file, removed_cover);
  EXPECT_TRUE(removed_cover.isNull());
  EXPECT_FALSE(Model(&editor)->entry(0).current.art_embedded());

}

// Returns the PNG data of an image of the color.
QByteArray PngData(const QColor &color) {
  QImage image(17, 11, QImage::Format_RGB32);
  image.fill(color);
  QByteArray data;
  QBuffer buffer(&data);
  buffer.open(QIODevice::WriteOnly);
  image.save(&buffer, "PNG");
  return data;
}

// An existing cover file in the album folder is only replaced after asking.
TEST_F(TagTableEditorTest, CoverFileIsOnlyReplacedAfterAsking) {

  const QString file = CopyResource(u":/audio/strawberry.ogg"_s, u"song.ogg"_s);

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));

  // The answer is given from a timer in the event loop of the question, the questions are counted.
  QMessageBox::StandardButton answer = QMessageBox::No;
  int questions = 0;
  QTimer timer;
  timer.setInterval(10);
  QObject::connect(&timer, &QTimer::timeout, &timer, [&answer, &questions]() {
    QMessageBox *message_box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    if (message_box && message_box->button(answer)) {
      ++questions;
      message_box->button(answer)->click();
    }
  });
  timer.start();

  // The first cover file is written without asking.
  WriteCover(&editor, QList<int>() << 0, PngData(Qt::red), u"image/png"_s, false, true);
  EXPECT_EQ(0, questions);
  const QStringList cover_files = QDir(dir_.path()).entryList(QStringList() << u"cover.*"_s, QDir::Files);
  ASSERT_EQ(1, cover_files.count());
  const QString cover_file = dir_.filePath(cover_files.first());
  QFile file_first(cover_file);
  ASSERT_TRUE(file_first.open(QIODevice::ReadOnly));
  const QByteArray first_data = file_first.readAll();
  file_first.close();
  ASSERT_FALSE(first_data.isEmpty());

  // The same cover again doesn't ask.
  WriteCover(&editor, QList<int>() << 0, PngData(Qt::red), u"image/png"_s, false, true);
  EXPECT_EQ(0, questions);

  // Another cover asks, and keeps the file when the answer is no.
  WriteCover(&editor, QList<int>() << 0, PngData(Qt::blue), u"image/png"_s, false, true);
  EXPECT_EQ(1, questions);
  QFile file_kept(cover_file);
  ASSERT_TRUE(file_kept.open(QIODevice::ReadOnly));
  EXPECT_EQ(first_data, file_kept.readAll());
  file_kept.close();

  // And replaces it when the answer is yes.
  answer = QMessageBox::Yes;
  WriteCover(&editor, QList<int>() << 0, PngData(Qt::blue), u"image/png"_s, false, true);
  EXPECT_EQ(2, questions);
  timer.stop();
  QFile file_replaced(cover_file);
  ASSERT_TRUE(file_replaced.open(QIODevice::ReadOnly));
  const QByteArray replaced_data = file_replaced.readAll();
  EXPECT_FALSE(replaced_data.isEmpty());
  EXPECT_NE(first_data, replaced_data);

}

// Returns mime data with the local file, like a file dropped from the file manager or copied in it.
QMimeData *MimeDataWithFile(const QString &filename) {
  QMimeData *mime_data = new QMimeData();
  mime_data->setUrls(QList<QUrl>() << QUrl::fromLocalFile(filename));
  return mime_data;
}

// Returns whether the mime data has a cover and the cover data of it, from another thread with a timeout, so the test fails instead of hanging when the file blocks.
// When it blocks, the unblock function is called so the thread can end.
template <typename Unblock>
void CheckNoCover(const QString &filename, Unblock unblock) {

  std::future<std::pair<bool, QByteArray>> future = std::async(std::launch::async, [filename]() {
    std::unique_ptr<QMimeData> mime_data(MimeDataWithFile(filename));
    QString mimetype;
    const bool has_cover = TagTableEditor::MimeDataHasCover(mime_data.get());
    return std::make_pair(has_cover, TagTableEditor::CoverDataFromMimeData(mime_data.get(), &mimetype));
  });
  if (future.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
    ADD_FAILURE() << "Reading " << filename.toStdString() << " as cover blocked.";
    unblock();
  }
  const std::pair<bool, QByteArray> result = future.get();
  EXPECT_FALSE(result.first) << filename.toStdString();
  EXPECT_TRUE(result.second.isEmpty()) << filename.toStdString();

}

// Regression test: a dropped or copied file was read completely, also a named pipe which blocked and /dev/zero which never ends, already when right-clicking the cover, since the context menu checks the clipboard.
TEST_F(TagTableEditorTest, CoverFromMimeDataOnlyReadsRegularFilesUpToTheLimit) {

  // An image file is used as cover.
  const QString image_filename = dir_.filePath(u"cover.png"_s);
  {
    QImage image(16, 16, QImage::Format_RGB32);
    image.fill(Qt::blue);
    ASSERT_TRUE(image.save(image_filename, "PNG"));
  }
  {
    std::unique_ptr<QMimeData> mime_data(MimeDataWithFile(image_filename));
    EXPECT_TRUE(TagTableEditor::MimeDataHasCover(mime_data.get()));
    QString mimetype;
    const QByteArray image_data = TagTableEditor::CoverDataFromMimeData(mime_data.get(), &mimetype);
    EXPECT_FALSE(image_data.isEmpty());
    EXPECT_EQ(u"image/png"_s, mimetype);
  }

  // A file which is not an image is not a cover.
  const QString text_filename = dir_.filePath(u"text.png"_s);
  {
    QFile file(text_filename);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("Not an image");
  }
  CheckNoCover(text_filename, []() {});

  // A file larger than the limit is not read, the file is sparse, so it doesn't use the disk space.
  const QString large_filename = dir_.filePath(u"large.png"_s);
  {
    QFile file(large_filename);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_TRUE(file.resize(TagTableEditor::kMaxCoverFileSize + 1));
  }
  CheckNoCover(large_filename, []() {});

  // A directory is not a cover.
  CheckNoCover(dir_.path(), []() {});

#ifdef Q_OS_UNIX
  // A device like /dev/zero never ends.
  if (QFileInfo::exists(u"/dev/zero"_s)) {
    CheckNoCover(u"/dev/zero"_s, []() {});
  }

  // Opening a named pipe for reading blocks until it's opened for writing.
  const QString fifo_filename = dir_.filePath(u"fifo.png"_s);
  if (mkfifo(QFile::encodeName(fifo_filename).constData(), 0600) != 0) {
    GTEST_SKIP() << "Could not create a named pipe.";
  }
  CheckNoCover(fifo_filename, [&fifo_filename]() {
    // Opening the pipe for writing and closing it again ends the blocked read, the reader gets the end of the file.
    // Each check of the file opens it once, so it's opened a few times.
    for (int i = 0; i < 3; ++i) {
      const int fd = open(QFile::encodeName(fifo_filename).constData(), O_WRONLY | O_NONBLOCK);
      if (fd >= 0) close(fd);
      QThread::msleep(100);
    }
  });
#endif

}

#ifdef HAVE_JXL
// Only the MP4 files get the animated cover as file, the other files keep the animation when it's embedded.
TEST_F(TagTableEditorTest, AnimatedCoverAsksBeforeEmbeddingInMP4) {

  const QString m4a_file = CopyResource(u":/audio/strawberry.m4a"_s, u"song.m4a"_s);
  const QString mp3_file = CopyResource(u":/audio/strawberry.mp3"_s, u"song.mp3"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(m4a_file) << ReadSong(mp3_file)));
  const QByteArray m4a_data = ReadCoverFile(m4a_file);
  const QByteArray mp3_data = ReadCoverFile(mp3_file);
  const AlbumCoverImageResult cover = AnimatedJxlCover();
  const QString cover_file = dir_.filePath(u"cover.jxl"_s);
  const QList<int> rows = QList<int>() << 0 << 1;

  {
    AnimatedCoverAnswer answer(QMessageBox::RejectRole);
    WriteCover(&editor, rows, cover.image_data, cover.mime_type, true, false);
    EXPECT_EQ(1, answer.shown());
    EXPECT_EQ(m4a_data, ReadCoverFile(m4a_file));
    EXPECT_EQ(mp3_data, ReadCoverFile(mp3_file));
    EXPECT_FALSE(QFile::exists(cover_file));
  }
  {
    AnimatedCoverAnswer answer(QMessageBox::ActionRole);
    WriteCover(&editor, rows, cover.image_data, cover.mime_type, true, false);
    EXPECT_EQ(1, answer.shown());
    EXPECT_EQ(m4a_data, ReadCoverFile(m4a_file));
    EXPECT_EQ(cover.image_data, ReadCoverFile(cover_file));
    QByteArray embedded_data;
    ASSERT_TRUE(tagger_client_->LoadCoverDataBlocking(mp3_file, embedded_data).success());
    EXPECT_EQ(cover.image_data, embedded_data);
  }
  {
    AnimatedCoverAnswer answer(QMessageBox::AcceptRole);
    WriteCover(&editor, rows, cover.image_data, cover.mime_type, true, false);
    EXPECT_EQ(1, answer.shown());
    QByteArray embedded_data;
    ASSERT_TRUE(tagger_client_->LoadCoverDataBlocking(m4a_file, embedded_data).success());
    EXPECT_TRUE(embedded_data.startsWith("\xff\xd8"));
  }

}
#endif  // HAVE_JXL

TEST_F(TagTableEditorTest, CloseWithoutChangesDoesNotAsk) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();

  // A value typed in the field panel and changed back is not a change.
  QComboBox *combo_title = TagTableEditorTestAccess::FieldCombo(editor, u"title"_s);
  const QString title = combo_title->currentText();
  combo_title->setEditText(u"Typed"_s);
  combo_title->setEditText(title);

  MessageBoxAnswer answer(QMessageBox::Cancel);
  CloseAndWait(&editor);
  EXPECT_EQ(answer.questions(), 0);
  EXPECT_FALSE(editor.isVisible());

}

TEST_F(TagTableEditorTest, CloseCancelKeepsTheChanges) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString old_title = ReadSong(file).title();
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  TagTableModel *model = Model(&editor);
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"New title"_s}, u"test"_s);

  MessageBoxAnswer answer(QMessageBox::Cancel);
  CloseAndWait(&editor);
  EXPECT_EQ(answer.questions(), 1);
  EXPECT_TRUE(editor.isVisible());
  EXPECT_EQ(model->Value(0, u"title"_s), u"New title"_s);
  EXPECT_TRUE(model->HasChanges());
  EXPECT_EQ(ReadSong(file).title(), old_title);

}

TEST_F(TagTableEditorTest, CloseDiscardDoesNotWriteTheFile) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString old_title = ReadSong(file).title();
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  TagTableModel *model = Model(&editor);
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"New title"_s}, u"test"_s);

  // Also a value which is only typed in the field panel is gone when the window is opened again.
  TagTableEditorTestAccess::FieldCombo(editor, u"artist"_s)->setEditText(u"Typed artist"_s);

  MessageBoxAnswer answer(QMessageBox::Discard);
  CloseAndWait(&editor);
  EXPECT_EQ(answer.questions(), 1);
  EXPECT_FALSE(editor.isVisible());
  EXPECT_EQ(ReadSong(file).title(), old_title);
  EXPECT_NE(ReadSong(file).artist(), u"Typed artist"_s);
  EXPECT_EQ(TagTableEditorTestAccess::FieldCombo(editor, u"artist"_s)->currentText(), QString());

}

TEST_F(TagTableEditorTest, CloseSaveWritesTheFileAndCloses) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString old_title = ReadSong(file).title();
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  TagTableModel *model = Model(&editor);
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"New title"_s}, u"test"_s);

  MessageBoxAnswer answer(QMessageBox::Save);
  CloseAndWait(&editor);
  EXPECT_EQ(answer.questions(), 1);
  EXPECT_EQ(answer.warnings(), 0);
  EXPECT_FALSE(editor.isVisible());
  EXPECT_NE(ReadSong(file).title(), old_title);
  EXPECT_EQ(ReadSong(file).title(), u"New title"_s);

  // The window is used again for other files.
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  EXPECT_TRUE(editor.isEnabled());
  EXPECT_EQ(model->rowCount(), 1);

}

// A rename without changed tags is finished before Save() returns.
TEST_F(TagTableEditorTest, CloseSaveOnlyRenames) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  TagTableModel *model = Model(&editor);
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"filename"_s, u"b"_s}, u"test"_s);

  MessageBoxAnswer answer(QMessageBox::Save);
  CloseAndWait(&editor);
  EXPECT_EQ(answer.questions(), 1);
  EXPECT_FALSE(editor.isVisible());
  EXPECT_FALSE(QFile::exists(file));
  EXPECT_TRUE(QFile::exists(dir_.filePath(u"b.mp3"_s)));

}

#ifndef Q_OS_WIN
// Regression test: the file was copied to where a link to a file which doesn't exist points to, and removed.
TEST_F(TagTableEditorTest, RenameDoesNotFollowALink) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  ASSERT_TRUE(QDir(dir_.path()).mkpath(u"other"_s));
  const QString target = dir_.filePath(u"other/target.mp3"_s);
  const QString link = dir_.filePath(u"b.mp3"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));

  // The link is there before saving.
  ASSERT_TRUE(QFile::link(target, link));
  Change(&editor, 0, u"filename"_s, u"b"_s);
  {
    MessageBoxAnswer answer(QMessageBox::Save);
    TagTableEditorTestAccess::Save(editor);
    EXPECT_EQ(answer.warnings(), 1);
  }
  EXPECT_FALSE(TagTableEditorTestAccess::IsSaving(editor));
  EXPECT_TRUE(QFile::exists(file));
  EXPECT_FALSE(QFile::exists(target));

  // The link is created while the tags are written.
  ASSERT_TRUE(QFile::remove(link));
  Change(&editor, 0, u"title"_s, u"New title"_s);
  {
    MessageBoxAnswer answer(QMessageBox::Save);
    TagTableEditorTestAccess::Save(editor);
    ASSERT_TRUE(TagTableEditorTestAccess::IsSaving(editor));
    ASSERT_TRUE(QFile::link(target, link));
    WaitForSaving(&editor);
    EXPECT_EQ(answer.warnings(), 1);
  }
  EXPECT_EQ(u"New title"_s, ReadSong(file).title());
  EXPECT_FALSE(QFile::exists(target));

}
#endif

// Regression test: changes made while the files were written were lost, or written without the checks before saving.
TEST_F(TagTableEditorTest, NoChangesWhileSaving) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  Change(&editor, 0, u"title"_s, u"First"_s);
  Change(&editor, 0, u"title"_s, u"Second"_s);
  EXPECT_TRUE(TagTableEditorTestAccess::CanUndo(editor));

  TagTableEditorTestAccess::Save(editor);
  ASSERT_TRUE(TagTableEditorTestAccess::IsSaving(editor));
  EXPECT_FALSE(TagTableEditorTestAccess::CanUndo(editor));
  EXPECT_FALSE(TagTableEditorTestAccess::ApplyInput(editor));
  WaitForSaving(&editor);
  EXPECT_EQ(u"Second"_s, ReadSong(file).title());
  EXPECT_TRUE(TagTableEditorTestAccess::ApplyInput(editor));

  // It works again after saving.
  Change(&editor, 0, u"title"_s, u"Third"_s);
  EXPECT_TRUE(TagTableEditorTestAccess::CanUndo(editor));

}

TEST_F(TagTableEditorTest, CloseSavesTheFieldPanel) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  TagTableModel *model = Model(&editor);
  TagTableEditorTestAccess::FieldCombo(editor, u"title"_s)->setEditText(u"Typed title"_s);
  ASSERT_FALSE(model->HasChanges());

  {
    MessageBoxAnswer answer(QMessageBox::Cancel);
    CloseAndWait(&editor);
    EXPECT_EQ(answer.questions(), 1);
    EXPECT_TRUE(editor.isVisible());
    EXPECT_EQ(TagTableEditorTestAccess::FieldCombo(editor, u"title"_s)->currentText(), u"Typed title"_s);
  }

  MessageBoxAnswer answer(QMessageBox::Save);
  CloseAndWait(&editor);
  EXPECT_EQ(answer.questions(), 1);
  EXPECT_FALSE(editor.isVisible());
  EXPECT_EQ(ReadSong(file).title(), u"Typed title"_s);

}

TEST_F(TagTableEditorTest, CloseSaveKeepsInvalidFieldPanelValues) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString old_title = ReadSong(file).title();
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  TagTableModel *model = Model(&editor);
  QComboBox *combo_year = TagTableEditorTestAccess::FieldCombo(editor, u"year"_s);
  TagTableEditorTestAccess::FieldCombo(editor, u"title"_s)->setEditText(u"Typed title"_s);
  combo_year->setEditText(u"no year"_s);

  MessageBoxAnswer answer(QMessageBox::Save);
  CloseAndWait(&editor);
  EXPECT_EQ(answer.questions(), 1);
  EXPECT_EQ(answer.warnings(), 1);
  EXPECT_TRUE(editor.isVisible());
  EXPECT_EQ(combo_year->currentText(), u"no year"_s);
  EXPECT_EQ(TagTableEditorTestAccess::FieldCombo(editor, u"title"_s)->currentText(), u"Typed title"_s);
  EXPECT_FALSE(model->HasChanges());
  EXPECT_EQ(ReadSong(file).title(), old_title);

}

// The saving is not started when a file name exists already, a normal saving later must not close the window.
TEST_F(TagTableEditorTest, CloseSaveWithExistingFilenameStaysOpen) {

  CopyResource(u":/audio/strawberry.mp3"_s, u"b.mp3"_s);
  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString old_title = ReadSong(file).title();
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  TagTableModel *model = Model(&editor);
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"New title"_s}, u"test"_s);
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"filename"_s, u"b"_s}, u"test"_s);

  MessageBoxAnswer answer(QMessageBox::Save);
  CloseAndWait(&editor);
  EXPECT_EQ(answer.questions(), 1);
  EXPECT_EQ(answer.warnings(), 1);
  EXPECT_TRUE(editor.isVisible());
  EXPECT_TRUE(editor.isEnabled());
  EXPECT_EQ(model->Value(0, u"title"_s), u"New title"_s);
  EXPECT_EQ(ReadSong(file).title(), old_title);

  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"filename"_s, u"c"_s}, u"test"_s);
  SaveAndWait(&editor);
  QCoreApplication::processEvents();
  EXPECT_FALSE(model->HasChanges());
  EXPECT_TRUE(editor.isVisible());
  EXPECT_EQ(ReadSong(dir_.filePath(u"c.mp3"_s)).title(), u"New title"_s);

}

// One of two files can't be written: the window stays open with the changes of this file, a normal saving later must not close it.
TEST_F(TagTableEditorTest, CloseSaveWithWriteErrorStaysOpen) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.flac"_s, u"b.flac"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a) << ReadSong(file_b)));
  editor.show();
  TagTableModel *model = Model(&editor);
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"Title A"_s}, u"test"_s);
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{1, u"title"_s, u"Title B"_s}, u"test"_s);

  const QString moved = dir_.filePath(u"moved"_s);
  ASSERT_TRUE(QFile::rename(file_b, moved));

  MessageBoxAnswer answer(QMessageBox::Save);
  CloseAndWait(&editor);
  EXPECT_EQ(answer.questions(), 1);
  EXPECT_EQ(answer.warnings(), 1);
  EXPECT_TRUE(editor.isVisible());
  EXPECT_TRUE(editor.isEnabled());
  EXPECT_FALSE(model->IsModified(0));
  EXPECT_TRUE(model->IsModified(1));
  EXPECT_EQ(model->Value(1, u"title"_s), u"Title B"_s);
  EXPECT_EQ(ReadSong(file_a).title(), u"Title A"_s);

  ASSERT_TRUE(QFile::rename(moved, file_b));
  SaveAndWait(&editor);
  QCoreApplication::processEvents();
  EXPECT_FALSE(model->HasChanges());
  EXPECT_TRUE(editor.isVisible());
  EXPECT_EQ(ReadSong(file_b).title(), u"Title B"_s);

}

TEST_F(TagTableEditorTest, StatusCountsTheSelectedFiles) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.flac"_s, u"b.flac"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a) << ReadSong(file_b)));
  QTableView *table = editor.findChild<QTableView*>();

  table->selectAll();
  EXPECT_TRUE(TagTableEditorTestAccess::StatusText(editor).contains(u"2 selected"_s)) << TagTableEditorTestAccess::StatusText(editor).toStdString();
  table->selectRow(1);
  EXPECT_TRUE(TagTableEditorTestAccess::StatusText(editor).contains(u"1 selected"_s)) << TagTableEditorTestAccess::StatusText(editor).toStdString();
  table->clearSelection();
  EXPECT_FALSE(TagTableEditorTestAccess::StatusText(editor).contains(u"selected"_s)) << TagTableEditorTestAccess::StatusText(editor).toStdString();

}

// Opening other files asks for all unsaved changes, also for values which were only typed in the field panel.
TEST_F(TagTableEditorTest, OpeningOtherFilesAsksForUnsavedChanges) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.flac"_s, u"b.flac"_s);
  const QString old_title = ReadSong(file_a).title();
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  TagTableModel *model = Model(&editor);
  const SongList other_songs = SongList() << ReadSong(file_b);

  for (const bool field_panel : {false, true}) {
    ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a)));
    editor.show();
    if (field_panel) {
      TagTableEditorTestAccess::FieldCombo(editor, u"title"_s)->setEditText(u"New title"_s);
      ASSERT_FALSE(model->HasChanges());
    }
    else {
      model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"New title"_s}, u"test"_s);
    }

    {
      MessageBoxAnswer answer(QMessageBox::Cancel);
      EXPECT_FALSE(editor.SetSongs(other_songs));
      EXPECT_EQ(answer.questions(), 1);
      EXPECT_FALSE(editor.OpenFolder(dir_.path(), false));
      EXPECT_EQ(answer.questions(), 2);
      EXPECT_EQ(model->entry(0).original.url().toLocalFile(), file_a);
      EXPECT_EQ(TagTableEditorTestAccess::FieldCombo(editor, u"title"_s)->currentText(), u"New title"_s);
    }

    MessageBoxAnswer answer(QMessageBox::Discard);
    EXPECT_TRUE(editor.SetSongs(other_songs));
    EXPECT_EQ(answer.questions(), 1);
    ASSERT_EQ(model->rowCount(), 1);
    EXPECT_EQ(model->entry(0).original.url().toLocalFile(), file_b);
    EXPECT_FALSE(model->HasChanges());
    EXPECT_NE(TagTableEditorTestAccess::FieldCombo(editor, u"title"_s)->currentText(), u"New title"_s);
    EXPECT_EQ(ReadSong(file_a).title(), old_title);
  }

}

// Streams and tracks of a cue sheet are left out, and the status shows how many.
TEST_F(TagTableEditorTest, SongsWhichCantBeEditedAreLeftOut) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  Song cue_song = ReadSong(CopyResource(u":/audio/strawberry.flac"_s, u"b.flac"_s));
  cue_song.set_cue_path(dir_.filePath(u"b.cue"_s));
  Song stream(Song::Source::Stream);
  stream.set_url(QUrl(u"https://example.com/stream"_s));
  stream.set_valid(true);

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << stream << ReadSong(file) << cue_song));
  ASSERT_EQ(Model(&editor)->rowCount(), 1);
  EXPECT_EQ(Model(&editor)->entry(0).original.url().toLocalFile(), file);
  EXPECT_TRUE(TagTableEditorTestAccess::StatusText(editor).contains(u"2 left out"_s)) << TagTableEditorTestAccess::StatusText(editor).toStdString();

  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  EXPECT_FALSE(TagTableEditorTestAccess::StatusText(editor).contains(u"left out"_s)) << TagTableEditorTestAccess::StatusText(editor).toStdString();

}

// The changes of one file were saved, the other could not be written: discarding only reverts the changes which are not saved.
TEST_F(TagTableEditorTest, DiscardAfterFailedSaveKeepsSavedValues) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  TagTableModel model;
  model.SetSongs(SongList() << ReadSong(file) << ReadSong(file));
  model.ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"Saved"_s} << TagTableModel::Change{1, u"title"_s, u"Failed"_s}, u"test"_s);
  model.ResetRow(0, Song(model.entry(0).current));
  model.DiscardChanges();
  EXPECT_FALSE(model.HasChanges());
  EXPECT_EQ(model.Value(0, u"title"_s), u"Saved"_s);
  EXPECT_EQ(model.Value(1, u"title"_s), ReadSong(file).title());

}

// Starts editing the cell and types the text, without confirming it.
void TypeInCell(TagTableEditor *editor, const TagTableModel::Column column, const QString &text) {
  QTableView *table = editor->findChild<QTableView*>();
  const QModelIndex idx = table->model()->index(0, column);
  table->setCurrentIndex(idx);
  table->edit(idx);
  QLineEdit *line_edit = nullptr;
  for (QLineEdit *e : table->viewport()->findChildren<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly)) {
    // A closed editor is hidden until it's deleted.
    if (!e->isHidden()) line_edit = e;
  }
  ASSERT_NE(line_edit, nullptr);
  line_edit->setText(text);
}

TEST_F(TagTableEditorTest, CloseAsksForTheTextOfAnEditedCell) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString old_title = ReadSong(file).title();
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  TagTableModel *model = Model(&editor);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();

  // Without another text there is nothing to ask for.
  {
    TypeInCell(&editor, TagTableModel::Column_Title, old_title);
    MessageBoxAnswer answer(QMessageBox::Cancel);
    CloseAndWait(&editor);
    EXPECT_EQ(answer.questions(), 0);
    EXPECT_FALSE(editor.isVisible());
  }

  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  {
    TypeInCell(&editor, TagTableModel::Column_Title, u"Cell title"_s);
    ASSERT_FALSE(model->HasChanges());
    MessageBoxAnswer answer(QMessageBox::Cancel);
    CloseAndWait(&editor);
    EXPECT_EQ(answer.questions(), 1);
    EXPECT_TRUE(editor.isVisible());
    EXPECT_EQ(model->Value(0, u"title"_s), u"Cell title"_s);
  }
  {
    TypeInCell(&editor, TagTableModel::Column_Title, u"Other title"_s);
    MessageBoxAnswer answer(QMessageBox::Save);
    CloseAndWait(&editor);
    EXPECT_EQ(answer.questions(), 1);
    EXPECT_FALSE(editor.isVisible());
    EXPECT_EQ(ReadSong(file).title(), u"Other title"_s);
  }

}

TEST_F(TagTableEditorTest, CloseWarnsAboutAnInvalidTextOfAnEditedCell) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  TagTableModel *model = Model(&editor);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  const QString old_year = model->Value(0, u"year"_s);

  TypeInCell(&editor, TagTableModel::Column_Year, u"no year"_s);
  MessageBoxAnswer answer(QMessageBox::Save);
  CloseAndWait(&editor);
  EXPECT_EQ(answer.questions(), 0);
  EXPECT_EQ(answer.warnings(), 1);
  EXPECT_TRUE(editor.isVisible());
  EXPECT_EQ(model->Value(0, u"year"_s), old_year);
  EXPECT_FALSE(model->HasChanges());

  CloseAndWait(&editor);
  EXPECT_EQ(answer.questions(), 0);
  EXPECT_EQ(answer.warnings(), 1);
  EXPECT_FALSE(editor.isVisible());

}

// Saving and opening other files take over the text of the edited cell too.
TEST_F(TagTableEditorTest, SaveIncludesTheTextOfAnEditedCell) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  TagTableModel *model = Model(&editor);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"artist"_s, u"New artist"_s}, u"test"_s);
  TypeInCell(&editor, TagTableModel::Column_Title, u"Cell title"_s);
  SaveAndWait(&editor);
  EXPECT_EQ(ReadSong(file).artist(), u"New artist"_s);
  EXPECT_EQ(ReadSong(file).title(), u"Cell title"_s);

  TypeInCell(&editor, TagTableModel::Column_Title, u"Other title"_s);
  MessageBoxAnswer answer(QMessageBox::Cancel);
  EXPECT_FALSE(editor.SetSongs(SongList() << ReadSong(file)));
  EXPECT_EQ(answer.questions(), 1);
  EXPECT_EQ(model->Value(0, u"title"_s), u"Other title"_s);

}

Song ModelSong(const QString &title, const QString &artist) {
  Song song(Song::Source::LocalFile);
  song.set_url(QUrl::fromLocalFile(u"/music/a.mp3"_s));
  song.set_title(title);
  song.set_artist(artist);
  return song;
}

// The files are read again: changed fields and the new file name stay, unchanged fields get the value from the file.
TEST(TagTableModelTest, RefreshKeepsChanges) {

  TagTableModel model;
  model.SetSongs(SongList() << ModelSong(u"Title"_s, u"Artist"_s) << ModelSong(u"Other"_s, u"Other"_s));
  model.ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"My title"_s} << TagTableModel::Change{0, u"filename"_s, u"b"_s}, u"test"_s);

  Song song = ModelSong(u"Title"_s, u"New artist"_s);
  song.set_art_embedded(true);
  model.RefreshRows(QList<int>() << 0, SongList() << song);

  EXPECT_EQ(model.Value(0, u"title"_s), u"My title"_s);
  EXPECT_EQ(model.Value(0, u"filename"_s), u"b"_s);
  EXPECT_EQ(model.Value(0, u"artist"_s), u"New artist"_s);
  EXPECT_FALSE(model.IsFieldModified(0, u"artist"_s));
  EXPECT_TRUE(model.entry(0).original.art_embedded());
  EXPECT_TRUE(model.entry(0).current.art_embedded());
  EXPECT_FALSE(model.IsChangedInFile(0));
  EXPECT_EQ(model.ChangedInFileCount(), 0);

  // Only the artist was changed in the file, it's not in the history, so the changes can still be undone.
  ASSERT_TRUE(model.undo_stack()->canUndo());
  model.undo_stack()->undo();
  EXPECT_FALSE(model.HasChanges());
  EXPECT_EQ(model.Value(0, u"title"_s), u"Title"_s);
  EXPECT_EQ(model.Value(0, u"artist"_s), u"New artist"_s);
  model.undo_stack()->redo();
  EXPECT_EQ(model.Value(0, u"title"_s), u"My title"_s);

}

// A changed field was changed in the file by something else too.
TEST(TagTableModelTest, RefreshShowsFieldsChangedInTheFile) {

  TagTableModel model;
  model.SetSongs(SongList() << ModelSong(u"Title"_s, u"Artist"_s) << ModelSong(u"Other"_s, u"Other"_s));
  model.ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"My title"_s} << TagTableModel::Change{0, u"artist"_s, u"My artist"_s}, u"test"_s);
  model.RefreshRows(QList<int>() << 0, SongList() << ModelSong(u"File <b>title</b>"_s, u"Artist"_s));

  EXPECT_EQ(model.Value(0, u"title"_s), u"My title"_s);
  EXPECT_EQ(model.entry(0).original.title(), u"File <b>title</b>"_s);
  EXPECT_TRUE(model.IsChangedInFile(0, u"title"_s));
  EXPECT_FALSE(model.IsChangedInFile(0, u"artist"_s));
  EXPECT_FALSE(model.IsChangedInFile(1));
  EXPECT_EQ(model.ChangedInFileCount(), 1);
  EXPECT_EQ(model.headerData(0, Qt::Vertical).toString(), u"! 1"_s);
  const QString tooltip = model.index(0, TagTableModel::Column_Title).data(Qt::ToolTipRole).toString();
  EXPECT_TRUE(tooltip.contains(u"File &lt;b&gt;title"_s)) << tooltip.toStdString();
  EXPECT_FALSE(model.headerData(0, Qt::Vertical, Qt::ToolTipRole).toString().isEmpty());
  // Undoing would bring back a title which is not in the file anymore.
  EXPECT_EQ(model.undo_stack()->count(), 0);

  // The hint stays when the file is read again, until the change is gone.
  model.RefreshRows(QList<int>() << 0, SongList() << ModelSong(u"File <b>title</b>"_s, u"Artist"_s));
  EXPECT_TRUE(model.IsChangedInFile(0, u"title"_s));
  model.DiscardChanges();
  EXPECT_FALSE(model.IsChangedInFile(0));
  EXPECT_EQ(model.Value(0, u"title"_s), u"File <b>title</b>"_s);

}

// The file has the value of the user now, so there is no change left and nothing to show.
TEST(TagTableModelTest, RefreshWithTheSameValueInTheFile) {

  TagTableModel model;
  model.SetSongs(SongList() << ModelSong(u"Title"_s, u"Artist"_s));
  model.ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"My title"_s}, u"test"_s);
  model.RefreshRows(QList<int>() << 0, SongList() << ModelSong(u"My title"_s, u"Artist"_s));
  EXPECT_FALSE(model.HasChanges());
  EXPECT_FALSE(model.IsChangedInFile(0));
  EXPECT_EQ(model.undo_stack()->count(), 0);

}

// A step which was undone is in the history too.
TEST(TagTableModelTest, RefreshClearsRedoOfFieldChangedInTheFile) {

  TagTableModel model;
  model.SetSongs(SongList() << ModelSong(u"Title"_s, u"Artist"_s) << ModelSong(u"Other"_s, u"Other"_s));
  model.ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"My title"_s}, u"test"_s);
  model.undo_stack()->undo();

  // The same field of another row doesn't matter.
  model.RefreshRows(QList<int>() << 1, SongList() << ModelSong(u"Changed"_s, u"Other"_s));
  EXPECT_TRUE(model.undo_stack()->canRedo());
  model.RefreshRows(QList<int>() << 0, SongList() << ModelSong(u"Changed"_s, u"Artist"_s));
  EXPECT_FALSE(model.undo_stack()->canRedo());
  EXPECT_EQ(model.Value(0, u"title"_s), u"Changed"_s);

}

// The file is changed outside of the tag table, then it is read again.
TEST_F(TagTableEditorTest, RefreshReadsTheFileAndKeepsChanges) {

  const QString file = CopyResource(u":/audio/strawberry.flac"_s, u"a.flac"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  TagTableModel *model = Model(&editor);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"My title"_s} << TagTableModel::Change{0, u"filename"_s, u"b"_s}, u"test"_s);
  TagTableEditorTestAccess::FieldCombo(editor, u"album"_s)->setEditText(u"Typed album"_s);

  Song changed_song = ReadSong(file);
  changed_song.set_artist(u"Artist from outside"_s);
  ASSERT_TRUE(tagger_client_->WriteFileBlocking(file, changed_song, SaveTagsOption::Tags).success());

  TagTableEditorTestAccess::RefreshRows(editor, QList<int>() << 0);
  EXPECT_EQ(model->Value(0, u"artist"_s), u"Artist from outside"_s);
  EXPECT_EQ(model->Value(0, u"title"_s), u"My title"_s);
  EXPECT_EQ(model->Value(0, u"filename"_s), u"b"_s);
  EXPECT_TRUE(model->undo_stack()->canUndo());
  EXPECT_EQ(TagTableEditorTestAccess::FieldCombo(editor, u"album"_s)->currentText(), u"Typed album"_s);
  EXPECT_EQ(TagTableEditorTestAccess::FieldCombo(editor, u"artist"_s)->currentText(), u"Artist from outside"_s);

  EXPECT_NE(ReadSong(file).title(), u"My title"_s);

  // Changed in the file too now.
  changed_song = ReadSong(file);
  changed_song.set_title(u"Title from outside"_s);
  ASSERT_TRUE(tagger_client_->WriteFileBlocking(file, changed_song, SaveTagsOption::Tags).success());
  TagTableEditorTestAccess::RefreshRows(editor, QList<int>() << 0);
  EXPECT_EQ(model->Value(0, u"title"_s), u"My title"_s);
  EXPECT_TRUE(model->IsChangedInFile(0, u"title"_s));
  EXPECT_FALSE(model->undo_stack()->canUndo());
  EXPECT_TRUE(TagTableEditorTestAccess::StatusText(editor).contains(u"1 of them changed in the file too"_s)) << TagTableEditorTestAccess::StatusText(editor).toStdString();

  SaveAndWait(&editor);
  EXPECT_FALSE(model->HasChanges());
  EXPECT_FALSE(model->IsChangedInFile(0));
  const Song saved_song = ReadSong(dir_.filePath(u"b.flac"_s));
  EXPECT_EQ(saved_song.title(), u"My title"_s);
  EXPECT_EQ(saved_song.album(), u"Typed album"_s);
  EXPECT_EQ(saved_song.artist(), u"Artist from outside"_s);

}

// The cover is a change like the others, it is added to them without asking and can be undone.
TEST_F(TagTableEditorTest, CoverIsAddedToTheChanges) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString old_title = ReadSong(file).title();
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  TagTableModel *model = Model(&editor);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"New title"_s}, u"test"_s);
  TypeInCell(&editor, TagTableModel::Column_Artist, u"New artist"_s);

  MessageBoxAnswer answer(QMessageBox::Yes);
  QImage image(16, 16, QImage::Format_RGB32);
  image.fill(Qt::red);
  QGuiApplication::clipboard()->setImage(image);
  ASSERT_TRUE(QMetaObject::invokeMethod(&editor, "PasteCover"));
  EXPECT_FALSE(ReadSong(file).art_embedded());
  EXPECT_TRUE(model->entry(0).current.art_embedded());
  EXPECT_EQ(model->Value(0, u"title"_s), u"New title"_s);
  EXPECT_EQ(model->Value(0, u"artist"_s), u"New artist"_s);

  // A new cover which is not in the file yet is only forgotten.
  ASSERT_TRUE(QMetaObject::invokeMethod(&editor, "RemoveCover"));
  EXPECT_FALSE(model->entry(0).current.art_embedded());
  EXPECT_FALSE(model->IsFieldModified(0, u"cover_change"_s));
  model->undo_stack()->undo();
  EXPECT_TRUE(model->IsFieldModified(0, u"cover_change"_s));
  EXPECT_EQ(answer.questions(), 0);

  SaveAndWait(&editor);
  EXPECT_FALSE(model->HasChanges());
  EXPECT_TRUE(ReadSong(file).art_embedded());
  EXPECT_EQ(ReadSong(file).title(), u"New title"_s);
  EXPECT_EQ(ReadSong(file).artist(), u"New artist"_s);
  EXPECT_NE(ReadSong(file).title(), old_title);

}

// The online search is opened without saving, with the values typed in the field panel.
TEST_F(TagTableEditorTest, OnlineSearchKeepsUnsavedChanges) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  TagTableEditor editor(make_shared<NetworkAccessManager>(), tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  TagTableModel *model = Model(&editor);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"New title"_s}, u"test"_s);
  TagTableEditorTestAccess::FieldCombo(editor, u"album"_s)->setEditText(u"Typed album"_s);

  int dialogs = 0;
  bool typed_album_found = false;
  QTimer timer;
  timer.setInterval(10);
  QObject::connect(&timer, &QTimer::timeout, &timer, [&dialogs, &typed_album_found]() {
    QWidget *widget = QApplication::activeModalWidget();
    QDialog *dialog = qobject_cast<QDialog*>(widget);
    if (!dialog) return;
    if (dialog->inherits("TagSourceDialog")) {
      ++dialogs;
      for (const QLineEdit *line_edit : dialog->findChildren<QLineEdit*>()) {
        if (line_edit->text() == u"Typed album"_s) typed_album_found = true;
      }
    }
    dialog->reject();
  });
  timer.start();
  ASSERT_TRUE(QMetaObject::invokeMethod(&editor, "TagSources"));
  timer.stop();
  EXPECT_EQ(dialogs, 1);
  EXPECT_TRUE(typed_album_found);
  EXPECT_EQ(model->Value(0, u"title"_s), u"New title"_s);
  EXPECT_EQ(model->Value(0, u"album"_s), u"Typed album"_s);
  EXPECT_NE(ReadSong(file).title(), u"New title"_s);

}

// The playlist is created by itself after the changes were saved, but not when saving failed.
TEST_F(TagTableEditorTest, ActionContinuesAfterSaving) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  TagTableModel *model = Model(&editor);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  int playlists = 0;
  QObject::connect(&editor, &TagTableEditor::AddToPlaylist, &editor, [&playlists](QMimeData *mimedata) {
    ++playlists;
    delete mimedata;
  });

  TagTableEditorTestAccess::FieldCombo(editor, u"title"_s)->setEditText(u"New title"_s);
  {
    MessageBoxAnswer answer(QMessageBox::Save);
    ASSERT_TRUE(QMetaObject::invokeMethod(&editor, "CreatePlaylist"));
    WaitForSaving(&editor);
    EXPECT_EQ(playlists, 1);
    EXPECT_EQ(answer.warnings(), 0);
    EXPECT_EQ(ReadSong(file).title(), u"New title"_s);
  }

  const QString moved = dir_.filePath(u"moved"_s);
  ASSERT_TRUE(QFile::rename(file, moved));
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"Other title"_s}, u"test"_s);
  {
    MessageBoxAnswer answer(QMessageBox::Save);
    ASSERT_TRUE(QMetaObject::invokeMethod(&editor, "CreatePlaylist"));
    WaitForSaving(&editor);
    EXPECT_EQ(playlists, 1);
    EXPECT_EQ(answer.warnings(), 1);
    EXPECT_TRUE(model->HasChanges());
  }

  // Saving later doesn't continue the action which failed.
  ASSERT_TRUE(QFile::rename(moved, file));
  MessageBoxAnswer answer(QMessageBox::Save);
  SaveAndWait(&editor);
  WaitForSaving(&editor);
  EXPECT_EQ(playlists, 1);
  EXPECT_EQ(ReadSong(file).title(), u"Other title"_s);

}

// A value which can't be used stays in the field panel, nothing is saved and the action is not continued.
TEST_F(TagTableEditorTest, ActionDoesNotContinueWithInvalidValue) {

  const QString file = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file)));
  editor.show();
  int playlists = 0;
  QObject::connect(&editor, &TagTableEditor::AddToPlaylist, &editor, [&playlists](QMimeData *mimedata) {
    ++playlists;
    delete mimedata;
  });
  TagTableEditorTestAccess::FieldCombo(editor, u"year"_s)->setEditText(u"no year"_s);
  MessageBoxAnswer answer(QMessageBox::Save);
  ASSERT_TRUE(QMetaObject::invokeMethod(&editor, "CreatePlaylist"));
  WaitForSaving(&editor);
  EXPECT_EQ(playlists, 0);
  EXPECT_EQ(answer.warnings(), 1);
  EXPECT_EQ(TagTableEditorTestAccess::FieldCombo(editor, u"year"_s)->currentText(), u"no year"_s);

}

// The other songs are opened after saving, also a file which was renamed by the saving.
TEST_F(TagTableEditorTest, OtherFilesOpenAfterSaving) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.flac"_s, u"b.flac"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  TagTableModel *model = Model(&editor);
  int opened = 0;
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a), [&opened]() { ++opened; }));
  EXPECT_EQ(opened, 1);
  editor.show();
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"New title"_s} << TagTableModel::Change{0, u"filename"_s, u"c"_s}, u"test"_s);

  MessageBoxAnswer answer(QMessageBox::Save);
  EXPECT_FALSE(editor.SetSongs(SongList() << ReadSong(file_a) << ReadSong(file_b), [&opened]() { ++opened; }));
  WaitForSaving(&editor);
  EXPECT_EQ(answer.questions(), 1);
  EXPECT_EQ(answer.warnings(), 0);
  EXPECT_EQ(opened, 2);
  ASSERT_EQ(model->rowCount(), 2);
  EXPECT_EQ(model->entry(0).original.url().toLocalFile(), dir_.filePath(u"c.mp3"_s));
  EXPECT_EQ(model->Value(0, u"title"_s), u"New title"_s);
  EXPECT_EQ(model->entry(1).original.url().toLocalFile(), file_b);

  // Only renamed, then the saving is finished right away.
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"filename"_s, u"d"_s}, u"test"_s);
  EXPECT_FALSE(editor.SetSongs(SongList() << ReadSong(file_b), [&opened]() { ++opened; }));
  WaitForSaving(&editor);
  EXPECT_EQ(opened, 3);
  ASSERT_EQ(model->rowCount(), 1);
  EXPECT_TRUE(QFile::exists(dir_.filePath(u"d.mp3"_s)));

}

// The files have their previous tags again after the last saving is taken back, with all values of a field and the full date.
TEST_F(TagTableEditorTest, UndoLastSaveRestoresTags) {

  struct TestFile {
    QString resource;
    TagID3v2Version id3v2_version;
  };
  const QList<TestFile> test_files = QList<TestFile>() << TestFile{u"mp3"_s, TagID3v2Version::V3}
                                                       << TestFile{u"mp3"_s, TagID3v2Version::V4}
                                                       << TestFile{u"flac"_s, TagID3v2Version::Default}
                                                       << TestFile{u"ogg"_s, TagID3v2Version::Default}
                                                       << TestFile{u"opus"_s, TagID3v2Version::Default}
                                                       << TestFile{u"m4a"_s, TagID3v2Version::Default}
                                                       << TestFile{u"wav"_s, TagID3v2Version::Default}
                                                       << TestFile{u"asf"_s, TagID3v2Version::Default};
  QStringList filenames;
  for (const TestFile &test_file : test_files) {
    // The first has all fields, the second no tags.
    for (const bool empty : {false, true}) {
      const QString filename = CopyResource(u":/audio/strawberry."_s + test_file.resource, u"%1."_s.arg(filenames.count()) + test_file.resource);
      QMap<QString, QStringList> properties;
      if (!empty) {
        properties.insert(u"TITLE"_s, QStringList() << u"Title"_s);
        properties.insert(u"ARTIST"_s, QStringList() << u"Artist A"_s << u"Artist B"_s);
        properties.insert(u"ALBUMARTIST"_s, QStringList() << u"Album artist"_s);
        properties.insert(u"GENRE"_s, QStringList() << u"Own genre"_s << u"Rock"_s);
        properties.insert(u"COMPOSER"_s, QStringList() << u"Composer A"_s << u"Composer B"_s);
        properties.insert(u"DATE"_s, QStringList() << u"2001-05-06"_s);
        properties.insert(u"TRACKNUMBER"_s, QStringList() << u"3/12"_s);
        properties.insert(u"BPM"_s, QStringList() << u"120"_s);
        properties.insert(u"COMMENT"_s, QStringList() << u"Comment"_s);
        properties.insert(u"ISRC"_s, QStringList() << u"DEA620900001"_s);
      }
      WriteProperties(filename, properties);
      if (test_file.id3v2_version != TagID3v2Version::Default) {
        ASSERT_TRUE(tagger_client_->WriteFileBlocking(filename, ReadSong(filename), SaveTagsOption::Tags, SaveTagCoverData(), test_file.id3v2_version).success());
        // The values were joined by writing them with the song.
        WriteProperties(filename, properties);
      }
      filenames << filename;
    }
  }
  QList<QMap<QString, QStringList>> original_properties;
  SongList songs;
  for (const QString &filename : std::as_const(filenames)) {
    original_properties << ReadProperties(filename);
    songs << ReadSong(filename);
  }
  EXPECT_EQ(QStringList() << u"2001-05-06"_s, original_properties.first().value(u"DATE"_s));

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  TagTableModel *model = Model(&editor);
  EXPECT_FALSE(TagTableEditorTestAccess::CanUndoLastSave(editor));

  QStringList fields = TagTableModel::EditableFields();
  fields.removeAll(u"filename"_s);
  // Once with new values in all fields, once with all fields cleared.
  for (const bool clear : {false, true}) {
    SCOPED_TRACE(clear ? "clear" : "set");
    QStringList values_before;
    for (int row = 0; row < model->rowCount(); ++row) {
      for (const QString &field : std::as_const(fields)) {
        values_before << model->Value(row, field);
        const bool number = field == "track"_L1 || field == "disc"_L1 || field == "year"_L1 || field == "bpm"_L1;
        Change(&editor, row, field, clear ? QString() : number ? u"77"_s : field == "genre"_L1 ? u"New A\\\\New B"_s : u"New"_s);
      }
    }
    SaveAndWait(&editor);
    ASSERT_FALSE(model->HasChanges());
    for (qsizetype i = 0; i < filenames.count(); ++i) {
      if (!clear || i % 2 == 0) {
        EXPECT_NE(original_properties.at(i), ReadProperties(filenames.at(i))) << filenames.at(i).toStdString();
      }
    }
    ASSERT_TRUE(TagTableEditorTestAccess::CanUndoLastSave(editor));

    MessageBoxAnswer answer(QMessageBox::Yes);
    UndoLastSaveAndWait(&editor);
    EXPECT_EQ(0, answer.warnings());
    EXPECT_EQ(0, answer.questions());
    EXPECT_FALSE(TagTableEditorTestAccess::CanUndoLastSave(editor));
    EXPECT_FALSE(model->HasChanges());
    QStringList values_after;
    for (int row = 0; row < model->rowCount(); ++row) {
      for (const QString &field : std::as_const(fields)) values_after << model->Value(row, field);
    }
    EXPECT_EQ(values_before, values_after);
    for (qsizetype i = 0; i < filenames.count(); ++i) {
      EXPECT_EQ(original_properties.at(i), ReadProperties(filenames.at(i))) << filenames.at(i).toStdString();
    }
  }

}

// The additional fields are written and taken back, a format without a field doesn't get a value for it.
TEST_F(TagTableEditorTest, AdditionalFields) {

  const QStringList formats = QStringList() << u"mp3"_s << u"flac"_s << u"ogg"_s << u"opus"_s << u"m4a"_s << u"wav"_s << u"wv"_s;
  SongList songs;
  QList<QMap<QString, QStringList>> original_properties;
  for (const QString &format : formats) {
    const QString filename = CopyResource(u":/audio/strawberry."_s + format, u"a."_s + format);
    original_properties << ReadProperties(filename);
    songs << ReadSong(filename);
  }
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  TagTableModel *model = Model(&editor);
  const QStringList fields = TagTableModel::AdditionalFields();
  QStringList original_values;
  for (int row = 0; row < model->rowCount(); ++row) {
    for (const QString &field : fields) original_values << model->Value(row, field);
  }

  for (int row = 0; row < model->rowCount(); ++row) {
    for (const QString &field : fields) {
      Change(&editor, row, field, field == "compilation"_L1 ? u"1"_s : field == "rating"_L1 ? u"3.5"_s : u"Sort "_s + field);
    }
  }
  SaveAndWait(&editor);
  ASSERT_FALSE(model->HasChanges());
  for (int row = 0; row < model->rowCount(); ++row) {
    SCOPED_TRACE(formats.at(row).toStdString());
    const Song song = ReadSong(songs.at(row).url().toLocalFile());
    for (const QString &field : fields) {
      const QString value = TagTableModel::IsFieldSupported(song, field) ? field == "compilation"_L1 ? u"1"_s : field == "rating"_L1 ? u"3.5"_s : u"Sort "_s + field : QString();
      EXPECT_EQ(value, TagTableModel::FieldValue(song, field)) << field.toStdString();
      EXPECT_EQ(value, model->Value(row, field)) << field.toStdString();
    }
    EXPECT_EQ(songs.at(row).title(), song.title());
  }

  MessageBoxAnswer answer(QMessageBox::Yes);
  UndoLastSaveAndWait(&editor);
  EXPECT_EQ(0, answer.warnings());
  QStringList values;
  for (int row = 0; row < model->rowCount(); ++row) {
    for (const QString &field : fields) values << model->Value(row, field);
    EXPECT_EQ(original_properties.at(row), ReadProperties(songs.at(row).url().toLocalFile())) << formats.at(row).toStdString();
  }
  EXPECT_EQ(original_values, values);
  EXPECT_FALSE(TagTableEditorTestAccess::CanUndoLastSave(editor));

}

// The rating can be changed, removed and taken back, also when only the rating is changed.
TEST_F(TagTableEditorTest, SaveRating) {

  const QStringList formats = QStringList() << u"mp3"_s << u"flac"_s << u"m4a"_s;
  for (const QString &format : formats) {
    SCOPED_TRACE(format.toStdString());
    const QString filename = CopyResource(u":/audio/strawberry."_s + format, u"rating."_s + format);
    TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(filename)));
    TagTableModel *model = Model(&editor);
    QSet<QUrl> rated_files;
    float saved_rating = 0;
    QObject::connect(&editor, &TagTableEditor::SongsSaved, &editor, [&rated_files, &saved_rating](const QList<QUrl>&, const SongList &s, const QSet<QUrl> &r) {
      rated_files = r;
      saved_rating = s.first().rating();
    });

    Change(&editor, 0, u"rating"_s, u"4"_s);
    SaveAndWait(&editor);
    EXPECT_FLOAT_EQ(0.8F, ReadSong(filename).rating());
    EXPECT_FLOAT_EQ(0.8F, saved_rating);
    EXPECT_EQ(QSet<QUrl>() << QUrl::fromLocalFile(filename), rated_files);

    Change(&editor, 0, u"title"_s, u"Only title"_s);
    SaveAndWait(&editor);
    EXPECT_FLOAT_EQ(0.8F, ReadSong(filename).rating());
    EXPECT_TRUE(rated_files.isEmpty());

    Change(&editor, 0, u"rating"_s, QString());
    SaveAndWait(&editor);
    EXPECT_LE(ReadSong(filename).rating(), 0.0F);
    EXPECT_LE(saved_rating, 0.0F);
    EXPECT_EQ(1, rated_files.count());
    EXPECT_EQ(QString(), model->Value(0, u"rating"_s));

    UndoLastSaveAndWait(&editor);
    EXPECT_FLOAT_EQ(0.8F, ReadSong(filename).rating());
    EXPECT_FLOAT_EQ(0.8F, saved_rating);
    EXPECT_EQ(1, rated_files.count());
    EXPECT_EQ(u"4"_s, model->Value(0, u"rating"_s));
    EXPECT_EQ(u"Only title"_s, ReadSong(filename).title());

    // A rating which was changed by something else since is kept.
    Change(&editor, 0, u"rating"_s, u"2"_s);
    Change(&editor, 0, u"title"_s, u"New title"_s);
    SaveAndWait(&editor);
    ASSERT_TRUE(tagger_client_->SaveSongRatingBlocking(filename, 1.0F).success());
    MessageBoxAnswer answer(QMessageBox::Yes);
    UndoLastSaveAndWait(&editor);
    EXPECT_EQ(1, answer.warnings());
    EXPECT_FLOAT_EQ(1.0F, ReadSong(filename).rating());
    EXPECT_EQ(u"Only title"_s, ReadSong(filename).title());
    EXPECT_TRUE(rated_files.isEmpty());
  }

}

// The items of the playlist get a new rating, or none when it was removed, a rating which wasn't changed in the tag table is kept.
TEST_F(TagTableEditorTest, SavedRatingInPlaylist) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.flac"_s, u"b.flac"_s);
  // The rating of the playlist is not in the file, like when the collection doesn't save the ratings to the files.
  Song song_a = ReadSong(file_a);
  song_a.set_rating(0.4F);
  song_a.set_playcount(7);
  Song song_b = ReadSong(file_b);
  song_b.set_rating(0.6F);

  Playlist playlist(nullptr, nullptr, nullptr, nullptr, tagger_client_, 1);
  playlist.InsertItems(PlaylistItemPtrList() << make_shared<SongPlaylistItem>(song_a) << make_shared<SongPlaylistItem>(song_b));
  ASSERT_EQ(2, playlist.rowCount());
  const auto song = [&playlist](const int row) { return playlist.item_at(row)->OriginalMetadata(); };

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  QObject::connect(&editor, &TagTableEditor::SongsSaved, &playlist, [&playlist](const QList<QUrl> &old_urls, const SongList &songs, const QSet<QUrl> &rated_files, const QSet<QUrl> &cover_files, const QSet<QUrl> &statistics_files) {
    TagTablePlaylist::UpdateItems(&playlist, old_urls, songs, rated_files, cover_files, statistics_files);
  });
  ASSERT_TRUE(editor.SetSongs(SongList() << song_a << song_b));

  Change(&editor, 0, u"rating"_s, u"5"_s);
  Change(&editor, 0, u"filename"_s, u"new name"_s);
  Change(&editor, 1, u"title"_s, u"New title"_s);
  SaveAndWait(&editor);
  EXPECT_FLOAT_EQ(1.0F, song(0).rating());
  EXPECT_EQ(7U, song(0).playcount());
  EXPECT_EQ(QUrl::fromLocalFile(dir_.filePath(u"new name.mp3"_s)), song(0).url());
  EXPECT_EQ(u"New title"_s, song(1).title());
  EXPECT_FLOAT_EQ(0.6F, song(1).rating());
  EXPECT_EQ(u"1"_s, QString::number(playlist.index(0, static_cast<int>(Playlist::Column::Rating)).data().toFloat()));

  Change(&editor, 0, u"rating"_s, QString());
  SaveAndWait(&editor);
  EXPECT_LE(song(0).rating(), 0.0F);

  UndoLastSaveAndWait(&editor);
  EXPECT_FLOAT_EQ(1.0F, song(0).rating());
  EXPECT_FLOAT_EQ(0.6F, song(1).rating());

}

TEST(TagTablePlaylistTest, EditorForSongs) {

  Song local;
  local.set_url(QUrl::fromLocalFile(u"/music/a.flac"_s));
  local.set_filetype(Song::FileType::FLAC);
  local.set_valid(true);
  Song cue(local);
  cue.set_cue_path(u"/music/a.cue"_s);
  Song stream(Song::Source::Stream);
  stream.set_url(QUrl(u"http://127.0.0.1/stream"_s));
  stream.set_filetype(Song::FileType::Stream);
  stream.set_valid(true);

  EXPECT_EQ(TagTablePlaylist::Editor::None, TagTablePlaylist::EditorForSongs(SongList()));
  EXPECT_EQ(TagTablePlaylist::Editor::CueSheet, TagTablePlaylist::EditorForSongs(SongList() << cue));
  EXPECT_EQ(TagTablePlaylist::Editor::TrackDetails, TagTablePlaylist::EditorForSongs(SongList() << stream));
  EXPECT_EQ(TagTablePlaylist::Editor::TrackDetails, TagTablePlaylist::EditorForSongs(SongList() << cue << stream));
  EXPECT_EQ(TagTablePlaylist::Editor::TagTable, TagTablePlaylist::EditorForSongs(SongList() << stream << cue << local));

}

// The tags which were found with the fingerprints are changes in the table, which can be undone in one step, the files are not written.
TEST_F(TagTableEditorTest, IdentifiedSongs) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.m4a"_s, u"b.m4a"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a) << ReadSong(file_b)));
  TagTableModel *model = Model(&editor);
  Change(&editor, 1, u"albumartist"_s, u"Own album artist"_s);
  const QString old_title = model->Value(0, u"title"_s);
  const QMap<QString, QStringList> old_properties = ReadProperties(file_a);

  Song found;
  found.set_title(u"Found title"_s);
  found.set_artist(u"Found artist"_s);
  found.set_artistsort(u"Artist, Found"_s);
  found.set_track(4);
  Song other(found);
  other.set_url(QUrl::fromLocalFile(dir_.filePath(u"other.mp3"_s)));
  TagTableEditorTestAccess::ApplyIdentifiedSongs(editor, QList<std::pair<Song, Song>>() << std::make_pair(model->entry(1).current, found) << std::make_pair(other, found) << std::make_pair(model->entry(0).current, found));
  for (int row = 0; row < 2; ++row) {
    EXPECT_EQ(u"Found title"_s, model->Value(row, u"title"_s));
    EXPECT_EQ(u"Found artist"_s, model->Value(row, u"artist"_s));
    EXPECT_EQ(u"4"_s, model->Value(row, u"track"_s));
  }
  EXPECT_EQ(u"Artist, Found"_s, model->Value(0, u"artistsort"_s));
  // The tagger doesn't write the sort fields of this format.
  EXPECT_EQ(QString(), model->Value(1, u"artistsort"_s));
  // What was not found is kept.
  EXPECT_EQ(u"Own album artist"_s, model->Value(1, u"albumartist"_s));
  EXPECT_FALSE(model->IsFieldModified(0, u"album"_s));
  EXPECT_EQ(old_properties, ReadProperties(file_a));

  model->undo_stack()->undo();
  EXPECT_EQ(old_title, model->Value(0, u"title"_s));
  EXPECT_FALSE(model->IsModified(0));
  EXPECT_EQ(u"Own album artist"_s, model->Value(1, u"albumartist"_s));

}

// Regression test: the album search was only for the first file when nothing was selected yet, completing the tags was for all files.
TEST_F(TagTableEditorTest, OnlineSearchForAllFilesWithoutSelection) {

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s)) << ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, u"b.mp3"_s))));
  editor.show();
  EXPECT_EQ(1, TagTableEditorTestAccess::SelectedOrAllRows(editor).count());
  EXPECT_EQ(QList<int>() << 0 << 1, TagTableEditorTestAccess::RowsForOnlineSearch(editor));
  editor.findChild<QTableView*>()->selectRow(1);
  EXPECT_EQ(1, TagTableEditorTestAccess::RowsForOnlineSearch(editor).count());
  EXPECT_EQ(TagTableEditorTestAccess::SelectedOrAllRows(editor), TagTableEditorTestAccess::RowsForOnlineSearch(editor));

}

// The value of a field is applied to all selected files when the field is left or enter is pressed, as one step.
TEST_F(TagTableEditorTest, FieldsApplyWhenLeft) {

  SongList songs;
  for (int i = 0; i < 3; ++i) songs << ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, u"%1.mp3"_s.arg(i)));
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  editor.show();
  editor.activateWindow();
  ASSERT_TRUE(QTest::qWaitForWindowActive(&editor));
  TagTableModel *model = Model(&editor);
  QTableView *table = editor.findChild<QTableView*>();
  // The settings can have a sorted column from another test.
  table->sortByColumn(-1, Qt::AscendingOrder);
  table->selectRow(0);
  table->selectAll();
  QComboBox *title = TagTableEditorTestAccess::FieldCombo(editor, u"title"_s);
  QComboBox *album = TagTableEditorTestAccess::FieldCombo(editor, u"album"_s);
  QComboBox *year = TagTableEditorTestAccess::FieldCombo(editor, u"year"_s);
  const QString old_title = model->Value(0, u"title"_s);
  const auto type = [](QComboBox *combo, const QString &text) {
    combo->setFocus();
    combo->lineEdit()->selectAll();
    QTest::keyClicks(combo, text);
  };

  // Leaving the field.
  type(title, u"Left"_s);
  EXPECT_EQ(old_title, model->Value(0, u"title"_s));
  album->setFocus();
  for (int row = 0; row < 3; ++row) EXPECT_EQ(u"Left"_s, model->Value(row, u"title"_s));
  EXPECT_EQ(1, model->undo_stack()->index());
  // Leaving a field which was not changed is not a step.
  year->setFocus();
  title->setFocus();
  EXPECT_EQ(1, model->undo_stack()->index());

  // Enter, and the undo shortcut after it.
  type(title, u"Enter"_s);
  QTest::keyClick(title, Qt::Key_Return);
  EXPECT_EQ(u"Enter"_s, model->Value(2, u"title"_s));
  EXPECT_EQ(2, model->undo_stack()->index());
  EXPECT_TRUE(editor.isVisible());
  QTest::keyClick(title, Qt::Key_Z, Qt::ControlModifier);
  EXPECT_EQ(1, model->undo_stack()->index());
  EXPECT_EQ(u"Left"_s, title->currentText());

  // Escape shows the value of the files again, and doesn't close the window.
  type(title, u"Escape"_s);
  QTest::keyClick(title, Qt::Key_Escape);
  EXPECT_TRUE(editor.isVisible());
  EXPECT_EQ(u"Left"_s, title->currentText());
  album->setFocus();
  EXPECT_EQ(u"Left"_s, model->Value(0, u"title"_s));

  // Another selection, the value is for the files which were selected before.
  type(title, u"Selection"_s);
  table->selectRow(1);
  EXPECT_EQ(u"Selection"_s, model->Value(0, u"title"_s));
  EXPECT_EQ(u"Selection"_s, model->Value(2, u"title"_s));

  // Save while the field still has the focus.
  type(title, u"Saved"_s);
  SaveAndWait(&editor);
  EXPECT_EQ(u"Saved"_s, ReadSong(songs.at(1).url().toLocalFile()).title());
  EXPECT_EQ(u"Selection"_s, ReadSong(songs.at(0).url().toLocalFile()).title());

}

// The genres of the collection can be chosen, and new genres can be entered.
TEST_F(TagTableEditorTest, GenresOfTheCollection) {

  SharedPtr<TaskManager> task_manager = make_shared<TaskManager>();
  // In a file, since the genres are read in another thread, which would have its own database in memory.
  SharedPtr<Database> database = make_shared<Database>(nullptr, nullptr, dir_.filePath(u"collection.db"_s));
  SharedPtr<CollectionBackend> collection_backend = make_shared<CollectionBackend>();
  collection_backend->Init(database, task_manager, Song::Source::Collection, QLatin1String(CollectionManager::kSongsTable), QLatin1String(CollectionManager::kDirsTable), QLatin1String(CollectionManager::kSubdirsTable));
  collection_backend->AddDirectory(dir_.path());
  SongList collection_songs;
  const QStringList collection_genres = QStringList() << u"Trip-Hop"_s << u"Ambient"_s << u"Pop Rock"_s << QString() << u"<blank>"_s << u"Two\nlines"_s << QString(1000, u'x');
  for (const QString &genre : collection_genres) {
    Song song = ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, u"collection%1.mp3"_s.arg(collection_songs.count())));
    song.set_directory_id(1);
    song.set_genre(genre);
    // Also the genres which only compilations have.
    song.set_compilation_detected(genre == "Ambient"_L1);
    collection_songs << song;
  }
  collection_backend->AddOrUpdateSongs(collection_songs);
  ASSERT_EQ(6, collection_backend->GetAllGenres().count());

  SongList songs;
  for (int i = 0; i < 2; ++i) songs << ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, u"%1.mp3"_s.arg(i)));
  TagTableEditor editor(nullptr, tagger_client_, collection_backend, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  TagTableModel *model = Model(&editor);
  QTableView *table = editor.findChild<QTableView*>();
  table->sortByColumn(-1, Qt::AscendingOrder);
  Change(&editor, 1, u"genre"_s, u"Not saved"_s);
  table->selectRow(1);
  editor.show();
  editor.activateWindow();
  ASSERT_TRUE(QTest::qWaitForWindowActive(&editor));

  QComboBox *combo = TagTableEditorTestAccess::FieldCombo(editor, u"genre"_s);
  ASSERT_TRUE(QTest::qWaitFor([combo]() { return combo->findText(u"Trip-Hop"_s) != -1; }));
  EXPECT_EQ(u"Not saved"_s, combo->currentText());
  EXPECT_LT(combo->findText(u"Not saved"_s), combo->findText(u"Ambient"_s));
  EXPECT_LT(combo->findText(u"Ambient"_s), combo->findText(u"Pop Rock"_s));
  EXPECT_LT(combo->findText(u"Pop Rock"_s), combo->findText(u"Trip-Hop"_s));
  // Not what can't be used as genre, the text for an empty field is there once.
  EXPECT_EQ(-1, combo->findText(u"Two\nlines"_s));
  EXPECT_EQ(-1, combo->findText(QString(1000, u'x')));
  EXPECT_EQ(1, combo->findText(u"<blank>"_s));
  for (int i = 2; i < combo->count(); ++i) EXPECT_NE(u"<blank>"_s, combo->itemText(i));
  table->selectRow(0);
  EXPECT_NE(-1, combo->findText(u"Not saved"_s));

  // Choosing one from the list.
  combo->setCurrentIndex(combo->findText(u"Trip-Hop"_s));
  Q_EMIT combo->activated(combo->currentIndex());
  EXPECT_TRUE(QTest::qWaitFor([model]() { return model->Value(0, u"genre"_s) == u"Trip-Hop"_s; }));
  EXPECT_EQ(u"Not saved"_s, model->Value(1, u"genre"_s));

  // A new genre is not replaced by one which begins with it, or which has another case.
  const QStringList new_genres = QStringList() << u"Pop"_s << u"ambient"_s;
  for (const QString &genre : new_genres) {
    combo->setFocus();
    combo->lineEdit()->selectAll();
    QTest::keyClicks(combo, genre);
    QCompleter *completer = combo->lineEdit()->completer();
    ASSERT_NE(nullptr, completer);
    EXPECT_GT(completer->completionCount(), 0);
    // While the suggestions are shown they get the keys.
    QWidget *receiver = completer->popup()->isVisible() ? static_cast<QWidget*>(completer->popup()) : combo;
    QTest::keyClick(receiver, Qt::Key_Return);
    EXPECT_TRUE(QTest::qWaitFor([model, &genre]() { return model->Value(0, u"genre"_s) == genre; })) << model->Value(0, u"genre"_s).toStdString();
    EXPECT_FALSE(completer->popup()->isVisible());
  }

  // The text of a cell is taken over by its own delegate.
  TypeInCell(&editor, TagTableModel::Column_Genre, u"Cell genre"_s);
  EXPECT_TRUE(TagTableEditorTestAccess::ApplyInput(editor));
  EXPECT_EQ(u"Cell genre"_s, model->Value(0, u"genre"_s));

  QThreadPool::globalInstance()->waitForDone();
  collection_backend->Close();

}

// The song which is playing is shown, and its file can be selected.
TEST_F(TagTableEditorTest, PlayingSong) {

  SongList songs;
  for (int i = 0; i < 3; ++i) songs << ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, u"%1.mp3"_s.arg(i)));
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  editor.show();
  QToolButton *button = editor.findChild<QToolButton*>(u"button_playing"_s);
  ASSERT_NE(nullptr, button);
  EXPECT_FALSE(button->isVisible());

  Song playing = songs.at(2);
  playing.set_artist(u"A & B"_s);
  playing.set_title(u"Song"_s);
  editor.SetPlayingSong(playing);
  EXPECT_FALSE(qobject_cast<MarqueeToolButton*>(button)->scrolling());
  EXPECT_TRUE(button->isVisible());
  EXPECT_EQ(u"A && B - Song"_s, button->text());
  button->click();
  EXPECT_EQ(QList<int>() << 2, TagTableEditorTestAccess::SelectedOrAllRows(editor));

  // A file which is not open doesn't change the selection.
  playing.set_url(QUrl::fromLocalFile(dir_.filePath(u"other.mp3"_s)));
  editor.SetPlayingSong(playing);
  button->click();
  EXPECT_EQ(QList<int>() << 2, TagTableEditorTestAccess::SelectedOrAllRows(editor));

  playing.set_title(u"Two\nlines "_s + QString(100000, u'x'));
  editor.SetPlayingSong(playing);
  EXPECT_FALSE(button->text().contains(u'\n'));
  // The button doesn't get wider with a long title, the title is scrolled.
  EXPECT_LE(button->sizeHint().width(), 400);
  MarqueeToolButton *marquee_button = qobject_cast<MarqueeToolButton*>(button);
  ASSERT_NE(nullptr, marquee_button);
  EXPECT_TRUE(marquee_button->scrolling());
  EXPECT_LE(button->accessibleName().length(), 400);

  editor.SetPlayingSong(Song());
  EXPECT_FALSE(button->isVisible());

}

TEST(MarqueeToolButtonTest, ScrollOffset) {

  // The start of the text is shown for two seconds, then it's scrolled by its whole width, and starts again.
  EXPECT_EQ(0, MarqueeToolButton::ScrollOffset(0, 400));
  EXPECT_EQ(0, MarqueeToolButton::ScrollOffset(2000, 400));
  EXPECT_EQ(40, MarqueeToolButton::ScrollOffset(3000, 400));
  EXPECT_EQ(200, MarqueeToolButton::ScrollOffset(7000, 400));
  EXPECT_EQ(399, MarqueeToolButton::ScrollOffset(11999, 400));
  EXPECT_EQ(0, MarqueeToolButton::ScrollOffset(12000, 400));
  EXPECT_EQ(0, MarqueeToolButton::ScrollOffset(5000, 0));

}

// A text which can't be used stays in the field, and is reported before it would be lost.
TEST_F(TagTableEditorTest, InvalidFieldKeepsText) {

  SongList songs;
  for (int i = 0; i < 3; ++i) songs << ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, u"%1.mp3"_s.arg(i)));
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  editor.show();
  editor.activateWindow();
  ASSERT_TRUE(QTest::qWaitForWindowActive(&editor));
  TagTableModel *model = Model(&editor);
  QTableView *table = editor.findChild<QTableView*>();
  // The settings can have a sorted column from another test.
  table->sortByColumn(-1, Qt::AscendingOrder);
  table->selectRow(0);
  QComboBox *title = TagTableEditorTestAccess::FieldCombo(editor, u"title"_s);
  QComboBox *year = TagTableEditorTestAccess::FieldCombo(editor, u"year"_s);
  Change(&editor, 0, u"year"_s, u"1999"_s);

  year->setFocus();
  year->lineEdit()->selectAll();
  QTest::keyClicks(year, u"no year"_s);
  title->setFocus();
  EXPECT_EQ(u"no year"_s, year->currentText());
  EXPECT_FALSE(year->lineEdit()->toolTip().isEmpty());
  EXPECT_EQ(u"1999"_s, model->Value(0, u"year"_s));
  // Another field still works.
  title->lineEdit()->selectAll();
  QTest::keyClicks(title, u"Title"_s);
  QTest::keyClick(title, Qt::Key_Return);
  EXPECT_EQ(u"Title"_s, model->Value(0, u"title"_s));
  EXPECT_EQ(u"no year"_s, year->currentText());

  MessageBoxAnswer answer(QMessageBox::Yes);
  table->selectRow(2);
  EXPECT_EQ(u"no year"_s, year->currentText());
  QTest::qWait(100);
  EXPECT_EQ(1, answer.warnings());
  ASSERT_EQ(1, table->selectionModel()->selectedRows().count());
  EXPECT_EQ(0, table->selectionModel()->selectedRows().first().row());
  EXPECT_EQ(u"no year"_s, year->currentText());
  EXPECT_EQ(u"1999"_s, model->Value(0, u"year"_s));

  // Nothing is written with it.
  for (QAction *action : editor.findChildren<QAction*>()) {
    if (action->shortcut() == QKeySequence(QKeySequence::Save)) action->trigger();
  }
  EXPECT_EQ(2, answer.warnings());
  EXPECT_FALSE(TagTableEditorTestAccess::IsSaving(editor));

  year->lineEdit()->selectAll();
  QTest::keyClicks(year, u"2001"_s);
  EXPECT_TRUE(year->lineEdit()->toolTip().isEmpty());
  QTest::keyClick(year, Qt::Key_Return);
  EXPECT_EQ(u"2001"_s, model->Value(0, u"year"_s));
  table->selectRow(2);
  EXPECT_EQ(2, answer.warnings());
  EXPECT_NE(u"2001"_s, model->Value(2, u"year"_s));

}

// Applying a field to thousands of files must not take noticeable time.
TEST_F(TagTableEditorTest, FieldsWithManyFiles) {

  constexpr int kFiles = 5000;
  SongList songs;
  for (int i = 0; i < kFiles; ++i) {
    Song song(Song::Source::LocalFile);
    song.set_url(QUrl::fromLocalFile(dir_.filePath(u"%1.mp3"_s.arg(i))));
    song.set_basefilename(u"%1.mp3"_s.arg(i));
    song.set_filetype(Song::FileType::MPEG);
    song.set_valid(true);
    song.set_title(u"Title %1"_s.arg(i));
    song.set_artist(u"Artist %1"_s.arg(i % 700));
    songs << song;
  }
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  TagTableEditorTestAccess::ShowSongs(editor, songs);
  editor.show();
  QTableView *table = editor.findChild<QTableView*>();
  TagTableModel *model = Model(&editor);
  QElapsedTimer timer;
  const auto measure = [&timer](const char *name) {
    const qint64 elapsed = timer.restart();
    std::cout << name << ": " << elapsed << " ms" << std::endl;
    EXPECT_LT(elapsed, 5000) << name;
  };
  timer.start();
  table->selectAll();
  measure("select all");
  QComboBox *album = TagTableEditorTestAccess::FieldCombo(editor, u"album"_s);
  album->setEditText(u"Album"_s);
  measure("type");
  QTest::keyClick(album, Qt::Key_Return);
  measure("apply");
  EXPECT_EQ(kFiles, model->ModifiedCount());
  EXPECT_EQ(1, model->undo_stack()->index());
  timer.restart();
  model->undo_stack()->undo();
  measure("undo");
  EXPECT_FALSE(model->HasChanges());
  model->undo_stack()->redo();
  timer.restart();
  table->sortByColumn(TagTableModel::Column_Album, Qt::AscendingOrder);
  album->setEditText(u"Other album"_s);
  QTest::keyClick(album, Qt::Key_Return);
  measure("apply sorted");
  EXPECT_EQ(u"Other album"_s, model->Value(kFiles - 1, u"album"_s));
  timer.restart();
  model->DiscardChanges();
  measure("discard");
  EXPECT_FALSE(model->HasChanges());

}

// Every field is found as a change, and only when its value is different.
TEST(TagTableModelTest, IsModified) {

  Song song;
  song.set_url(QUrl::fromLocalFile(u"/music/a.flac"_s));
  song.set_filetype(Song::FileType::FLAC);
  song.set_rating(-1.0F);
  song.set_track(-1);
  TagTableModel model;
  model.SetSongs(SongList() << song);
  const QStringList fields = TagTableModel::EditableFields();
  for (const QString &field : fields) {
    SCOPED_TRACE(field.toStdString());
    model.ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, field, field == "compilation"_L1 ? u"1"_s : u"3"_s}, u"test"_s);
    EXPECT_TRUE(model.IsFieldModified(0, field));
    EXPECT_TRUE(model.IsModified(0));
    if (field != "filename"_L1) {
      model.ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, field, QString()}, u"test"_s);
      EXPECT_FALSE(model.IsModified(0));
    }
    model.DiscardChanges();
    EXPECT_FALSE(model.IsModified(0));
  }

}

// One file is opened in the compact view, several files as a table, and the view can be changed with changes which are not saved.
TEST_F(TagTableEditorTest, CompactView) {

  SongList songs;
  for (int i = 0; i < 3; ++i) songs << ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, u"%1.mp3"_s.arg(i)));
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  editor.show();
  QTableView *table = editor.findChild<QTableView*>();
  table->sortByColumn(-1, Qt::AscendingOrder);
  table->selectAll();
  TagTableModel *model = Model(&editor);
  QAction *action_compact = editor.findChild<QAction*>(u"action_compact"_s);
  QPushButton *button_previous = editor.findChild<QPushButton*>(u"button_previous"_s);
  QPushButton *button_next = editor.findChild<QPushButton*>(u"button_next"_s);
  ASSERT_NE(nullptr, action_compact);
  EXPECT_FALSE(TagTableEditorTestAccess::IsCompact(editor));
  EXPECT_TRUE(table->isVisible());
  EXPECT_FALSE(button_next->isVisible());

  editor.resize(1100, 700);
  // What was typed for all files is applied to all of them before only one is shown.
  QComboBox *title = TagTableEditorTestAccess::FieldCombo(editor, u"title"_s);
  QComboBox *year = TagTableEditorTestAccess::FieldCombo(editor, u"year"_s);
  title->setEditText(u"All"_s);
  action_compact->trigger();
  ASSERT_TRUE(TagTableEditorTestAccess::IsCompact(editor));
  for (int row = 0; row < 3; ++row) EXPECT_EQ(u"All"_s, model->Value(row, u"title"_s));
  EXPECT_FALSE(table->isVisible());
  EXPECT_TRUE(button_previous->isVisible());
  EXPECT_EQ(1, table->selectionModel()->selectedRows().count());
  EXPECT_TRUE(editor.windowTitle().contains(u".mp3"_s));

  table->selectRow(0);
  EXPECT_FALSE(button_previous->isEnabled());
  ASSERT_TRUE(button_next->isEnabled());
  title->setEditText(u"First"_s);
  button_next->click();
  EXPECT_EQ(u"First"_s, model->Value(0, u"title"_s));
  EXPECT_EQ(u"All"_s, title->currentText());
  EXPECT_TRUE(editor.windowTitle().contains(u"1.mp3"_s));
  EXPECT_TRUE(button_previous->isEnabled());
  button_next->click();
  EXPECT_FALSE(button_next->isEnabled());
  EXPECT_TRUE(editor.windowTitle().contains(u"2.mp3"_s));

  // A text which can't be used is not lost with another file or the other view.
  {
    MessageBoxAnswer answer(QMessageBox::Yes);
    year->setEditText(u"no year"_s);
    button_previous->click();
    EXPECT_EQ(1, answer.warnings());
    action_compact->trigger();
    EXPECT_EQ(2, answer.warnings());
  }
  EXPECT_TRUE(TagTableEditorTestAccess::IsCompact(editor));
  EXPECT_TRUE(editor.windowTitle().contains(u"2.mp3"_s));
  EXPECT_EQ(u"no year"_s, year->currentText());
  year->setEditText(u"2002"_s);

  action_compact->trigger();
  EXPECT_FALSE(TagTableEditorTestAccess::IsCompact(editor));
  EXPECT_TRUE(table->isVisible());
  EXPECT_EQ(QSize(1100, 700), editor.size());
  EXPECT_EQ(u"2002"_s, model->Value(2, u"year"_s));
  EXPECT_EQ(3, model->ModifiedCount());
  EXPECT_EQ(3, model->undo_stack()->index());

  // All changes are saved in the compact view too.
  action_compact->trigger();
  SaveAndWait(&editor);
  EXPECT_EQ(u"First"_s, ReadSong(songs.at(0).url().toLocalFile()).title());
  EXPECT_EQ(2002, ReadSong(songs.at(2).url().toLocalFile()).year());

  ASSERT_TRUE(editor.SetSongs(SongList() << songs.at(1)));
  EXPECT_TRUE(TagTableEditorTestAccess::IsCompact(editor));
  EXPECT_FALSE(button_previous->isEnabled());
  EXPECT_FALSE(button_next->isEnabled());
  // Again while the table is hidden, also when the window was closed.
  for (const bool close : {false, true}) {
    if (close) editor.close();
    ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(songs.at(0).url().toLocalFile())));
    editor.show();
    EXPECT_TRUE(TagTableEditorTestAccess::IsCompact(editor));
    EXPECT_EQ(u"First"_s, title->currentText());
    EXPECT_TRUE(title->isEnabled());
    EXPECT_TRUE(editor.windowTitle().contains(u"0.mp3"_s));
  }
  {
    TagTableEditor new_editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(new_editor.SetSongs(SongList() << ReadSong(songs.at(0).url().toLocalFile())));
    new_editor.show();
    EXPECT_EQ(u"First"_s, TagTableEditorTestAccess::FieldCombo(new_editor, u"title"_s)->currentText());
  }
  ASSERT_TRUE(editor.SetSongs(songs));
  EXPECT_FALSE(TagTableEditorTestAccess::IsCompact(editor));

}

// Scrolling over a field or pressing an arrow key there must not choose another value, like the one which clears the field.
TEST_F(TagTableEditorTest, FieldsKeepValueWhenScrolling) {

  SongList songs;
  for (int i = 0; i < 2; ++i) songs << ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, u"%1.mp3"_s.arg(i)));
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  TagTableModel *model = Model(&editor);
  Change(&editor, 0, u"album"_s, u"Album A"_s);
  Change(&editor, 1, u"album"_s, u"Album A"_s);
  editor.findChild<QTableView*>()->selectAll();
  editor.show();
  editor.activateWindow();
  ASSERT_TRUE(QTest::qWaitForWindowActive(&editor));

  QComboBox *combo = TagTableEditorTestAccess::FieldCombo(editor, u"album"_s);
  EXPECT_EQ(u"Album A"_s, combo->currentText());
  const auto expect_unchanged = [&]() {
    QCoreApplication::processEvents();
    EXPECT_EQ(u"Album A"_s, combo->currentText());
    EXPECT_EQ(u"Album A"_s, model->Value(0, u"album"_s));
    EXPECT_EQ(u"Album A"_s, model->Value(1, u"album"_s));
  };

  combo->setFocus();
  for (const int delta : {120, -120}) {
    const QPointF pos(combo->rect().center());
    QWheelEvent wheel_event(pos, combo->mapToGlobal(pos), QPoint(), QPoint(0, delta), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(combo, &wheel_event);
    expect_unchanged();
  }

  // The keys show the list, with the current value selected.
  for (const Qt::Key key : {Qt::Key_Down, Qt::Key_Up, Qt::Key_PageDown, Qt::Key_PageUp}) {
    QTest::keyClick(combo, key);
    EXPECT_TRUE(combo->view()->isVisible());
    EXPECT_EQ(u"Album A"_s, combo->view()->currentIndex().data().toString());
    combo->hidePopup();
    expect_unchanged();
  }

  // The rest of the previous value is not added to a shorter one.
  combo->setFocus();
  combo->lineEdit()->selectAll();
  QTest::keyClicks(combo, u"Album"_s);
  QTest::keyClick(combo, Qt::Key_Return);
  EXPECT_TRUE(QTest::qWaitFor([model]() { return model->Value(0, u"album"_s) == u"Album"_s; }));
  EXPECT_EQ(u"Album"_s, model->Value(1, u"album"_s));

}

// The editor of the genre has room for the text and the button in a narrow column.
TEST_F(TagTableEditorTest, GenreCellInNarrowColumn) {

  SongList songs;
  // A single file is shown without the table.
  for (int i = 0; i < 2; ++i) songs << ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, u"%1.mp3"_s.arg(i)));
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  editor.resize(1200, 600);
  editor.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&editor));
  QTableView *table = editor.findChild<QTableView*>();
  table->setColumnWidth(TagTableModel::Column_Genre, 30);
  // Also a genre which is much too long for one.
  const QStringList genres = QStringList() << u"Rock"_s << QString(5000, u'x');
  for (const QString &genre : genres) {
    Change(&editor, 0, u"genre"_s, genre);
    const QModelIndex idx = table->model()->index(0, TagTableModel::Column_Genre);
    table->scrollTo(idx);
    table->setCurrentIndex(idx);
    table->edit(idx);
    QCoreApplication::processEvents();
    QLineEdit *line_edit = nullptr;
    for (QLineEdit *e : table->viewport()->findChildren<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly)) {
      if (!e->isHidden()) line_edit = e;
    }
    ASSERT_NE(line_edit, nullptr);
    EXPECT_EQ(genre, line_edit->text());
    EXPECT_GT(line_edit->width(), 100);
    EXPECT_TRUE(table->viewport()->rect().contains(line_edit->geometry()));
    QTest::keyClick(line_edit, Qt::Key_Escape);
    QCoreApplication::processEvents();
  }

}

TEST(TagTableModelTest, ValueFromText) {

  EXPECT_EQ(u"1"_s, TagTableModel::ValueFromText(u"compilation"_s, u"Yes"_s).value_or(u"error"_s));
  EXPECT_EQ(QString(), TagTableModel::ValueFromText(u"compilation"_s, u"no"_s).value_or(u"error"_s));
  EXPECT_FALSE(TagTableModel::ValueFromText(u"compilation"_s, u"maybe"_s).has_value());
  EXPECT_EQ(u"3.5"_s, TagTableModel::ValueFromText(u"rating"_s, u"3.5"_s).value_or(u"error"_s));
  EXPECT_EQ(u"5"_s, TagTableModel::ValueFromText(u"rating"_s, u"5"_s).value_or(u"error"_s));
  EXPECT_EQ(QString(), TagTableModel::ValueFromText(u"rating"_s, u"0"_s).value_or(u"error"_s));
  EXPECT_FALSE(TagTableModel::ValueFromText(u"rating"_s, u"6"_s).has_value());
  EXPECT_FALSE(TagTableModel::ValueFromText(u"rating"_s, u"good"_s).has_value());
  EXPECT_FALSE(TagTableModel::ValueFromText(u"year"_s, u"abc"_s).has_value());
  EXPECT_EQ(u"1999"_s, TagTableModel::ValueFromText(u"year"_s, u"1999"_s).value_or(u"error"_s));
  EXPECT_EQ(QString(), TagTableModel::ValueFromText(u"year"_s, QString()).value_or(u"error"_s));
  // Numbers always have the same text.
  EXPECT_EQ(u"3"_s, TagTableModel::ValueFromText(u"track"_s, u"03"_s).value_or(u"error"_s));
  EXPECT_EQ(u"2"_s, TagTableModel::ValueFromText(u"disc"_s, u" 02"_s).value_or(u"error"_s));
  EXPECT_EQ(u"120.5"_s, TagTableModel::ValueFromText(u"bpm"_s, u"120,5"_s).value_or(u"error"_s));
  // Every shown rating can be typed again.
  for (int half_stars = 1; half_stars <= 10; ++half_stars) {
    const QString value = TagTableModel::RatingText(static_cast<float>(half_stars) / 10.0F);
    EXPECT_EQ(value, TagTableModel::ValueFromText(u"rating"_s, value).value_or(u"error"_s));
    EXPECT_EQ(value, TagTableModel::ValueFromText(u"rating"_s, TagTableModel::DisplayText(u"rating"_s, value)).value_or(u"error"_s));
  }

}

// Only the last saving is taken back, and only the tags it changed, tags which were changed by something else since are kept.
TEST_F(TagTableEditorTest, UndoLastSaveKeepsOtherChanges) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.flac"_s, u"b.flac"_s);
  const QString old_title = ReadSong(file_a).title();
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a) << ReadSong(file_b)));
  TagTableModel *model = Model(&editor);

  Change(&editor, 0, u"album"_s, u"First save"_s);
  SaveAndWait(&editor);
  Change(&editor, 0, u"title"_s, u"Saved title"_s);
  Change(&editor, 0, u"artist"_s, u"Saved artist"_s);
  Change(&editor, 1, u"title"_s, u"Saved title B"_s);
  SaveAndWait(&editor);

  QMap<QString, QStringList> properties = ReadProperties(file_a);
  properties.insert(u"ARTIST"_s, QStringList() << u"Other artist"_s);
  properties.insert(u"ISRC"_s, QStringList() << u"DEA620900001"_s);
  WriteProperties(file_a, properties);

  // Changes which are not saved are kept too, also when they are for a field which is taken back.
  Change(&editor, 1, u"title"_s, u"Unsaved title B"_s);
  Change(&editor, 1, u"comment"_s, u"Unsaved comment B"_s);

  {
    MessageBoxAnswer answer(QMessageBox::Yes);
    UndoLastSaveAndWait(&editor);
    EXPECT_EQ(1, answer.warnings());
  }
  const QMap<QString, QStringList> restored = ReadProperties(file_a);
  EXPECT_EQ(QStringList() << old_title, restored.value(u"TITLE"_s));
  EXPECT_EQ(QStringList() << u"Other artist"_s, restored.value(u"ARTIST"_s));
  EXPECT_EQ(QStringList() << u"DEA620900001"_s, restored.value(u"ISRC"_s));
  EXPECT_EQ(QStringList() << u"First save"_s, restored.value(u"ALBUM"_s));
  EXPECT_EQ(u"Other artist"_s, model->Value(0, u"artist"_s));
  EXPECT_EQ(u"Unsaved title B"_s, model->Value(1, u"title"_s));
  EXPECT_EQ(u"Unsaved comment B"_s, model->Value(1, u"comment"_s));
  EXPECT_TRUE(model->IsFieldModified(1, u"title"_s));
  EXPECT_FALSE(model->IsChangedInFile(1));
  EXPECT_EQ(old_title, ReadSong(file_b).title());

  // The artist is kept for another try, which works when the file has the saved value again.
  ASSERT_TRUE(TagTableEditorTestAccess::CanUndoLastSave(editor));
  properties = ReadProperties(file_a);
  properties.insert(u"ARTIST"_s, QStringList() << u"Saved artist"_s);
  WriteProperties(file_a, properties);
  MessageBoxAnswer answer(QMessageBox::Yes);
  UndoLastSaveAndWait(&editor);
  EXPECT_EQ(0, answer.warnings());
  EXPECT_NE(u"Saved artist"_s, ReadSong(file_a).artist());
  EXPECT_FALSE(TagTableEditorTestAccess::CanUndoLastSave(editor));

}

TEST_F(TagTableEditorTest, UndoLastSaveRenamesBack) {

  const QStringList names = QStringList() << u"a"_s << u"b"_s << u"c"_s << u"d"_s << u"e"_s;
  SongList songs;
  for (const QString &name : names) songs << ReadSong(CopyResource(u":/audio/strawberry.mp3"_s, name + u".mp3"_s));
  const QString old_title = songs.first().title();
  const auto path = [this](const QString &name) { return dir_.filePath(name + u".mp3"_s); };

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(songs));
  TagTableModel *model = Model(&editor);
  for (int row = 0; row < names.count(); ++row) {
    Change(&editor, row, u"filename"_s, names.at(row) + u"2"_s);
    // The first is only renamed.
    if (row > 0) Change(&editor, row, u"title"_s, u"Title "_s + names.at(row));
  }
  SaveAndWait(&editor);
  for (const QString &name : names) {
    ASSERT_TRUE(QFile::exists(path(name + u"2"_s)));
    ASSERT_FALSE(QFile::exists(path(name)));
  }

  // The previous name of b is used by another file, c was moved, and d is a link to nothing now.
  {
    QFile file(path(u"b"_s));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("other");
  }
  ASSERT_TRUE(QFile::rename(path(u"c2"_s), path(u"moved"_s)));
#ifdef Q_OS_UNIX
  ASSERT_TRUE(QFile::link(dir_.filePath(u"missing"_s), path(u"d"_s)));
#endif

  QList<QUrl> old_urls;
  SongList saved_songs;
  QObject::connect(&editor, &TagTableEditor::SongsSaved, &editor, [&old_urls, &saved_songs](const QList<QUrl> &u, const SongList &s) {
    old_urls = u;
    saved_songs = s;
  });
  {
    MessageBoxAnswer answer(QMessageBox::Yes);
    UndoLastSaveAndWait(&editor);
    EXPECT_EQ(1, answer.warnings());
  }
  EXPECT_TRUE(QFile::exists(path(u"a"_s)));
  EXPECT_FALSE(QFile::exists(path(u"a2"_s)));
  EXPECT_TRUE(QFile::exists(path(u"e"_s)));
  EXPECT_FALSE(QFile::exists(path(u"e2"_s)));
  EXPECT_EQ(old_title, ReadSong(path(u"e"_s)).title());
  // The tags of b are taken back, the other file is not replaced.
  EXPECT_EQ(QFileInfo(path(u"b"_s)).size(), 5);
  EXPECT_EQ(old_title, ReadSong(path(u"b2"_s)).title());
  EXPECT_EQ(u"Title c"_s, ReadSong(path(u"moved"_s)).title());
  EXPECT_FALSE(QFile::exists(path(u"c"_s)));
#ifdef Q_OS_UNIX
  EXPECT_TRUE(QFile::exists(path(u"d2"_s)));
  EXPECT_TRUE(QFileInfo(path(u"d"_s)).isSymLink());
  EXPECT_FALSE(QFile::exists(dir_.filePath(u"missing"_s)));
#endif
  EXPECT_EQ(u"a"_s, model->Value(0, u"filename"_s));
  EXPECT_EQ(u"b2"_s, model->Value(1, u"filename"_s));
  EXPECT_EQ(u"e"_s, model->Value(4, u"filename"_s));
  EXPECT_FALSE(model->HasChanges());
  ASSERT_EQ(4, saved_songs.count());
  EXPECT_EQ(QUrl::fromLocalFile(path(u"a2"_s)), old_urls.first());
  EXPECT_EQ(QUrl::fromLocalFile(path(u"a"_s)), saved_songs.first().url());

  // What is left works when the reason is gone.
  ASSERT_TRUE(TagTableEditorTestAccess::CanUndoLastSave(editor));
  ASSERT_TRUE(QFile::remove(path(u"b"_s)));
#ifdef Q_OS_UNIX
  ASSERT_TRUE(QFile::remove(path(u"d"_s)));
#endif
  ASSERT_TRUE(QFile::rename(path(u"moved"_s), path(u"c2"_s)));
  MessageBoxAnswer answer(QMessageBox::Yes);
  UndoLastSaveAndWait(&editor);
  EXPECT_EQ(0, answer.warnings());
  for (const QString &name : names) {
    EXPECT_TRUE(QFile::exists(path(name))) << name.toStdString();
    EXPECT_FALSE(QFile::exists(path(name + u"2"_s))) << name.toStdString();
    EXPECT_EQ(old_title, ReadSong(path(name)).title());
  }
  EXPECT_FALSE(TagTableEditorTestAccess::CanUndoLastSave(editor));

}

// The names of two files were swapped by something else after saving, neither the tags nor the names are changed then.
TEST_F(TagTableEditorTest, UndoLastSaveSwappedFiles) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.mp3"_s, u"b.mp3"_s);
  const QString file_c = CopyResource(u":/audio/strawberry.mp3"_s, u"c.mp3"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a) << ReadSong(file_b) << ReadSong(file_c)));
  Change(&editor, 0, u"filename"_s, u"a2"_s);
  Change(&editor, 0, u"genre"_s, u"Same genre"_s);
  Change(&editor, 0, u"comment"_s, QString(3000, u'a'));
  Change(&editor, 1, u"filename"_s, u"b2"_s);
  Change(&editor, 1, u"genre"_s, u"Same genre"_s);
  Change(&editor, 2, u"genre"_s, u"Same genre"_s);
  SaveAndWait(&editor);
  const QString file_a2 = dir_.filePath(u"a2.mp3"_s);
  const QString file_b2 = dir_.filePath(u"b2.mp3"_s);
  ASSERT_TRUE(QFile::rename(file_a2, dir_.filePath(u"tmp.mp3"_s)));
  ASSERT_TRUE(QFile::rename(file_b2, file_a2));
  ASSERT_TRUE(QFile::rename(dir_.filePath(u"tmp.mp3"_s), file_b2));
  // Another recording has the name of the third file.
  ASSERT_TRUE(QFile::remove(file_c));
  CopyResource(u":/audio/strawberry.wav"_s, u"c.mp3"_s);
  const auto data = [](const QString &filename) {
    QFile file(filename);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
  };
  const QByteArray data_a2 = data(file_a2);
  const QByteArray data_b2 = data(file_b2);
  const QByteArray data_c = data(file_c);

  MessageBoxAnswer answer(QMessageBox::Yes);
  UndoLastSaveAndWait(&editor);
  EXPECT_EQ(1, answer.warnings());
  EXPECT_EQ(data_a2, data(file_a2));
  EXPECT_EQ(data_b2, data(file_b2));
  EXPECT_EQ(data_c, data(file_c));
  EXPECT_FALSE(QFile::exists(file_a));
  EXPECT_FALSE(QFile::exists(file_b));

}

// Only the files which were saved are taken back, and a file which can't be written keeps its tags and its name.
TEST_F(TagTableEditorTest, UndoLastSaveAfterErrors) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.flac"_s, u"b.flac"_s);
  const QString old_title = ReadSong(file_a).title();
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a) << ReadSong(file_b)));
  TagTableModel *model = Model(&editor);
  Change(&editor, 0, u"title"_s, u"Title A"_s);
  Change(&editor, 0, u"filename"_s, u"a2"_s);
  Change(&editor, 1, u"title"_s, u"Title B"_s);

  const QString hidden_b = dir_.filePath(u"hidden"_s);
  ASSERT_TRUE(QFile::rename(file_b, hidden_b));
  {
    MessageBoxAnswer answer(QMessageBox::Yes);
    SaveAndWait(&editor);
    EXPECT_EQ(1, answer.warnings());
  }
  ASSERT_TRUE(QFile::rename(hidden_b, file_b));
  ASSERT_TRUE(model->IsModified(1));

  // The tags of a file which can't be read or written now are not changed, and it's not renamed.
  const QString file_a2 = dir_.filePath(u"a2.mp3"_s);
  const QString hidden_a = dir_.filePath(u"hidden_a"_s);
  ASSERT_TRUE(QFile::rename(file_a2, hidden_a));
  {
    QFile file(file_a2);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("not audio");
  }
  {
    MessageBoxAnswer answer(QMessageBox::Yes);
    UndoLastSaveAndWait(&editor);
    EXPECT_EQ(1, answer.warnings());
  }
  EXPECT_EQ(9, QFileInfo(file_a2).size());
  EXPECT_FALSE(QFile::exists(file_a));

  ASSERT_TRUE(QFile::remove(file_a2));
  ASSERT_TRUE(QFile::rename(hidden_a, file_a2));
  ASSERT_TRUE(TagTableEditorTestAccess::CanUndoLastSave(editor));
  MessageBoxAnswer answer(QMessageBox::Yes);
  UndoLastSaveAndWait(&editor);
  EXPECT_EQ(0, answer.warnings());
  EXPECT_EQ(old_title, ReadSong(file_a).title());
  EXPECT_EQ(old_title, ReadSong(file_b).title());
  // The file which was not saved keeps its change.
  EXPECT_EQ(u"Title B"_s, model->Value(1, u"title"_s));
  EXPECT_TRUE(model->IsModified(1));

}

// The last saving can be taken back as long as the files are open, also when the window was closed and opened again with them.
TEST_F(TagTableEditorTest, UndoLastSaveOnlyForOpenFiles) {

  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"a.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.asf"_s, u"b.asf"_s);
  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a)));
  editor.show();
  Change(&editor, 0, u"title"_s, u"New title"_s);
  SaveAndWait(&editor);
  EXPECT_TRUE(TagTableEditorTestAccess::CanUndoLastSave(editor));
  editor.close();
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_a)));
  EXPECT_TRUE(TagTableEditorTestAccess::CanUndoLastSave(editor));
  ASSERT_TRUE(editor.SetSongs(SongList() << ReadSong(file_b)));
  EXPECT_FALSE(TagTableEditorTestAccess::CanUndoLastSave(editor));

  // Also for ASF files, together with a new name.
  const QString old_title = ReadSong(file_b).title();
  Change(&editor, 0, u"filename"_s, u"b2"_s);
  Change(&editor, 0, u"title"_s, u"New title"_s);
  SaveAndWait(&editor);
  EXPECT_FALSE(QFile::exists(file_b));
  EXPECT_TRUE(TagTableEditorTestAccess::CanUndoLastSave(editor));
  UndoLastSaveAndWait(&editor);
  EXPECT_EQ(old_title, ReadSong(file_b).title());

}

}  // namespace

TEST_F(TagTableEditorTest, AudioFilesInFolder) {

  ASSERT_TRUE(QDir(dir_.path()).mkpath(u"sub/deeper"_s));
  for (const QString &name : {u"10 b.mp3"_s, u"2 a.MP3"_s, u"cover.jpg"_s, u"notes.txt"_s, u"sub/1 c.flac"_s, u"sub/deeper/x.ogg"_s}) {
    QFile file(dir_.filePath(name));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  }
  const QString d = dir_.path();
  EXPECT_EQ(TagTableEditor::AudioFilesInFolder(d, true, 100), QStringList() << d + u"/2 a.MP3"_s << d + u"/10 b.mp3"_s << d + u"/sub/1 c.flac"_s << d + u"/sub/deeper/x.ogg"_s);
  EXPECT_EQ(TagTableEditor::AudioFilesInFolder(d, false, 100), QStringList() << d + u"/2 a.MP3"_s << d + u"/10 b.mp3"_s);
  EXPECT_EQ(TagTableEditor::AudioFilesInFolder(d, true, 2).count(), 2);

}

TEST_F(TagTableEditorTest, OpenFolderAndCreatePlaylist) {

  ASSERT_TRUE(QDir(dir_.path()).mkpath(u"Album"_s));
  const QString file_a = CopyResource(u":/audio/strawberry.mp3"_s, u"Album/01 a.mp3"_s);
  const QString file_b = CopyResource(u":/audio/strawberry.flac"_s, u"Album/02 b.flac"_s);
  // A file which TagLib can't read is left out, like an Ogg file without Ogg pages.
  QFile broken(dir_.filePath(u"Album/03 broken.ogg"_s));
  ASSERT_TRUE(broken.open(QIODevice::WriteOnly));
  broken.write("no audio");
  broken.close();

  TagTableEditor editor(nullptr, tagger_client_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
  bool folder_opened = false;
  QObject::connect(&editor, &TagTableEditor::FolderOpened, &editor, [&folder_opened]() { folder_opened = true; });
  ASSERT_TRUE(editor.OpenFolder(dir_.filePath(u"Album"_s), true));
  EXPECT_TRUE(folder_opened);
  TagTableModel *model = Model(&editor);
  ASSERT_EQ(model->rowCount(), 2);
  EXPECT_EQ(model->entry(0).original.url().toLocalFile(), file_a);
  EXPECT_EQ(model->entry(1).original.url().toLocalFile(), file_b);
  EXPECT_TRUE(editor.windowTitle().contains(u"Album"_s));

  // The tags of a file which is not in the collection can be saved.
  model->ApplyChanges(QList<TagTableModel::Change>() << TagTableModel::Change{0, u"title"_s, u"From folder"_s}, u"test"_s);
  SaveAndWait(&editor);
  EXPECT_EQ(ReadSong(file_a).title(), u"From folder"_s);

  // A new playlist gets all files in the order of the table when none are selected, named after the folder.
  // The sort order of the table is restored from the settings of earlier tests.
  editor.findChild<QTableView*>()->sortByColumn(TagTableModel::Column_Filename, Qt::AscendingOrder);
  editor.findChild<QTableView*>()->clearSelection();
  QList<QUrl> urls;
  QString name;
  QObject::connect(&editor, &TagTableEditor::AddToPlaylist, &editor, [&urls, &name](QMimeData *mimedata) {
    urls = mimedata->urls();
    if (MimeData *strawberry_mimedata = qobject_cast<MimeData*>(mimedata)) name = strawberry_mimedata->name_for_new_playlist_;
    delete mimedata;
  });
  for (QAction *action : editor.findChildren<QAction*>()) {
    if (action->text() == u"New playlist from files"_s) action->trigger();
  }
  ASSERT_EQ(urls.count(), 2);
  EXPECT_EQ(urls.at(0).toLocalFile(), file_a);
  EXPECT_EQ(urls.at(1).toLocalFile(), file_b);
  EXPECT_EQ(name, u"Album"_s);

  // An empty folder doesn't replace the files.
  ASSERT_TRUE(QDir(dir_.path()).mkpath(u"Empty"_s));
  EXPECT_FALSE(editor.OpenFolder(dir_.filePath(u"Empty"_s), true));
  EXPECT_EQ(model->rowCount(), 2);

}
