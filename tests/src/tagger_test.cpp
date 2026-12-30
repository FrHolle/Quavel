/*
 * Strawberry Music Player
 * Copyright 2020-2026, Jonas Kvinge <jonas@jkvinge.net>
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
#include "gmock_include.h"

#include <algorithm>
#include <string>
#include <functional>
#include <initializer_list>
#include <atomic>
#include <utility>

#include <QFile>
#include <QImage>
#include <QDir>
#include <QDataStream>
#include <QColor>
#include <QBuffer>
#include <QPair>
#include <QList>
#include <QByteArray>
#include <QString>
#include <QMap>
#include <QStringList>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QCryptographicHash>
#include <QThread>
#include <QEventLoop>
#include <QSemaphore>
#include <QTest>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QCoreApplication>

#ifdef Q_OS_UNIX
#  include <csignal>
#  include <sys/resource.h>
#endif

#include <taglib/tstring.h>
#include <taglib/fileref.h>
#include <taglib/asffile.h>
#include <taglib/asftag.h>
#include <taglib/asfattribute.h>
#include <taglib/mpegfile.h>
#include <taglib/mp4file.h>
#include <taglib/mp4tag.h>
#include <taglib/mp4item.h>
#include <taglib/id3v1tag.h>
#include <taglib/id3v2tag.h>
#include <taglib/id3v2header.h>
#include <taglib/popularimeterframe.h>
#include <taglib/textidentificationframe.h>
#include <taglib/unsynchronizedlyricsframe.h>
#include <taglib/commentsframe.h>
#include <taglib/unsynchronizedlyricsframe.h>
#include <taglib/uniquefileidentifierframe.h>
#include <taglib/flacfile.h>
#include <taglib/xiphcomment.h>
#include <taglib/wavpackfile.h>
#include <taglib/wavfile.h>
#include <taglib/trueaudiofile.h>
#include <taglib/infotag.h>
#include <taglib/apetag.h>
#include <taglib/apeitem.h>
#include <taglib/apefooter.h>
#include <taglib/attachedpictureframe.h>
#include <taglib/flacpicture.h>
#include <taglib/vorbisfile.h>
#include <taglib/opusfile.h>
#include <taglib/fileref.h>
#include <taglib/tpropertymap.h>
#ifdef HAVE_TAGLIB_DSFFILE
#  include <taglib/dsffile.h>
#endif
#ifdef HAVE_TAGLIB_DSDIFFFILE
#  include <taglib/dsdifffile.h>
#endif

#include "constants/timeconstants.h"
#include "core/logging.h"
#include "core/song.h"
#include "tagger/taggerclient.h"
#include "tagger/taggertaglib.h"

#include "test_utils.h"

using std::make_shared;
using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=non-pod-global-static

namespace {

// For opening files with TagLib directly, to create or check tags the tag reader doesn't write itself.
#ifdef Q_OS_WIN32
std::wstring TagLibFileName(const QString &filename) { return filename.toStdWString(); }
#else
QByteArray TagLibFileName(const QString &filename) { return QFile::encodeName(filename); }
#endif

class TaggerTest : public ::testing::Test {
 protected:

  void TearDown() override {
    // The tagger is deleted directly, deleteLater() would post the deletion to the stopped thread, and it would never be deleted.
    // The thread is stopped first, so the tagger is not processing requests when it's deleted, it's back in this thread if it exited.
    tagger_client_thread_->exit();
    const bool thread_finished = tagger_client_thread_->wait(5000);
    EXPECT_TRUE(thread_finished);
    if (!thread_finished) return;
    delete tagger_client_;
    tagger_client_ = nullptr;
    delete tagger_client_thread_;
    tagger_client_thread_ = nullptr;
  }

  void SetUp() override {
    tagger_client_ = new TaggerClient();
    tagger_client_thread_ = new QThread();
    tagger_client_->moveToThread(tagger_client_thread_);
    tagger_client_thread_->start();
  }

  static void SetUpTestCase() {
    // Return something from uninteresting mock functions.
    testing::DefaultValue<TagLib::String>::Set("foobarbaz");
  }

  Song ReadSongFromFile(const QString &filename, const Song &song = Song()) const {

    TaggerReadFileReplyPtr reply = tagger_client_->ReadFileAsync(filename, song);

    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReadFileReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();

    return reply->song();

  }

  void TestPlainLyricsInLyricsField(const QString &resource);

  // Exits the tagger, like when Strawberry exits, the tagger is then in this thread.
  bool ExitTaggerClient() const {

    QSignalSpy spy_exit_finished(tagger_client_, &TaggerClient::ExitFinished);
    tagger_client_->ExitAsync();
    // The signal is emitted from the tagger thread, so it can be emitted before QSignalSpy::wait() starts, which then doesn't see it.
    return QTest::qWaitFor([&spy_exit_finished]() { return !spy_exit_finished.isEmpty(); }, 5000) && tagger_client_->thread() == QThread::currentThread();

  }

  TaggerResult WriteSongToFile(const Song &song, const QString &filename) const {

    TaggerReplyPtr reply = tagger_client_->WriteFileAsync(filename, song, SaveTagsOption::Tags, SaveTagCoverData());

    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();

    return reply->result();

  }

  // Checks that a song which is not a compilation keeps the compilation value "0" when it's needed, so it's not read as a compilation because of the artist, and that other files don't get the value.
  void CheckNotCompilationIsKept(const QString &filename, const std::function<QStringList()> &compilation_values, const std::function<void()> &remove_compilation) const {

    // A song which is not a compilation and not by various artists doesn't get a compilation value.
    remove_compilation();
    Song song;
    song.set_title(u"Title"_s);
    ASSERT_TRUE(WriteSongToFile(song, filename).success());
    EXPECT_TRUE(compilation_values().isEmpty());

    song.set_compilation(true);
    ASSERT_TRUE(WriteSongToFile(song, filename).success());
    EXPECT_EQ(QStringList() << u"1"_s, compilation_values());

    // A compilation value the file already has is set to "0" instead of being removed.
    song.set_compilation(false);
    ASSERT_TRUE(WriteSongToFile(song, filename).success());
    EXPECT_EQ(QStringList() << u"0"_s, compilation_values());

    // A song by various artists which is not a compilation gets "0", also when the file doesn't have a compilation value.
    remove_compilation();
    song.set_albumartist(u"Various Artists"_s);
    ASSERT_TRUE(WriteSongToFile(song, filename).success());
    EXPECT_EQ(QStringList() << u"0"_s, compilation_values());
    song = ReadSongFromFile(filename);
    ASSERT_EQ(u"Various Artists"_s, song.albumartist());
    EXPECT_FALSE(song.compilation());

    // Saving the tags again keeps it.
    song.set_title(u"New Title"_s);
    ASSERT_TRUE(WriteSongToFile(song, filename).success());
    EXPECT_EQ(QStringList() << u"0"_s, compilation_values());
    EXPECT_FALSE(ReadSongFromFile(filename).compilation());

    // Without the compilation value, the artist still makes it a compilation.
    remove_compilation();
    EXPECT_TRUE(ReadSongFromFile(filename).compilation());

  }

  // Writes all the tags, reads them, then writes only a title and reads the file again into the song read before, like when a playlist item or the song editor reloads a file.
  void TestRereadingRemovedTags(const QString &resource) const {

    TemporaryResource r(resource);

    {
      Song song;
      song.set_title(u"strawberry title"_s);
      song.set_titlesort(u"strawberry title sort"_s);
      song.set_artist(u"strawberry artist"_s);
      song.set_artistsort(u"strawberry artist sort"_s);
      song.set_album(u"strawberry album"_s);
      song.set_albumsort(u"strawberry album sort"_s);
      song.set_albumartist(u"strawberry album artist"_s);
      song.set_albumartistsort(u"strawberry album artist sort"_s);
      song.set_composer(u"strawberry composer"_s);
      song.set_composersort(u"strawberry composer sort"_s);
      song.set_performer(u"strawberry performer"_s);
      song.set_performersort(u"strawberry performer sort"_s);
      song.set_grouping(u"strawberry grouping"_s);
      song.set_genre(u"strawberry genre"_s);
      song.set_comment(u"strawberry comment"_s);
      song.set_lyrics(u"strawberry lyrics"_s);
      song.set_lyrics_storage_type(Song::StorageType::Tag);
      song.set_track(12);
      song.set_disc(3);
      song.set_year(2019);
      song.set_compilation(true);
      ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
    }

    const Song song = ReadSongFromFile(r.fileName());
    ASSERT_EQ(u"strawberry album artist"_s, song.albumartist());
    ASSERT_EQ(u"strawberry lyrics"_s, song.lyrics());
    ASSERT_TRUE(song.compilation());

    {
      Song song_title_only;
      song_title_only.set_title(u"new title"_s);
      ASSERT_TRUE(WriteSongToFile(song_title_only, r.fileName()).success());
    }

    const Song song_reread = ReadSongFromFile(r.fileName(), song);
    EXPECT_EQ(u"new title"_s, song_reread.title());
    EXPECT_TRUE(song_reread.titlesort().isEmpty());
    EXPECT_TRUE(song_reread.artist().isEmpty());
    EXPECT_TRUE(song_reread.artistsort().isEmpty());
    EXPECT_TRUE(song_reread.album().isEmpty());
    EXPECT_TRUE(song_reread.albumsort().isEmpty());
    EXPECT_TRUE(song_reread.albumartist().isEmpty());
    EXPECT_TRUE(song_reread.albumartistsort().isEmpty());
    EXPECT_TRUE(song_reread.composer().isEmpty());
    EXPECT_TRUE(song_reread.composersort().isEmpty());
    EXPECT_TRUE(song_reread.performer().isEmpty());
    EXPECT_TRUE(song_reread.performersort().isEmpty());
    EXPECT_TRUE(song_reread.grouping().isEmpty());
    EXPECT_TRUE(song_reread.genre().isEmpty());
    EXPECT_TRUE(song_reread.comment().isEmpty());
    EXPECT_TRUE(song_reread.lyrics().isEmpty());
    EXPECT_EQ(Song::StorageType::None, song_reread.lyrics_storage_type());
    EXPECT_EQ(-1, song_reread.track());
    EXPECT_EQ(-1, song_reread.disc());
    EXPECT_EQ(-1, song_reread.year());
    EXPECT_FALSE(song_reread.compilation());

  }

  TaggerResult WriteSyncedLyricsToFile(const QString &synced_lyrics, const QString &filename) const {

    Song song;
    song.set_synced_lyrics(synced_lyrics);
    song.set_synced_lyrics_storage_type(Song::StorageType::Tag);
    return WriteSongToFile(song, filename);

  }

  static QString SHA256SUM(const QString &filename) {
    QFile file(filename);
    if (file.open(QIODevice::ReadOnly)) {
      QByteArray buffer;
      QCryptographicHash hash(QCryptographicHash::Sha256);
      while (file.bytesAvailable() > 0) {
        qint64 bytes_read = std::min(file.bytesAvailable(), 8192LL);
        buffer = file.read(bytes_read);
        if (buffer.isEmpty()) break;
        hash.addData(buffer);
      }
      file.close();
      return QString::fromLatin1(hash.result().toHex());
    }
    return QString();
  }

  void WriteSongPlaycountToFile(const Song &song, const QString &filename) const {

    TaggerReplyPtr reply = tagger_client_->SaveSongPlaycountAsync(filename, song.playcount());
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();

  }

  TaggerResult SaveLyricsToFile(const QString &lyrics, const QString &filename) const {

    TaggerReplyPtr reply = tagger_client_->SaveSongLyricsAsync(filename, lyrics);
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();

    return reply->result();

  }

  TaggerResult SaveSyncedLyricsToFile(const QString &synced_lyrics, const QString &filename) const {

    TaggerReplyPtr reply = tagger_client_->SaveSongSyncedLyricsAsync(filename, synced_lyrics);
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();

    return reply->result();

  }

  // Saves, overwrites and clears the lyrics, and checks that the other tags are not changed.
  void TestSaveLyrics(const QString &filename) const {

    {
      Song song;
      song.set_title(u"strawberry title"_s);
      song.set_artist(u"strawberry artist"_s);
      EXPECT_TRUE(WriteSongToFile(song, filename).success());
    }

    EXPECT_TRUE(SaveLyricsToFile(u"strawberry lyrics"_s, filename).success());
    {
      const Song song = ReadSongFromFile(filename);
      EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
      EXPECT_EQ(Song::StorageType::Tag, song.lyrics_storage_type());
      EXPECT_EQ(u"strawberry title"_s, song.title());
      EXPECT_EQ(u"strawberry artist"_s, song.artist());
    }

    EXPECT_TRUE(SaveLyricsToFile(u"new lyrics"_s, filename).success());
    {
      const Song song = ReadSongFromFile(filename);
      EXPECT_EQ(u"new lyrics"_s, song.lyrics());
      EXPECT_EQ(u"strawberry title"_s, song.title());
      EXPECT_EQ(u"strawberry artist"_s, song.artist());
    }

    EXPECT_TRUE(SaveLyricsToFile(QString(), filename).success());
    {
      const Song song = ReadSongFromFile(filename);
      EXPECT_TRUE(song.lyrics().isEmpty());
      EXPECT_EQ(u"strawberry title"_s, song.title());
    }

  }

  // Saves, overwrites and clears the synchronized lyrics, and checks that the plain lyrics are not changed.
  void TestSaveSyncedLyrics(const QString &filename) const {

    EXPECT_TRUE(SaveLyricsToFile(u"strawberry lyrics"_s, filename).success());

    EXPECT_TRUE(SaveSyncedLyricsToFile(u"[00:01.00]Line one\n[00:02.50]Line two"_s, filename).success());
    {
      const Song song = ReadSongFromFile(filename);
      EXPECT_EQ(u"[00:01.00]Line one\n[00:02.50]Line two"_s, song.synced_lyrics());
      EXPECT_EQ(Song::StorageType::Tag, song.synced_lyrics_storage_type());
      EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    }

    EXPECT_TRUE(SaveSyncedLyricsToFile(u"[00:03.00]New line"_s, filename).success());
    {
      const Song song = ReadSongFromFile(filename);
      EXPECT_EQ(u"[00:03.00]New line"_s, song.synced_lyrics());
      EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    }

    EXPECT_TRUE(SaveSyncedLyricsToFile(QString(), filename).success());
    {
      const Song song = ReadSongFromFile(filename);
      EXPECT_TRUE(song.synced_lyrics().isEmpty());
      EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    }

  }

  void WriteSongRatingToFile(const Song &song, const QString &filename) const {

    TaggerReplyPtr reply = tagger_client_->SaveSongRatingAsync(filename, song.rating());
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();

  }

  QImage ReadCoverFromFile(const QString &filename) const {

    TaggerLoadCoverImageReplyPtr reply = tagger_client_->LoadCoverImageAsync(filename);
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerLoadCoverImageReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();

    return reply->image();

  }

  TaggerResult WriteCoverToFile(const QString &filename, const SaveTagCoverData &save_tag_cover_data) const {

    TaggerReplyPtr reply = tagger_client_->SaveCoverAsync(filename, save_tag_cover_data);
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();

    return reply->result();

  }

  QThread *tagger_client_thread_ = nullptr;
  TaggerClient *tagger_client_ = nullptr;

};

TEST_F(TaggerTest, TestFLACAudioFileTagging) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  QString sha256sum_notags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_notags.isEmpty());

  { // Compare files
    QByteArray orig_file_data;
    QByteArray temp_file_data;
    {
      QFile orig_file(u":/audio/strawberry.flac"_s);
      EXPECT_TRUE(orig_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(orig_file.isOpen());
      orig_file_data = orig_file.readAll();
      orig_file.close();
    }

    {
      QFile temp_file(r.fileName());
      EXPECT_TRUE(temp_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(temp_file.isOpen());
      temp_file_data = temp_file.readAll();
      temp_file.close();
    }

    EXPECT_TRUE(!orig_file_data.isEmpty());
    EXPECT_TRUE(!temp_file_data.isEmpty());
    EXPECT_TRUE(orig_file_data == temp_file_data);

  }

  Song orig_song = ReadSongFromFile(r.fileName());

  {  // Write tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_titlesort(u"strawberry title sort"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_artistsort(u"strawberry artist sort"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumsort(u"strawberry album sort"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_albumartistsort(u"strawberry album artist sort"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_composersort(u"strawberry composer sort"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_performersort(u"strawberry performer sort"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  // Read new checksum
  QString sha256sum_tags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_tags.isEmpty());

  { // Read tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry title sort"_s, song.titlesort());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry artist sort"_s, song.artistsort());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album sort"_s, song.albumsort());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry album artist sort"_s, song.albumartistsort());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry composer sort"_s, song.composersort());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry performer sort"_s, song.performersort());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Write new tags
    Song song;
    song.set_title(u"new title"_s);
    song.set_titlesort(u"new title sort"_s);
    song.set_artist(u"new artist"_s);
    song.set_artistsort(u"new artist sort"_s);
    song.set_album(u"new album"_s);
    song.set_albumsort(u"new album sort"_s);
    song.set_albumartist(u"new album artist"_s);
    song.set_albumartistsort(u"new album artist sort"_s);
    song.set_composer(u"new composer"_s);
    song.set_composersort(u"new composer sort"_s);
    song.set_performer(u"new performer"_s);
    song.set_performersort(u"new performer sort"_s);
    song.set_grouping(u"new grouping"_s);
    song.set_genre(u"new genre"_s);
    song.set_comment(u"new comment"_s);
    song.set_lyrics(u"new lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(21);
    song.set_disc(4321);
    song.set_year(9102);
    song.set_originalyear(9102);
    WriteSongToFile(song, r.fileName());
  }

  { // Read new tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"new title"_s, song.title());
    EXPECT_EQ(u"new title sort"_s, song.titlesort());
    EXPECT_EQ(u"new artist"_s, song.artist());
    EXPECT_EQ(u"new artist sort"_s, song.artistsort());
    EXPECT_EQ(u"new album"_s, song.album());
    EXPECT_EQ(u"new album sort"_s, song.albumsort());
    EXPECT_EQ(u"new album artist"_s, song.albumartist());
    EXPECT_EQ(u"new album artist sort"_s, song.albumartistsort());
    EXPECT_EQ(u"new composer"_s, song.composer());
    EXPECT_EQ(u"new composer sort"_s, song.composersort());
    EXPECT_EQ(u"new performer"_s, song.performer());
    EXPECT_EQ(u"new performer sort"_s, song.performersort());
    EXPECT_EQ(u"new grouping"_s, song.grouping());
    EXPECT_EQ(u"new genre"_s, song.genre());
    EXPECT_EQ(u"new comment"_s, song.comment());
    EXPECT_EQ(u"new lyrics"_s, song.lyrics());
    EXPECT_EQ(21, song.track());
    EXPECT_EQ(4321, song.disc());
    EXPECT_EQ(9102, song.year());
    // EXPECT_EQ(9102, song.originalyear());
  }

  { // Write original tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_titlesort(u"strawberry title sort"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_artistsort(u"strawberry artist sort"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumsort(u"strawberry album sort"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_albumartistsort(u"strawberry album artist sort"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_composersort(u"strawberry composer sort"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_performersort(u"strawberry performer sort"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  { // Read original tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry title sort"_s, song.titlesort());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry artist sort"_s, song.artistsort());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album sort"_s, song.albumsort());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry album artist sort"_s, song.albumartistsort());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry composer sort"_s, song.composersort());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry performer sort"_s, song.performersort());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    EXPECT_EQ(sha256sum_tags, sha256sum);
  }

  WriteSongToFile(orig_song, r.fileName());

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    // EXPECT_EQ(sha256sum, sha256sum_notags);
  }

}

TEST_F(TaggerTest, TestWavPackAudioFileTagging) {

  TemporaryResource r(u":/audio/strawberry.wv"_s);

  QString sha256sum_notags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_notags.isEmpty());

  {  // Compare files
    QByteArray orig_file_data;
    QByteArray temp_file_data;
    {
      QFile orig_file(u":/audio/strawberry.wv"_s);
      EXPECT_TRUE(orig_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(orig_file.isOpen());
      orig_file_data = orig_file.readAll();
      orig_file.close();
    }

    {
      QFile temp_file(r.fileName());
      EXPECT_TRUE(temp_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(temp_file.isOpen());
      temp_file_data = temp_file.readAll();
      temp_file.close();
    }

    EXPECT_TRUE(!orig_file_data.isEmpty());
    EXPECT_TRUE(!temp_file_data.isEmpty());
    EXPECT_TRUE(orig_file_data == temp_file_data);

  }

  Song orig_song = ReadSongFromFile(r.fileName());

  { // Write tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  // Read new checksum
  QString sha256sum_tags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_tags.isEmpty());

  { // Read tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Write new tags
    Song song;
    song.set_title(u"new title"_s);
    song.set_artist(u"new artist"_s);
    song.set_album(u"new album"_s);
    song.set_albumartist(u"new album artist"_s);
    song.set_composer(u"new composer"_s);
    song.set_performer(u"new performer"_s);
    song.set_grouping(u"new grouping"_s);
    song.set_genre(u"new genre"_s);
    song.set_comment(u"new comment"_s);
    song.set_lyrics(u"new lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(21);
    song.set_disc(4321);
    song.set_year(9102);
    song.set_originalyear(9102);
    WriteSongToFile(song, r.fileName());
  }

  { // Read new tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"new title"_s, song.title());
    EXPECT_EQ(u"new artist"_s, song.artist());
    EXPECT_EQ(u"new album"_s, song.album());
    EXPECT_EQ(u"new album artist"_s, song.albumartist());
    EXPECT_EQ(u"new composer"_s, song.composer());
    EXPECT_EQ(u"new performer"_s, song.performer());
    EXPECT_EQ(u"new grouping"_s, song.grouping());
    EXPECT_EQ(u"new genre"_s, song.genre());
    EXPECT_EQ(u"new comment"_s, song.comment());
    EXPECT_EQ(u"new lyrics"_s, song.lyrics());
    EXPECT_EQ(21, song.track());
    EXPECT_EQ(4321, song.disc());
    EXPECT_EQ(9102, song.year());
    // EXPECT_EQ(9102, song.originalyear());
  }

  { // Write original tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  { // Read original tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    EXPECT_EQ(sha256sum_tags, sha256sum);
  }

  WriteSongToFile(orig_song, r.fileName());

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    // EXPECT_EQ(sha256sum, sha256sum_notags);
  }

}

TEST_F(TaggerTest, TestOggFLACAudioFileTagging) {

  TemporaryResource r(u":/audio/strawberry.oga"_s);

  QString sha256sum_notags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_notags.isEmpty());

  { // Compare files
    QByteArray orig_file_data;
    QByteArray temp_file_data;
    {
      QFile orig_file(u":/audio/strawberry.oga"_s);
      EXPECT_TRUE(orig_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(orig_file.isOpen());
      orig_file_data = orig_file.readAll();
      orig_file.close();
    }

    {
      QFile temp_file(r.fileName());
      EXPECT_TRUE(temp_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(temp_file.isOpen());
      temp_file_data = temp_file.readAll();
      temp_file.close();
    }

    EXPECT_TRUE(!orig_file_data.isEmpty());
    EXPECT_TRUE(!temp_file_data.isEmpty());
    EXPECT_TRUE(orig_file_data == temp_file_data);

  }

  Song orig_song = ReadSongFromFile(r.fileName());

  { // Write tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  // Read new checksum
  QString sha256sum_tags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_tags.isEmpty());

  { // Read tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Write new tags
    Song song;
    song.set_title(u"new title"_s);
    song.set_artist(u"new artist"_s);
    song.set_album(u"new album"_s);
    song.set_albumartist(u"new album artist"_s);
    song.set_composer(u"new composer"_s);
    song.set_performer(u"new performer"_s);
    song.set_grouping(u"new grouping"_s);
    song.set_genre(u"new genre"_s);
    song.set_comment(u"new comment"_s);
    song.set_lyrics(u"new lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(21);
    song.set_disc(4321);
    song.set_year(9102);
    song.set_originalyear(9102);
    WriteSongToFile(song, r.fileName());
  }

  {  // Read new tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"new title"_s, song.title());
    EXPECT_EQ(u"new artist"_s, song.artist());
    EXPECT_EQ(u"new album"_s, song.album());
    EXPECT_EQ(u"new album artist"_s, song.albumartist());
    EXPECT_EQ(u"new composer"_s, song.composer());
    EXPECT_EQ(u"new performer"_s, song.performer());
    EXPECT_EQ(u"new grouping"_s, song.grouping());
    EXPECT_EQ(u"new genre"_s, song.genre());
    EXPECT_EQ(u"new comment"_s, song.comment());
    EXPECT_EQ(u"new lyrics"_s, song.lyrics());
    EXPECT_EQ(21, song.track());
    EXPECT_EQ(4321, song.disc());
    EXPECT_EQ(9102, song.year());
    // EXPECT_EQ(9102, song.originalyear());
  }

  { // Write original tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(9102);
    WriteSongToFile(song, r.fileName());
  }

  { // Read original tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    EXPECT_EQ(sha256sum_tags, sha256sum);
  }

  WriteSongToFile(orig_song, r.fileName());

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    // EXPECT_EQ(sha256sum, sha256sum_notags);
  }

}

TEST_F(TaggerTest, TestOggVorbisAudioFileTagging) {

  TemporaryResource r(u":/audio/strawberry.ogg"_s);

  QString sha256sum_notags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_notags.isEmpty());

  { // Compare files
    QByteArray orig_file_data;
    QByteArray temp_file_data;
    {
      QFile orig_file(u":/audio/strawberry.ogg"_s);
      EXPECT_TRUE(orig_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(orig_file.isOpen());
      orig_file_data = orig_file.readAll();
      orig_file.close();
    }

    {
      QFile temp_file(r.fileName());
      EXPECT_TRUE(temp_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(temp_file.isOpen());
      temp_file_data = temp_file.readAll();
      temp_file.close();
    }

    EXPECT_TRUE(!orig_file_data.isEmpty());
    EXPECT_TRUE(!temp_file_data.isEmpty());
    EXPECT_TRUE(orig_file_data == temp_file_data);

  }

  Song orig_song = ReadSongFromFile(r.fileName());

  { // Write tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  // Read new checksum
  QString sha256sum_tags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_tags.isEmpty());

  { // Read tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Write new tags
    Song song;
    song.set_title(u"new title"_s);
    song.set_artist(u"new artist"_s);
    song.set_album(u"new album"_s);
    song.set_albumartist(u"new album artist"_s);
    song.set_composer(u"new composer"_s);
    song.set_performer(u"new performer"_s);
    song.set_grouping(u"new grouping"_s);
    song.set_genre(u"new genre"_s);
    song.set_comment(u"new comment"_s);
    song.set_lyrics(u"new lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(21);
    song.set_disc(4321);
    song.set_year(9102);
    song.set_originalyear(9102);
    WriteSongToFile(song, r.fileName());
  }

  { // Read new tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"new title"_s, song.title());
    EXPECT_EQ(u"new artist"_s, song.artist());
    EXPECT_EQ(u"new album"_s, song.album());
    EXPECT_EQ(u"new album artist"_s, song.albumartist());
    EXPECT_EQ(u"new composer"_s, song.composer());
    EXPECT_EQ(u"new performer"_s, song.performer());
    EXPECT_EQ(u"new grouping"_s, song.grouping());
    EXPECT_EQ(u"new genre"_s, song.genre());
    EXPECT_EQ(u"new comment"_s, song.comment());
    EXPECT_EQ(21, song.track());
    EXPECT_EQ(4321, song.disc());
    EXPECT_EQ(9102, song.year());
    // EXPECT_EQ(9102, song.originalyear());
  }

  { // Write original tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  { // Read original tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    EXPECT_EQ(sha256sum_tags, sha256sum);
  }

  WriteSongToFile(orig_song, r.fileName());

  {  // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    // EXPECT_EQ(sha256sum, sha256sum_notags);
  }

}

TEST_F(TaggerTest, TestOggOpusAudioFileTagging) {

  TemporaryResource r(u":/audio/strawberry.opus"_s);

  QString sha256sum_notags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_notags.isEmpty());

  { // Compare files
    QByteArray orig_file_data;
    QByteArray temp_file_data;
    {
      QFile orig_file(u":/audio/strawberry.opus"_s);
      EXPECT_TRUE(orig_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(orig_file.isOpen());
      orig_file_data = orig_file.readAll();
      orig_file.close();
    }

    {
      QFile temp_file(r.fileName());
      EXPECT_TRUE(temp_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(temp_file.isOpen());
      temp_file_data = temp_file.readAll();
      temp_file.close();
    }

    EXPECT_TRUE(!orig_file_data.isEmpty());
    EXPECT_TRUE(!temp_file_data.isEmpty());
    EXPECT_TRUE(orig_file_data == temp_file_data);

  }

  Song orig_song = ReadSongFromFile(r.fileName());

  { // Write tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  // Read new checksum
  QString sha256sum_tags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_tags.isEmpty());

  { // Read tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Write new tags
    Song song;
    song.set_title(u"new title"_s);
    song.set_artist(u"new artist"_s);
    song.set_album(u"new album"_s);
    song.set_albumartist(u"new album artist"_s);
    song.set_composer(u"new composer"_s);
    song.set_performer(u"new performer"_s);
    song.set_grouping(u"new grouping"_s);
    song.set_genre(u"new genre"_s);
    song.set_comment(u"new comment"_s);
    song.set_lyrics(u"new lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(21);
    song.set_disc(4321);
    song.set_year(9102);
    song.set_originalyear(9102);
    WriteSongToFile(song, r.fileName());
  }

  { // Read new tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"new title"_s, song.title());
    EXPECT_EQ(u"new artist"_s, song.artist());
    EXPECT_EQ(u"new album"_s, song.album());
    EXPECT_EQ(u"new album artist"_s, song.albumartist());
    EXPECT_EQ(u"new composer"_s, song.composer());
    EXPECT_EQ(u"new performer"_s, song.performer());
    EXPECT_EQ(u"new grouping"_s, song.grouping());
    EXPECT_EQ(u"new genre"_s, song.genre());
    EXPECT_EQ(u"new comment"_s, song.comment());
    EXPECT_EQ(u"new lyrics"_s, song.lyrics());
    EXPECT_EQ(21, song.track());
    EXPECT_EQ(4321, song.disc());
    EXPECT_EQ(9102, song.year());
    // EXPECT_EQ(9102, song.originalyear());
  }

  { // Write original tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  { // Read original tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    EXPECT_EQ(sha256sum_tags, sha256sum);
  }

  WriteSongToFile(orig_song, r.fileName());

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    // EXPECT_EQ(sha256sum, sha256sum_notags);
  }

}

TEST_F(TaggerTest, TestOggSpeexAudioFileTagging) {

  TemporaryResource r(u":/audio/strawberry.spx"_s);

  QString sha256sum_notags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_notags.isEmpty());

  { // Compare files
    QByteArray orig_file_data;
    QByteArray temp_file_data;
    {
      QFile orig_file(u":/audio/strawberry.spx"_s);
      EXPECT_TRUE(orig_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(orig_file.isOpen());
      orig_file_data = orig_file.readAll();
      orig_file.close();
    }

    {
      QFile temp_file(r.fileName());
      EXPECT_TRUE(temp_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(temp_file.isOpen());
      temp_file_data = temp_file.readAll();
      temp_file.close();
    }

    EXPECT_TRUE(!orig_file_data.isEmpty());
    EXPECT_TRUE(!temp_file_data.isEmpty());
    EXPECT_TRUE(orig_file_data == temp_file_data);

  }

  Song orig_song = ReadSongFromFile(r.fileName());

  { // Write tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  // Read new checksum
  QString sha256sum_tags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_tags.isEmpty());

  { // Read tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Write new tags
    Song song;
    song.set_title(u"new title"_s);
    song.set_artist(u"new artist"_s);
    song.set_album(u"new album"_s);
    song.set_albumartist(u"new album artist"_s);
    song.set_composer(u"new composer"_s);
    song.set_performer(u"new performer"_s);
    song.set_grouping(u"new grouping"_s);
    song.set_genre(u"new genre"_s);
    song.set_comment(u"new comment"_s);
    song.set_lyrics(u"new lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(21);
    song.set_disc(4321);
    song.set_year(9102);
    song.set_originalyear(9102);
    WriteSongToFile(song, r.fileName());
  }

  { // Read new tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"new title"_s, song.title());
    EXPECT_EQ(u"new artist"_s, song.artist());
    EXPECT_EQ(u"new album"_s, song.album());
    EXPECT_EQ(u"new album artist"_s, song.albumartist());
    EXPECT_EQ(u"new composer"_s, song.composer());
    EXPECT_EQ(u"new performer"_s, song.performer());
    EXPECT_EQ(u"new grouping"_s, song.grouping());
    EXPECT_EQ(u"new genre"_s, song.genre());
    EXPECT_EQ(u"new comment"_s, song.comment());
    EXPECT_EQ(u"new lyrics"_s, song.lyrics());
    EXPECT_EQ(21, song.track());
    EXPECT_EQ(4321, song.disc());
    EXPECT_EQ(9102, song.year());
    // EXPECT_EQ(9102, song.originalyear());
  }

  { // Write original tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  { // Read original tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    EXPECT_EQ(sha256sum_tags, sha256sum);
  }

  WriteSongToFile(orig_song, r.fileName());

  {  // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    // EXPECT_EQ(sha256sum, sha256sum_notags);
  }

}

TEST_F(TaggerTest, TestAIFFAudioFileTagging) {

  TemporaryResource r(u":/audio/strawberry.aif"_s);

  QString sha256sum_notags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_notags.isEmpty());

  { // Compare files
    QByteArray orig_file_data;
    QByteArray temp_file_data;
    {
      QFile orig_file(u":/audio/strawberry.aif"_s);
      EXPECT_TRUE(orig_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(orig_file.isOpen());
      orig_file_data = orig_file.readAll();
      orig_file.close();
    }

    {
      QFile temp_file(r.fileName());
      EXPECT_TRUE(temp_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(temp_file.isOpen());
      temp_file_data = temp_file.readAll();
      temp_file.close();
    }

    EXPECT_TRUE(!orig_file_data.isEmpty());
    EXPECT_TRUE(!temp_file_data.isEmpty());
    EXPECT_TRUE(orig_file_data == temp_file_data);

  }

  Song orig_song = ReadSongFromFile(r.fileName());

  { // Write tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  // Read new checksum
  QString sha256sum_tags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_tags.isEmpty());

  { // Read tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    // EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    // EXPECT_EQ(u"strawberry composer"_s, song.composer());
    // EXPECT_EQ(u"strawberry performer"_s, song.performer());
    // EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    // EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    // EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Write new tags
    Song song;
    song.set_title(u"new title"_s);
    song.set_artist(u"new artist"_s);
    song.set_album(u"new album"_s);
    song.set_albumartist(u"new album artist"_s);
    song.set_composer(u"new composer"_s);
    song.set_performer(u"new performer"_s);
    song.set_grouping(u"new grouping"_s);
    song.set_genre(u"new genre"_s);
    song.set_comment(u"new comment"_s);
    song.set_lyrics(u"new lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(21);
    song.set_disc(4321);
    song.set_year(9102);
    song.set_originalyear(9102);
    WriteSongToFile(song, r.fileName());
  }

  { // Read new tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"new title"_s, song.title());
    EXPECT_EQ(u"new artist"_s, song.artist());
    EXPECT_EQ(u"new album"_s, song.album());
    // EXPECT_EQ(u"new album artist"_s, song.albumartist());
    // EXPECT_EQ(u"new composer"_s, song.composer());
    // EXPECT_EQ(u"new performer"_s, song.performer());
    // EXPECT_EQ(u"new grouping"_s, song.grouping());
    EXPECT_EQ(u"new genre"_s, song.genre());
    EXPECT_EQ(u"new comment"_s, song.comment());
    // EXPECT_EQ(u"new lyrics"_s, song.lyrics());
    EXPECT_EQ(21, song.track());
    // EXPECT_EQ(4321, song.disc());
    EXPECT_EQ(9102, song.year());
    // EXPECT_EQ(9102, song.originalyear());
  }

  {  // Write original tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  {  // Read original tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    // EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    // EXPECT_EQ(u"strawberry composer"_s, song.composer());
    // EXPECT_EQ(u"strawberry performer"_s, song.performer());
    // EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    // EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    // EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  {  // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    EXPECT_EQ(sha256sum_tags, sha256sum);
  }

  WriteSongToFile(orig_song, r.fileName());

  {  // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    EXPECT_EQ(sha256sum, sha256sum_notags);
  }

}

TEST_F(TaggerTest, TestASFAudioFileTagging) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  QString sha256sum_notags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_notags.isEmpty());

  { // Compare files
    QByteArray orig_file_data;
    QByteArray temp_file_data;
    {
      QFile orig_file(u":/audio/strawberry.asf"_s);
      EXPECT_TRUE(orig_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(orig_file.isOpen());
      orig_file_data = orig_file.readAll();
      orig_file.close();
    }

    {
      QFile temp_file(r.fileName());
      EXPECT_TRUE(temp_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(temp_file.isOpen());
      temp_file_data = temp_file.readAll();
      temp_file.close();
    }

    EXPECT_TRUE(!orig_file_data.isEmpty());
    EXPECT_TRUE(!temp_file_data.isEmpty());
    EXPECT_TRUE(orig_file_data == temp_file_data);

  }

  Song orig_song = ReadSongFromFile(r.fileName());

  { // Write tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  // Read new checksum
  QString sha256sum_tags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_tags.isEmpty());

  { // Read tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    // EXPECT_EQ(u"strawberry performer"_s, song.performer());
    // EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    EXPECT_EQ(2019, song.originalyear());

  }

  { // Write new tags
    Song song;
    song.set_title(u"new title"_s);
    song.set_artist(u"new artist"_s);
    song.set_album(u"new album"_s);
    song.set_albumartist(u"new album artist"_s);
    song.set_composer(u"new composer"_s);
    song.set_performer(u"new performer"_s);
    song.set_grouping(u"new grouping"_s);
    song.set_genre(u"new genre"_s);
    song.set_comment(u"new comment"_s);
    song.set_lyrics(u"new lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(21);
    song.set_disc(4321);
    song.set_year(9102);
    song.set_originalyear(9102);
    WriteSongToFile(song, r.fileName());
  }

  { // Read new tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"new title"_s, song.title());
    EXPECT_EQ(u"new artist"_s, song.artist());
    EXPECT_EQ(u"new album"_s, song.album());
    EXPECT_EQ(u"new album artist"_s, song.albumartist());
    EXPECT_EQ(u"new composer"_s, song.composer());
    // EXPECT_EQ(u"new performer"_s, song.performer());
    // EXPECT_EQ(u"new grouping"_s, song.grouping());
    EXPECT_EQ(u"new genre"_s, song.genre());
    EXPECT_EQ(u"new comment"_s, song.comment());
    EXPECT_EQ(u"new lyrics"_s, song.lyrics());
    EXPECT_EQ(21, song.track());
    EXPECT_EQ(4321, song.disc());
    EXPECT_EQ(9102, song.year());
    EXPECT_EQ(9102, song.originalyear());
  }

  { // Write original tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  { // Read original tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    // EXPECT_EQ(u"strawberry performer"_s, song.performer());
    // EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    EXPECT_EQ(2019, song.originalyear());
  }

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    // EXPECT_EQ(sha256sum_tags, sha256sum);
  }

  WriteSongToFile(orig_song, r.fileName());

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    // EXPECT_EQ(sha256sum, sha256sum_notags);
  }

}

TEST_F(TaggerTest, TestMP3AudioFileTagging) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  QString sha256sum_notags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_notags.isEmpty());

  { // Compare files
    QByteArray orig_file_data;
    QByteArray temp_file_data;
    {
      QFile orig_file(u":/audio/strawberry.mp3"_s);
      EXPECT_TRUE(orig_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(orig_file.isOpen());
      orig_file_data = orig_file.readAll();
      orig_file.close();
    }

    {
      QFile temp_file(r.fileName());
      EXPECT_TRUE(temp_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(temp_file.isOpen());
      temp_file_data = temp_file.readAll();
      temp_file.close();
    }

    EXPECT_TRUE(!orig_file_data.isEmpty());
    EXPECT_TRUE(!temp_file_data.isEmpty());
    EXPECT_TRUE(orig_file_data == temp_file_data);

  }

  Song orig_song = ReadSongFromFile(r.fileName());

  { // Write tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_titlesort(u"strawberry title sort"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_artistsort(u"strawberry artist sort"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumsort(u"strawberry album sort"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_albumartistsort(u"strawberry album artist sort"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_composersort(u"strawberry composer sort"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  // Read new checksum
  QString sha256sum_tags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_tags.isEmpty());

  { // Read tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry title sort"_s, song.titlesort());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry artist sort"_s, song.artistsort());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album sort"_s, song.albumsort());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry album artist sort"_s, song.albumartistsort());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry composer sort"_s, song.composersort());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Write new tags
    Song song;
    song.set_title(u"new title"_s);
    song.set_titlesort(u"new title sort"_s);
    song.set_artist(u"new artist"_s);
    song.set_artistsort(u"new artist sort"_s);
    song.set_album(u"new album"_s);
    song.set_albumsort(u"new album sort"_s);
    song.set_albumartist(u"new album artist"_s);
    song.set_albumartistsort(u"new album artist sort"_s);
    song.set_composer(u"new composer"_s);
    song.set_composersort(u"new composer sort"_s);
    song.set_performer(u"new performer"_s);
    song.set_grouping(u"new grouping"_s);
    song.set_genre(u"new genre"_s);
    song.set_comment(u"new comment"_s);
    song.set_lyrics(u"new lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(21);
    song.set_disc(4321);
    song.set_year(9102);
    song.set_originalyear(9102);
    WriteSongToFile(song, r.fileName());
  }

  { // Read new tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"new title"_s, song.title());
    EXPECT_EQ(u"new title sort"_s, song.titlesort());
    EXPECT_EQ(u"new artist"_s, song.artist());
    EXPECT_EQ(u"new artist sort"_s, song.artistsort());
    EXPECT_EQ(u"new album"_s, song.album());
    EXPECT_EQ(u"new album sort"_s, song.albumsort());
    EXPECT_EQ(u"new album artist"_s, song.albumartist());
    EXPECT_EQ(u"new album artist sort"_s, song.albumartistsort());
    EXPECT_EQ(u"new composer"_s, song.composer());
    EXPECT_EQ(u"new composer sort"_s, song.composersort());
    EXPECT_EQ(u"new performer"_s, song.performer());
    EXPECT_EQ(u"new grouping"_s, song.grouping());
    EXPECT_EQ(4321, song.disc());
    EXPECT_EQ(u"new genre"_s, song.genre());
    EXPECT_EQ(u"new comment"_s, song.comment());
    EXPECT_EQ(u"new lyrics"_s, song.lyrics());
    EXPECT_EQ(21, song.track());
    EXPECT_EQ(9102, song.year());
    // EXPECT_EQ(9102, song.originalyear());
  }

  { // Write original tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_titlesort(u"strawberry title sort"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_artistsort(u"strawberry artist sort"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumsort(u"strawberry album sort"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_albumartistsort(u"strawberry album artist sort"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_composersort(u"strawberry composer sort"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  { // Read original tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry title sort"_s, song.titlesort());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry artist sort"_s, song.artistsort());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album sort"_s, song.albumsort());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry album artist sort"_s, song.albumartistsort());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(u"strawberry composer sort"_s, song.composersort());
    EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    EXPECT_EQ(sha256sum_tags, sha256sum);
  }

  WriteSongToFile(orig_song, r.fileName());

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    // EXPECT_EQ(sha256sum, sha256sum_notags);
  }

}

TEST_F(TaggerTest, TestM4AAudioFileTagging) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);

  QString sha256sum_notags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_notags.isEmpty());

  { // Compare files
    QByteArray orig_file_data;
    QByteArray temp_file_data;
    {
      QFile orig_file(u":/audio/strawberry.m4a"_s);
      EXPECT_TRUE(orig_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(orig_file.isOpen());
      orig_file_data = orig_file.readAll();
      orig_file.close();
    }

    {
      QFile temp_file(r.fileName());
      EXPECT_TRUE(temp_file.open(QIODevice::ReadOnly));
      EXPECT_TRUE(temp_file.isOpen());
      temp_file_data = temp_file.readAll();
      temp_file.close();
    }

    EXPECT_TRUE(!orig_file_data.isEmpty());
    EXPECT_TRUE(!temp_file_data.isEmpty());
    EXPECT_TRUE(orig_file_data == temp_file_data);

  }

  Song orig_song = ReadSongFromFile(r.fileName());

  { // Write tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  // Read new checksum
  QString sha256sum_tags = SHA256SUM(r.fileName());
  EXPECT_FALSE(sha256sum_tags.isEmpty());

  { // Read tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    // EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Write new tags
    Song song;
    song.set_title(u"new title"_s);
    song.set_artist(u"new artist"_s);
    song.set_album(u"new album"_s);
    song.set_albumartist(u"new album artist"_s);
    song.set_composer(u"new composer"_s);
    song.set_performer(u"new performer"_s);
    song.set_grouping(u"new grouping"_s);
    song.set_genre(u"new genre"_s);
    song.set_comment(u"new comment"_s);
    song.set_lyrics(u"new lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(21);
    song.set_disc(4321);
    song.set_year(9102);
    song.set_originalyear(9102);
    WriteSongToFile(song, r.fileName());
  }

  { // Read new tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"new title"_s, song.title());
    EXPECT_EQ(u"new artist"_s, song.artist());
    EXPECT_EQ(u"new album"_s, song.album());
    EXPECT_EQ(u"new album artist"_s, song.albumartist());
    EXPECT_EQ(u"new composer"_s, song.composer());
    // EXPECT_EQ(u"new performer"_s, song.performer());
    EXPECT_EQ(u"new grouping"_s, song.grouping());
    EXPECT_EQ(u"new genre"_s, song.genre());
    EXPECT_EQ(u"new comment"_s, song.comment());
    EXPECT_EQ(u"new lyrics"_s, song.lyrics());
    EXPECT_EQ(21, song.track());
    EXPECT_EQ(4321, song.disc());
    EXPECT_EQ(9102, song.year());
    // EXPECT_EQ(9102, song.originalyear());
  }

  { // Write original tags
    Song song;
    song.set_title(u"strawberry title"_s);
    song.set_artist(u"strawberry artist"_s);
    song.set_album(u"strawberry album"_s);
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    song.set_performer(u"strawberry performer"_s);
    song.set_grouping(u"strawberry grouping"_s);
    song.set_genre(u"strawberry genre"_s);
    song.set_comment(u"strawberry comment"_s);
    song.set_lyrics(u"strawberry lyrics"_s);
    song.set_lyrics_storage_type(Song::StorageType::Tag);
    song.set_track(12);
    song.set_disc(1234);
    song.set_year(2019);
    song.set_originalyear(2019);
    WriteSongToFile(song, r.fileName());
  }

  { // Read original tags
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry title"_s, song.title());
    EXPECT_EQ(u"strawberry artist"_s, song.artist());
    EXPECT_EQ(u"strawberry album"_s, song.album());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    // EXPECT_EQ(u"strawberry performer"_s, song.performer());
    EXPECT_EQ(u"strawberry grouping"_s, song.grouping());
    EXPECT_EQ(u"strawberry genre"_s, song.genre());
    EXPECT_EQ(u"strawberry comment"_s, song.comment());
    EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
    EXPECT_EQ(12, song.track());
    EXPECT_EQ(1234, song.disc());
    EXPECT_EQ(2019, song.year());
    // EXPECT_EQ(2019, song.originalyear());
  }

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    // EXPECT_EQ(sha256sum_tags, sha256sum);
  }

  WriteSongToFile(orig_song, r.fileName());

  { // Compare checksums
    QString sha256sum = SHA256SUM(r.fileName());
    EXPECT_FALSE(sha256sum.isEmpty());
    // EXPECT_EQ(sha256sum, sha256sum_notags);
  }

}

TEST_F(TaggerTest, TestFLACAudioFileCompilation) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  {
    Song song;
    song.set_compilation(true);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(true, song.compilation());
  }

  {
    Song song;
    song.set_compilation(false);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(false, song.compilation());
  }

}

TEST_F(TaggerTest, TestWavPackAudioFileCompilation) {

  TemporaryResource r(u":/audio/strawberry.wv"_s);

  {
    Song song;
    song.set_compilation(true);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(true, song.compilation());
  }

  {
    Song song;
    song.set_compilation(false);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(false, song.compilation());
  }

}

TEST_F(TaggerTest, TestOggFLACAudioFileCompilation) {

  TemporaryResource r(u":/audio/strawberry.oga"_s);

  {
    Song song;
    song.set_compilation(true);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(true, song.compilation());
  }

  {
    Song song;
    song.set_compilation(false);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(false, song.compilation());
  }

}

TEST_F(TaggerTest, TestOggVorbisAudioFileCompilation) {

  TemporaryResource r(u":/audio/strawberry.ogg"_s);

  {
    Song song;
    song.set_compilation(true);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(true, song.compilation());
  }

  {
    Song song;
    song.set_compilation(false);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(false, song.compilation());
  }

}

TEST_F(TaggerTest, TestOggOpusAudioFileCompilation) {

  TemporaryResource r(u":/audio/strawberry.opus"_s);

  {
    Song song;
    song.set_compilation(true);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(true, song.compilation());
  }

  {
    Song song;
    song.set_compilation(false);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(false, song.compilation());
  }

}

TEST_F(TaggerTest, TestOggSpeexAudioFileCompilation) {

  TemporaryResource r(u":/audio/strawberry.spx"_s);

  {
    Song song;
    song.set_compilation(true);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(true, song.compilation());
  }

  {
    Song song;
    song.set_compilation(false);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(false, song.compilation());
  }

}

TEST_F(TaggerTest, TestMP3AudioFileCompilation) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    Song song;
    song.set_compilation(true);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(true, song.compilation());
  }

  {
    Song song;
    song.set_compilation(false);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(false, song.compilation());
  }

}

TEST_F(TaggerTest, TestMP4AudioFileReadBPM) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);

  // The BPM is an integer item.
  {
    TagLib::MP4::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->setItem("tmpo", TagLib::MP4::Item(128));
    ASSERT_TRUE(file.save());
  }
  EXPECT_EQ(128.0F, ReadSongFromFile(r.fileName()).bpm());

}

TEST_F(TaggerTest, TestMP4AudioFileCompilation) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);

  {
    Song song;
    song.set_compilation(true);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(true, song.compilation());
  }

  {
    Song song;
    song.set_compilation(false);
    WriteSongToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(false, song.compilation());
  }

}

// Regression test: the MusicBrainz recording ID was only written to the TXXX frame, so other tools kept reading the old ID from the UFID frame.
TEST_F(TaggerTest, TestMP3AudioFileWritesMusicBrainzRecordingIdToUFIDFrame) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  const auto ufid_recording_ids = [&r]() {
    QStringList recording_ids;
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    if (!file.isValid() || !file.hasID3v2Tag()) return recording_ids;
    const TagLib::ID3v2::FrameList frames = file.ID3v2Tag()->frameList("UFID");
    for (TagLib::ID3v2::Frame *frame : frames) {
      const TagLib::ID3v2::UniqueFileIdentifierFrame *ufid_frame = dynamic_cast<const TagLib::ID3v2::UniqueFileIdentifierFrame*>(frame);
      if (ufid_frame && ufid_frame->owner() == "http://musicbrainz.org") {
        recording_ids << QString::fromUtf8(ufid_frame->identifier().data(), static_cast<qsizetype>(ufid_frame->identifier().size()));
      }
    }
    return recording_ids;
  };

  const QString old_recording_id = u"11111111-1111-1111-1111-111111111111"_s;
  const QString new_recording_id = u"22222222-2222-2222-2222-222222222222"_s;

  // A file without a UFID frame gets one.
  Song song;
  song.set_title(u"Title"_s);
  song.set_musicbrainz_recording_id(old_recording_id);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(QStringList() << old_recording_id, ufid_recording_ids());

  // The UFID frame is updated, not duplicated.
  song.set_musicbrainz_recording_id(new_recording_id);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(QStringList() << new_recording_id, ufid_recording_ids());
  EXPECT_EQ(new_recording_id, ReadSongFromFile(r.fileName()).musicbrainz_recording_id());

  // The UFID frames of other owners are kept.
  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.ID3v2Tag(true)->addFrame(new TagLib::ID3v2::UniqueFileIdentifierFrame("http://example.com", "other"));
    ASSERT_TRUE(file.save());
  }
  song.set_musicbrainz_recording_id(old_recording_id);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(QStringList() << old_recording_id, ufid_recording_ids());
  TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
  ASSERT_TRUE(file.isValid());
  EXPECT_NE(nullptr, TagLib::ID3v2::UniqueFileIdentifierFrame::findByOwner(file.ID3v2Tag(), "http://example.com"));

}

// Regression test: the year was written on every save, so a recording time with a date was replaced by the year.
TEST_F(TaggerTest, TestMP3AudioFileWriteKeepsDate) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  const auto recording_time = [&r]() {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    if (!file.isValid() || !file.hasID3v2Tag()) return QString();
    const TagLib::ID3v2::FrameList frames = file.ID3v2Tag()->frameList("TDRC");
    return frames.isEmpty() ? QString() : TaggerTagLib::TagLibStringToQString(frames.front()->toString());
  };

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("TDRC");
    TagLib::ID3v2::TextIdentificationFrame *frame = new TagLib::ID3v2::TextIdentificationFrame("TDRC", TagLib::String::UTF8);
    frame->setText("2001-05-03");
    tag->addFrame(frame);
    ASSERT_TRUE(file.save(TagLib::MPEG::File::ID3v2));
  }

  // Saving the tags keeps the date.
  Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(2001, song.year());
  song.set_title(u"New Title"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(u"2001-05-03"_s, recording_time());

  // A changed year is written.
  song.set_year(2002);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(u"2002"_s, recording_time());
  EXPECT_EQ(2002, ReadSongFromFile(r.fileName()).year());

}

// Regression test: the year was written on every save, so a date was replaced by the year.
TEST_F(TaggerTest, TestFLACAudioFileWriteKeepsDate) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  const auto date = [&r]() {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    if (!file.isValid() || !file.hasXiphComment()) return QStringList();
    const TagLib::Ogg::FieldListMap map = file.xiphComment()->fieldListMap();
    QStringList values;
    if (!map.contains("DATE")) return values;
    for (const TagLib::String &value : map["DATE"]) {
      values << TaggerTagLib::TagLibStringToQString(value);
    }
    return values;
  };

  {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.xiphComment(true)->addField("DATE", "2001-05-03", true);
    ASSERT_TRUE(file.save());
  }

  // Saving the tags keeps the date.
  Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(2001, song.year());
  song.set_title(u"New Title"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(QStringList() << u"2001-05-03"_s, date());

  // A changed year is written.
  song.set_year(2002);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(QStringList() << u"2002"_s, date());
  EXPECT_EQ(2002, ReadSongFromFile(r.fileName()).year());

}

// Regression test: the year was written on every save, so a date was replaced by the year.
TEST_F(TaggerTest, TestMP4AudioFileWriteKeepsDate) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);

  const auto date = [&r]() {
    TagLib::MP4::File file(TagLibFileName(r.fileName()).data());
    if (!file.isValid() || !file.tag()->contains("\251day")) return QString();
    return TaggerTagLib::TagLibStringToQString(file.tag()->item("\251day").toStringList().toString());
  };

  {
    TagLib::MP4::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->setItem("\251day", TagLib::StringList("2001-05-03"));
    ASSERT_TRUE(file.save());
  }

  // Saving the tags keeps the date.
  Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(2001, song.year());
  song.set_title(u"New Title"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(u"2001-05-03"_s, date());

  // A changed year is written.
  song.set_year(2002);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(u"2002"_s, date());
  EXPECT_EQ(2002, ReadSongFromFile(r.fileName()).year());

}

// Regression test: cleared MP4 values were written as empty items, which other players read as an empty value, and a disc of 0.
TEST_F(TaggerTest, TestMP4AudioFileClearedValuesAreRemoved) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);

  const auto contains_items = [&r](const bool expect_items) {
    TagLib::MP4::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    for (const char *key : { "\251wrt", "\251grp", "aART", "\251lyr", "disk" }) {
      SCOPED_TRACE(key);
      EXPECT_EQ(expect_items, file.tag()->contains(key));
    }
  };

  Song song;
  song.set_title(u"Title"_s);
  song.set_composer(u"Composer"_s);
  song.set_grouping(u"Grouping"_s);
  song.set_albumartist(u"Album Artist"_s);
  song.set_lyrics(u"Lyrics"_s);
  song.set_disc(2);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  contains_items(true);
  const Song song_read = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"Composer"_s, song_read.composer());
  EXPECT_EQ(2, song_read.disc());

  song.set_composer(QString());
  song.set_grouping(QString());
  song.set_albumartist(QString());
  song.set_lyrics(QString());
  song.set_disc(-1);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  contains_items(false);

}

// Regression test: the MP4 compilation was set directly on the song, so a song which was explicitly not a compilation was made a compilation because of the artist, and the compilation was written on the next save.
TEST_F(TaggerTest, TestMP4AudioFileNotCompilationWithVariousArtists) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);

  const auto compilation_item = [&r]() {
    TagLib::MP4::File file(TagLibFileName(r.fileName()).data());
    if (!file.isValid() || !file.tag()->contains("cpil")) return -1;
    return file.tag()->item("cpil").toBool() ? 1 : 0;
  };

  {
    TagLib::MP4::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->setItem("aART", TagLib::StringList("Various Artists"));
    file.tag()->setItem("cpil", TagLib::MP4::Item(false));
    ASSERT_TRUE(file.save());
  }

  Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(u"Various Artists"_s, song.albumartist());
  EXPECT_FALSE(song.compilation());

  song.set_title(u"New Title"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(0, compilation_item());

  // Without the compilation item, the artist still makes it a compilation.
  {
    TagLib::MP4::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->removeItem("cpil");
    ASSERT_TRUE(file.save());
  }
  EXPECT_TRUE(ReadSongFromFile(r.fileName()).compilation());

}

// Regression test: the compilation value was removed when the song was not a compilation, so a song which was explicitly not a compilation was made a compilation because of the artist on the next read.
TEST_F(TaggerTest, TestMP3AudioFileNotCompilationWithVariousArtists) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  const auto compilation_values = [&r]() {
    QStringList values;
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    if (!file.isValid() || !file.hasID3v2Tag()) return values;
    for (const TagLib::ID3v2::Frame *frame : file.ID3v2Tag()->frameList("TCMP")) {
      values << TaggerTagLib::TagLibStringToQString(frame->toString());
    }
    return values;
  };

  const auto remove_compilation = [&r]() {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.ID3v2Tag(true)->removeFrames("TCMP");
    ASSERT_TRUE(file.save(TagLib::MPEG::File::ID3v2));
  };

  CheckNotCompilationIsKept(r.fileName(), compilation_values, remove_compilation);

}

// Regression test: the compilation value was removed when the song was not a compilation, so a song which was explicitly not a compilation was made a compilation because of the artist on the next read.
TEST_F(TaggerTest, TestFLACAudioFileNotCompilationWithVariousArtists) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  const auto compilation_values = [&r]() {
    QStringList values;
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    if (!file.isValid() || !file.hasXiphComment()) return values;
    const TagLib::Ogg::FieldListMap map = file.xiphComment()->fieldListMap();
    if (!map.contains("COMPILATION")) return values;
    for (const TagLib::String &value : map["COMPILATION"]) {
      values << TaggerTagLib::TagLibStringToQString(value);
    }
    return values;
  };

  const auto remove_compilation = [&r]() {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.xiphComment(true)->removeFields("COMPILATION");
    ASSERT_TRUE(file.save());
  };

  CheckNotCompilationIsKept(r.fileName(), compilation_values, remove_compilation);

}

// Regression test: the compilation value was removed when the song was not a compilation, so a song which was explicitly not a compilation was made a compilation because of the artist on the next read.
TEST_F(TaggerTest, TestWavPackAudioFileNotCompilationWithVariousArtists) {

  TemporaryResource r(u":/audio/strawberry.wv"_s);

  const auto compilation_values = [&r]() {
    QStringList values;
    TagLib::WavPack::File file(TagLibFileName(r.fileName()).data());
    if (!file.isValid() || !file.hasAPETag()) return values;
    const TagLib::APE::ItemListMap items = file.APETag()->itemListMap();
    if (!items.contains("COMPILATION")) return values;
    for (const TagLib::String &value : items["COMPILATION"].values()) {
      values << TaggerTagLib::TagLibStringToQString(value);
    }
    return values;
  };

  const auto remove_compilation = [&r]() {
    TagLib::WavPack::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.APETag(true)->removeItem("COMPILATION");
    ASSERT_TRUE(file.save());
  };

  CheckNotCompilationIsKept(r.fileName(), compilation_values, remove_compilation);

}

// A song without a compilation tag with the album artist or the artist Various Artists, in any case, is a compilation.
TEST_F(TaggerTest, TestFLACAudioFileVariousArtistsIsCompilation) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  // A song by various artists which is not a compilation is written with the compilation "0", so the compilation is removed after writing the song.
  const auto remove_compilation = [&r]() {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.xiphComment(true)->removeFields("COMPILATION");
    ASSERT_TRUE(file.save());
  };

  {
    Song song;
    song.set_artist(u"strawberry artist"_s);
    song.set_albumartist(u"Various Artists"_s);
    WriteSongToFile(song, r.fileName());
    remove_compilation();
  }

  {
    const Song song = ReadSongFromFile(r.fileName());
    ASSERT_EQ(u"Various Artists"_s, song.albumartist());
    EXPECT_TRUE(song.compilation());
  }

  {
    Song song;
    song.set_artist(u"VARIOUS ARTISTS"_s);
    WriteSongToFile(song, r.fileName());
    remove_compilation();
  }

  {
    const Song song = ReadSongFromFile(r.fileName());
    ASSERT_EQ(u"VARIOUS ARTISTS"_s, song.artist());
    EXPECT_TRUE(song.compilation());
  }

}

TEST_F(TaggerTest, TestFLACAudioFilePlaycount) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  {
    Song song;
    song.set_playcount(4);
    WriteSongPlaycountToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(4, song.playcount());
  }

}

TEST_F(TaggerTest, TestWavPackAudioFilePlaycount) {

  TemporaryResource r(u":/audio/strawberry.wv"_s);

  {
    Song song;
    song.set_playcount(4);
    WriteSongPlaycountToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(4, song.playcount());
  }

}

TEST_F(TaggerTest, TestOggFLACAudioFilePlaycount) {

  TemporaryResource r(u":/audio/strawberry.oga"_s);

  {
    Song song;
    song.set_playcount(4);
    WriteSongPlaycountToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(4, song.playcount());
  }

}

TEST_F(TaggerTest, TestOggVorbisAudioFilePlaycount) {

  TemporaryResource r(u":/audio/strawberry.ogg"_s);

  {
    Song song;
    song.set_playcount(4);
    WriteSongPlaycountToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(4, song.playcount());
  }

}

TEST_F(TaggerTest, TestOggOpusAudioFilePlaycount) {

  TemporaryResource r(u":/audio/strawberry.opus"_s);

  {
    Song song;
    song.set_playcount(4);
    WriteSongPlaycountToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(4, song.playcount());
  }

}

TEST_F(TaggerTest, TestOggSpeexAudioFilePlaycount) {

  TemporaryResource r(u":/audio/strawberry.spx"_s);

  {
    Song song;
    song.set_playcount(4);
    WriteSongPlaycountToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(4, song.playcount());
  }

}

TEST_F(TaggerTest, TestOggASFAudioFilePlaycount) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  {
    Song song;
    song.set_playcount(4);
    WriteSongPlaycountToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(4, song.playcount());
  }

}

TEST_F(TaggerTest, TestMP3AudioFilePlaycount) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    Song song;
    song.set_playcount(4);
    WriteSongPlaycountToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(4, song.playcount());
  }

}

TEST_F(TaggerTest, TestMP4AudioFilePlaycount) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);

  {
    Song song;
    song.set_playcount(4);
    WriteSongPlaycountToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(4, song.playcount());
  }

}

TEST_F(TaggerTest, TestWAVAudioFilePlaycount) {

  TemporaryResource r(u":/audio/strawberry.wav"_s);

  {
    Song song;
    song.set_playcount(4);
    WriteSongPlaycountToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(4, song.playcount());
  }

}

TEST_F(TaggerTest, TestAIFFAudioFilePlaycount) {

  TemporaryResource r(u":/audio/strawberry.aif"_s);

  {
    Song song;
    song.set_playcount(4);
    WriteSongPlaycountToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(4, song.playcount());
  }

}

TEST_F(TaggerTest, TestMP3AudioFileSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  { // Multiple timestamps per line, fraction widths and sorting
    EXPECT_TRUE(WriteSyncedLyricsToFile(u"[ar:strawberry artist]\n[00:01.00]Line one\n[00:02.50][00:10.25]Chorus\n\n[00:03.123]Precise\n[00:04.5]Tenths"_s, r.fileName()).success());
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"[00:01.00]Line one\n[00:02.50]Chorus\n[00:03.123]Precise\n[00:04.50]Tenths\n[00:10.25]Chorus"_s, song.synced_lyrics());
  }

  { // Offset is applied to the timestamps, lines shifted before the start are clamped to zero
    EXPECT_TRUE(WriteSyncedLyricsToFile(u"[offset:+500]\n[00:01.00]Line one\n[00:00.20]Line zero"_s, r.fileName()).success());
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"[00:00.00]Line zero\n[00:00.50]Line one"_s, song.synced_lyrics());
  }

  { // Negative offset
    EXPECT_TRUE(WriteSyncedLyricsToFile(u"[offset:-1500]\n[01:00.00]Line one"_s, r.fileName()).success());
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"[01:01.50]Line one"_s, song.synced_lyrics());
  }

  { // Invalid LRC fails the write and leaves the existing lyrics alone
    EXPECT_FALSE(WriteSyncedLyricsToFile(u"[00:01.00]Line one\nLine without timestamp"_s, r.fileName()).success());
    EXPECT_FALSE(WriteSyncedLyricsToFile(u"Just plain lyrics"_s, r.fileName()).success());
    EXPECT_FALSE(WriteSyncedLyricsToFile(u"[ar:strawberry artist]"_s, r.fileName()).success());
    EXPECT_FALSE(WriteSyncedLyricsToFile(u"[00:75.00]Invalid seconds"_s, r.fileName()).success());
    EXPECT_FALSE(WriteSyncedLyricsToFile(u"[99999999:00.00]Too large"_s, r.fileName()).success());
    EXPECT_FALSE(WriteSyncedLyricsToFile(u"[offset:abc]\n[00:01.00]Invalid offset"_s, r.fileName()).success());
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"[01:01.50]Line one"_s, song.synced_lyrics());
  }

  { // Clear
    EXPECT_TRUE(WriteSyncedLyricsToFile(QString(), r.fileName()).success());
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_TRUE(song.synced_lyrics().isEmpty());
  }

}

TEST_F(TaggerTest, TestFLACAudioFileSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  { // Stored as is
    const QString synced_lyrics = u"[ar:strawberry artist]\n[00:01.00]Line one\n[00:02.50][00:10.25]Chorus"_s;
    EXPECT_TRUE(WriteSyncedLyricsToFile(synced_lyrics, r.fileName()).success());
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(synced_lyrics, song.synced_lyrics());
  }

  { // Clear
    EXPECT_TRUE(WriteSyncedLyricsToFile(QString(), r.fileName()).success());
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_TRUE(song.synced_lyrics().isEmpty());
  }

}

namespace {

void SetFLACVorbisCommentField(const QString &filename, const TagLib::String &key, const TagLib::String &value) {

  TagLib::FLAC::File file(TagLibFileName(filename).data());
  ASSERT_TRUE(file.isValid());
  file.xiphComment(true)->addField(key, value, true);
  ASSERT_TRUE(file.save());

}

TagLib::Ogg::FieldListMap FLACVorbisCommentFields(const QString &filename) {

  TagLib::FLAC::File file(TagLibFileName(filename).data());
  return file.isValid() && file.xiphComment() ? file.xiphComment()->fieldListMap() : TagLib::Ogg::FieldListMap();

}

}  // namespace

// Regression test: a negative play count in the Vorbis comment was converted to an unsigned play count of about 4 billion.
TEST_F(TaggerTest, TestFLACAudioFileNegativePlaycountIsIgnored) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  SetFLACVorbisCommentField(r.fileName(), "FMPS_PLAYCOUNT", "-1");
  EXPECT_EQ(0U, ReadSongFromFile(r.fileName()).playcount());

  SetFLACVorbisCommentField(r.fileName(), "FMPS_PLAYCOUNT", "7");
  EXPECT_EQ(7U, ReadSongFromFile(r.fileName()).playcount());

}

// Regression test: the FMPS rating was only checked to be between 0 and 1 for ID3v2, so a rating out of range, like 5 from another scale, or not a number, was used for the other tag types.
TEST_F(TaggerTest, TestFMPSRatingOutOfRangeIsIgnored) {

  // Writes the FMPS rating for each tag type directly, then reads the song.
  const QList<QPair<QString, std::function<void(const QString&, const TagLib::String&)>>> files = {
    { u":/audio/strawberry.flac"_s, [](const QString &filename, const TagLib::String &value) {
      SetFLACVorbisCommentField(filename, "FMPS_RATING", value);
    } },
    { u":/audio/strawberry.wv"_s, [](const QString &filename, const TagLib::String &value) {
      TagLib::WavPack::File file(TagLibFileName(filename).data());
      ASSERT_TRUE(file.isValid());
      file.APETag(true)->addValue("FMPS_RATING", value, true);
      ASSERT_TRUE(file.save());
    } },
    { u":/audio/strawberry.m4a"_s, [](const QString &filename, const TagLib::String &value) {
      TagLib::MP4::File file(TagLibFileName(filename).data());
      ASSERT_TRUE(file.isValid());
      file.tag()->setItem("----:com.apple.iTunes:FMPS_Rating", TagLib::StringList(value));
      ASSERT_TRUE(file.save());
    } },
    { u":/audio/strawberry.asf"_s, [](const QString &filename, const TagLib::String &value) {
      TagLib::ASF::File file(TagLibFileName(filename).data());
      ASSERT_TRUE(file.isValid());
      file.tag()->setAttribute("FMPS/Rating", TagLib::ASF::Attribute(value));
      ASSERT_TRUE(file.save());
    } },
  };

  for (const QPair<QString, std::function<void(const QString&, const TagLib::String&)>> &file : files) {
    SCOPED_TRACE(file.first.toStdString());
    TemporaryResource r(file.first);
    for (const char *value : { "5", "-0.5", "nan", "inf" }) {
      SCOPED_TRACE(value);
      file.second(r.fileName(), value);
      EXPECT_FLOAT_EQ(-1.0F, ReadSongFromFile(r.fileName()).rating());
    }
    file.second(r.fileName(), "0.6");
    EXPECT_FLOAT_EQ(0.6F, ReadSongFromFile(r.fileName()).rating());
  }

}

TEST_F(TaggerTest, TestFLACAudioFileLyricsFieldWithSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "[ar:strawberry artist]\n[00:01.00]Line one\n[00:02.50]Line two");

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"[ar:strawberry artist]\n[00:01.00]Line one\n[00:02.50]Line two"_s, song.synced_lyrics());
  EXPECT_EQ(Song::StorageType::Tag, song.synced_lyrics_storage_type());
  EXPECT_TRUE(song.lyrics().isEmpty());

}

TEST_F(TaggerTest, TestFLACAudioFileLyricsFieldWithPlainLyrics) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  // Section headers in brackets are not LRC tags or timestamps.
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "[Chorus]\nLine one\nLine two");

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"[Chorus]\nLine one\nLine two"_s, song.lyrics());
  EXPECT_EQ(Song::StorageType::Tag, song.lyrics_storage_type());
  EXPECT_TRUE(song.synced_lyrics().isEmpty());

}

TEST_F(TaggerTest, TestFLACAudioFilePlainLyricsFieldWithSyncedLyricsField) {

  // Older versions saved plain lyrics in LYRICS and synchronized lyrics in SYNCEDLYRICS.
  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "strawberry lyrics");
  SetFLACVorbisCommentField(r.fileName(), "SYNCEDLYRICS", "[00:01.00]Line one");

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
  EXPECT_EQ(u"[00:01.00]Line one"_s, song.synced_lyrics());

}

TEST_F(TaggerTest, TestFLACAudioFileSyncedLyricsFieldTakesPrecedenceOverSyncedLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "[00:02.00]New line");
  SetFLACVorbisCommentField(r.fileName(), "SYNCEDLYRICS", "[00:01.00]Old line");

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"[00:02.00]New line"_s, song.synced_lyrics());

}

TEST_F(TaggerTest, TestFLACAudioFileUnsyncedLyricsFieldTakesPrecedenceOverPlainLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "old lyrics");
  SetFLACVorbisCommentField(r.fileName(), "UNSYNCEDLYRICS", "new lyrics");

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"new lyrics"_s, song.lyrics());
  EXPECT_TRUE(song.synced_lyrics().isEmpty());

}

TEST_F(TaggerTest, TestFLACAudioFileSavingSyncedLyricsKeepsPlainLyricsFromLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "strawberry lyrics");

  EXPECT_TRUE(SaveSyncedLyricsToFile(u"[00:01.00]Line one"_s, r.fileName()).success());

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"[00:01.00]Line one"_s, song.synced_lyrics());
  EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());

  const TagLib::Ogg::FieldListMap fields = FLACVorbisCommentFields(r.fileName());
  EXPECT_EQ(TagLib::StringList("[00:01.00]Line one"), fields["LYRICS"]);
  EXPECT_EQ(TagLib::StringList("strawberry lyrics"), fields["UNSYNCEDLYRICS"]);

}

TEST_F(TaggerTest, TestFLACAudioFileSavingSyncedLyricsKeepsUnsyncedLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "old lyrics");
  SetFLACVorbisCommentField(r.fileName(), "UNSYNCEDLYRICS", "new lyrics");

  EXPECT_TRUE(SaveSyncedLyricsToFile(u"[00:01.00]Line one"_s, r.fileName()).success());

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"[00:01.00]Line one"_s, song.synced_lyrics());
  EXPECT_EQ(u"new lyrics"_s, song.lyrics());

}

TEST_F(TaggerTest, TestFLACAudioFileClearingSyncedLyricsRemovesSyncedLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "SYNCEDLYRICS", "[00:01.00]Line one");

  EXPECT_TRUE(SaveSyncedLyricsToFile(QString(), r.fileName()).success());

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_TRUE(song.synced_lyrics().isEmpty());

}

TEST_F(TaggerTest, TestFLACAudioFileClearingLyricsRemovesPlainLyricsFromLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "strawberry lyrics");

  EXPECT_TRUE(SaveLyricsToFile(QString(), r.fileName()).success());

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_TRUE(song.lyrics().isEmpty());
  EXPECT_TRUE(song.synced_lyrics().isEmpty());

}

TEST_F(TaggerTest, TestFLACAudioFileSavingLyricsKeepsSyncedLyricsInLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "[00:01.00]Line one");

  EXPECT_TRUE(SaveLyricsToFile(u"strawberry lyrics"_s, r.fileName()).success());

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
  EXPECT_EQ(u"[00:01.00]Line one"_s, song.synced_lyrics());

}

TEST_F(TaggerTest, TestFLACAudioFileRereadingLyricsFieldChangedToSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "strawberry lyrics");
  const Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(u"strawberry lyrics"_s, song.lyrics());

  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "[00:01.00]Line one");
  const Song song_reread = ReadSongFromFile(r.fileName(), song);
  EXPECT_EQ(u"[00:01.00]Line one"_s, song_reread.synced_lyrics());
  EXPECT_EQ(Song::StorageType::Tag, song_reread.synced_lyrics_storage_type());
  EXPECT_TRUE(song_reread.lyrics().isEmpty());
  EXPECT_EQ(Song::StorageType::None, song_reread.lyrics_storage_type());

}

TEST_F(TaggerTest, TestFLACAudioFileRereadingLyricsFieldChangedToPlainLyrics) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "[00:01.00]Line one");
  const Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(u"[00:01.00]Line one"_s, song.synced_lyrics());

  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "strawberry lyrics");
  const Song song_reread = ReadSongFromFile(r.fileName(), song);
  EXPECT_EQ(u"strawberry lyrics"_s, song_reread.lyrics());
  EXPECT_TRUE(song_reread.synced_lyrics().isEmpty());
  EXPECT_EQ(Song::StorageType::None, song_reread.synced_lyrics_storage_type());

}

TEST_F(TaggerTest, TestFLACAudioFileRereadingKeepsLyricsStoredInDatabase) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "[00:01.00]Line one");

  Song song;
  song.set_lyrics(u"database lyrics"_s);
  song.set_lyrics_storage_type(Song::StorageType::Database);
  song.set_synced_lyrics(u"[00:02.00]Database line"_s);
  song.set_synced_lyrics_storage_type(Song::StorageType::Database);
  const Song song_reread = ReadSongFromFile(r.fileName(), song);
  EXPECT_EQ(u"database lyrics"_s, song_reread.lyrics());
  EXPECT_EQ(Song::StorageType::Database, song_reread.lyrics_storage_type());
  EXPECT_EQ(u"[00:02.00]Database line"_s, song_reread.synced_lyrics());
  EXPECT_EQ(Song::StorageType::Database, song_reread.synced_lyrics_storage_type());

}

TEST_F(TaggerTest, TestFLACAudioFileRereadingClearsRemovedTags) {

  TestRereadingRemovedTags(u":/audio/strawberry.flac"_s);

}

TEST_F(TaggerTest, TestMP3AudioFileRereadingClearsRemovedTags) {

  TestRereadingRemovedTags(u":/audio/strawberry.mp3"_s);

}

// Regression test: the CONTENT GROUP field was kept when the grouping was written to the GROUPING field, and it's read when there's no GROUPING field, so a removed grouping was read again.
TEST_F(TaggerTest, TestFLACAudioFileContentGroupIsRemoved) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "CONTENT GROUP", "old grouping");
  Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(u"old grouping"_s, song.grouping());

  song.set_grouping(QString());
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_TRUE(ReadSongFromFile(r.fileName()).grouping().isEmpty());
  EXPECT_FALSE(FLACVorbisCommentFields(r.fileName()).contains("CONTENT GROUP"));

  // A changed grouping is written to the GROUPING field only.
  SetFLACVorbisCommentField(r.fileName(), "CONTENT GROUP", "old grouping");
  song.set_grouping(u"new grouping"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(u"new grouping"_s, ReadSongFromFile(r.fileName()).grouping());
  const TagLib::Ogg::FieldListMap fields = FLACVorbisCommentFields(r.fileName());
  EXPECT_FALSE(fields.contains("CONTENT GROUP"));
  ASSERT_TRUE(fields.contains("GROUPING"));
  EXPECT_EQ(TagLib::String("new grouping"), fields["GROUPING"].front());

}

TEST_F(TaggerTest, TestFLACAudioFileInvalidSyncedLyricsAreNotSaved) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "[00:01.00]Line one");
  const QString sha256sum = SHA256SUM(r.fileName());

  EXPECT_FALSE(WriteSyncedLyricsToFile(u"[00:01.00]Line one\nLine without timestamp"_s, r.fileName()).success());
  EXPECT_EQ(sha256sum, SHA256SUM(r.fileName()));

  EXPECT_FALSE(SaveSyncedLyricsToFile(u"Just plain lyrics"_s, r.fileName()).success());
  EXPECT_EQ(sha256sum, SHA256SUM(r.fileName()));

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"[00:01.00]Line one"_s, song.synced_lyrics());

}

TEST_F(TaggerTest, TestOggVorbisAudioFileInvalidSyncedLyricsAreNotSaved) {

  TemporaryResource r(u":/audio/strawberry.ogg"_s);
  EXPECT_TRUE(SaveSyncedLyricsToFile(u"[00:01.00]Line one"_s, r.fileName()).success());
  const QString sha256sum = SHA256SUM(r.fileName());

  EXPECT_FALSE(WriteSyncedLyricsToFile(u"Just plain lyrics"_s, r.fileName()).success());
  EXPECT_EQ(sha256sum, SHA256SUM(r.fileName()));

  EXPECT_FALSE(SaveSyncedLyricsToFile(u"Just plain lyrics"_s, r.fileName()).success());
  EXPECT_EQ(sha256sum, SHA256SUM(r.fileName()));

}

TEST_F(TaggerTest, TestFLACAudioFileSyncedLyricsWithOnlyWhitespaceClearLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "[00:01.00]Line one");

  EXPECT_TRUE(SaveSyncedLyricsToFile(u" \n"_s, r.fileName()).success());

  EXPECT_FALSE(FLACVorbisCommentFields(r.fileName()).contains("LYRICS"));
  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_TRUE(song.synced_lyrics().isEmpty());

}

TEST_F(TaggerTest, TestFLACAudioFileSyncedLyricsFieldWithPlainLyrics) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  // The test file has plain lyrics in LYRICS, which take precedence, an empty value removes them.
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "");
  SetFLACVorbisCommentField(r.fileName(), "SYNCEDLYRICS", "strawberry lyrics");

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());
  EXPECT_EQ(Song::StorageType::Tag, song.lyrics_storage_type());
  EXPECT_TRUE(song.synced_lyrics().isEmpty());
  EXPECT_EQ(Song::StorageType::None, song.synced_lyrics_storage_type());

}

TEST_F(TaggerTest, TestFLACAudioFilePlainLyricsFieldTakesPrecedenceOverPlainSyncedLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "new lyrics");
  SetFLACVorbisCommentField(r.fileName(), "SYNCEDLYRICS", "old lyrics");

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"new lyrics"_s, song.lyrics());
  EXPECT_TRUE(song.synced_lyrics().isEmpty());

}

// Regression test: SYNCEDLYRICS which is not valid LRC was read as synchronized lyrics, which then made saving any tag fail.
TEST_F(TaggerTest, TestFLACAudioFileSavingTagsWithPlainSyncedLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  // The test file has plain lyrics in LYRICS, which take precedence, an empty value removes them.
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "");
  SetFLACVorbisCommentField(r.fileName(), "SYNCEDLYRICS", "strawberry lyrics");

  Song song = ReadSongFromFile(r.fileName());
  song.set_title(u"new title"_s);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());

  const Song song_reread = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"new title"_s, song_reread.title());
  EXPECT_EQ(u"strawberry lyrics"_s, song_reread.lyrics());
  EXPECT_TRUE(song_reread.synced_lyrics().isEmpty());

  // Like Opus, FLAC has plain lyrics in LYRICS.
  const TagLib::Ogg::FieldListMap fields = FLACVorbisCommentFields(r.fileName());
  EXPECT_EQ(TagLib::StringList("strawberry lyrics"), fields["LYRICS"]);
  EXPECT_FALSE(fields.contains("UNSYNCEDLYRICS"));
  EXPECT_FALSE(fields.contains("SYNCEDLYRICS"));

}

TEST_F(TaggerTest, TestFLACAudioFileClearingLyricsRemovesPlainSyncedLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  // The test file has plain lyrics in LYRICS, which take precedence, an empty value removes them.
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "");
  SetFLACVorbisCommentField(r.fileName(), "SYNCEDLYRICS", "strawberry lyrics");

  EXPECT_TRUE(SaveLyricsToFile(QString(), r.fileName()).success());

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_TRUE(song.lyrics().isEmpty());
  EXPECT_FALSE(FLACVorbisCommentFields(r.fileName()).contains("SYNCEDLYRICS"));

}

TEST_F(TaggerTest, TestFLACAudioFileSavingSyncedLyricsKeepsPlainLyricsFromSyncedLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  // The test file has plain lyrics in LYRICS, which take precedence, an empty value removes them.
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "");
  SetFLACVorbisCommentField(r.fileName(), "SYNCEDLYRICS", "strawberry lyrics");

  EXPECT_TRUE(SaveSyncedLyricsToFile(u"[00:01.00]Line one"_s, r.fileName()).success());

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"[00:01.00]Line one"_s, song.synced_lyrics());
  EXPECT_EQ(u"strawberry lyrics"_s, song.lyrics());

  const TagLib::Ogg::FieldListMap fields = FLACVorbisCommentFields(r.fileName());
  EXPECT_EQ(TagLib::StringList("strawberry lyrics"), fields["UNSYNCEDLYRICS"]);
  EXPECT_FALSE(fields.contains("SYNCEDLYRICS"));

}

TEST_F(TaggerTest, TestFLACAudioFileSavingSyncedLyricsKeepsPlainLyricsFromLyricsFieldOverSyncedLyricsField) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  SetFLACVorbisCommentField(r.fileName(), "LYRICS", "new lyrics");
  SetFLACVorbisCommentField(r.fileName(), "SYNCEDLYRICS", "old lyrics");

  EXPECT_TRUE(SaveSyncedLyricsToFile(u"[00:01.00]Line one"_s, r.fileName()).success());

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"[00:01.00]Line one"_s, song.synced_lyrics());
  EXPECT_EQ(u"new lyrics"_s, song.lyrics());

}

namespace {

void SetOpusFields(const QString &filename, const std::initializer_list<std::pair<const char*, const char*>> fields) {

  TagLib::Ogg::Opus::File file(TagLibFileName(filename).data());
  ASSERT_TRUE(file.isValid());
  for (const auto &[key, value] : fields) file.tag()->removeFields(key);
  for (const auto &[key, value] : fields) file.tag()->addField(key, TagLib::String(value, TagLib::String::UTF8), false);
  ASSERT_TRUE(file.save());

}

TagLib::Ogg::XiphComment *XiphComment(TagLib::File *file) {

  if (TagLib::FLAC::File *file_flac = dynamic_cast<TagLib::FLAC::File*>(file)) return file_flac->xiphComment(true);
  return dynamic_cast<TagLib::Ogg::XiphComment*>(file->tag());

}

void SetXiphFields(const QString &filename, const std::initializer_list<std::pair<const char*, const char*>> fields) {

  TagLib::FileRef fileref(TagLibFileName(filename).data());
  ASSERT_FALSE(fileref.isNull());
  TagLib::Ogg::XiphComment *vorbis_comment = XiphComment(fileref.file());
  ASSERT_TRUE(vorbis_comment);
  for (const auto &[key, value] : fields) vorbis_comment->removeFields(key);
  for (const auto &[key, value] : fields) vorbis_comment->addField(key, TagLib::String(value, TagLib::String::UTF8), false);
  ASSERT_TRUE(fileref.save());

}

TagLib::Ogg::FieldListMap XiphFields(const QString &filename) {

  TagLib::FileRef fileref(TagLibFileName(filename).data());
  TagLib::Ogg::XiphComment *vorbis_comment = fileref.isNull() ? nullptr : XiphComment(fileref.file());
  return vorbis_comment ? vorbis_comment->fieldListMap() : TagLib::Ogg::FieldListMap();

}

TagLib::Ogg::FieldListMap OpusFields(const QString &filename) {

  TagLib::Ogg::Opus::File file(TagLibFileName(filename).data());
  return file.isValid() ? file.tag()->fieldListMap() : TagLib::Ogg::FieldListMap();

}

}  // namespace

// Regression test: saving one tag replaced fields with multiple values by one value, and the date by the year.
TEST_F(TaggerTest, TestOpusAudioFileSavingOneTagKeepsOtherTags) {

  TemporaryResource r(u":/audio/strawberry.opus"_s);
  SetOpusFields(r.fileName(), { { "ARTIST", "Artist 1" }, { "ARTIST", "Artist 2" }, { "GENRE", "Rock" }, { "GENRE", "Pop" }, { "COMPOSER", "Composer 1" }, { "COMPOSER", "Composer 2" }, { "PERFORMER", "Performer 1" }, { "PERFORMER", "Performer 2" }, { "DATE", "2020-05-17" }, { "CONDUCTOR", "Conductor" }, { "LYRICIST", "Lyricist" }, { "BPM", "128" }, { "R128_TRACK_GAIN", "-573" }, { "MY FIELD", "Value 1" }, { "MY FIELD", "Value 2" } });
  {
    TagLib::Ogg::Opus::File file(TagLibFileName(r.fileName()).data());
    file.tag()->removeAllPictures();
    for (const TagLib::FLAC::Picture::Type type : { TagLib::FLAC::Picture::FrontCover, TagLib::FLAC::Picture::BackCover, TagLib::FLAC::Picture::LeafletPage, TagLib::FLAC::Picture::LeafletPage }) {
      TagLib::FLAC::Picture *picture = new TagLib::FLAC::Picture();
      picture->setType(type);
      picture->setMimeType("image/png");
      picture->setData("data");
      file.tag()->addPicture(picture);
    }
    ASSERT_TRUE(file.save());
  }
  TagLib::Ogg::FieldListMap expected = OpusFields(r.fileName());

  Song song = ReadSongFromFile(r.fileName());
  song.set_title(u"New title"_s);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());

  const TagLib::Ogg::FieldListMap fields = OpusFields(r.fileName());
  EXPECT_EQ(TagLib::StringList("New title"), fields["TITLE"]);
  for (const char *key : { "ARTIST", "GENRE", "COMPOSER", "PERFORMER", "DATE", "CONDUCTOR", "LYRICIST", "BPM", "R128_TRACK_GAIN", "MY FIELD" }) {
    EXPECT_EQ(expected[key], fields[key]) << key;
  }
  TagLib::Ogg::Opus::File file(TagLibFileName(r.fileName()).data());
  ASSERT_EQ(4U, file.tag()->pictureList().size());
  EXPECT_EQ(TagLib::FLAC::Picture::BackCover, file.tag()->pictureList()[1]->type());
  EXPECT_EQ(TagLib::FLAC::Picture::LeafletPage, file.tag()->pictureList()[3]->type());

}

// A field which was changed is replaced, also when it had multiple values.
TEST_F(TaggerTest, TestOpusAudioFileSavingChangedTagReplacesAllValues) {

  TemporaryResource r(u":/audio/strawberry.opus"_s);
  SetOpusFields(r.fileName(), { { "ARTIST", "Artist 1" }, { "ARTIST", "Artist 2" }, { "COMPOSER", "Composer 1" }, { "COMPOSER", "Composer 2" }, { "DATE", "2020-05-17" } });

  Song song = ReadSongFromFile(r.fileName());
  song.set_artist(u"New artist"_s);
  song.set_composer(QString());
  song.set_year(2021);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());

  const TagLib::Ogg::FieldListMap fields = OpusFields(r.fileName());
  EXPECT_EQ(TagLib::StringList("New artist"), fields["ARTIST"]);
  EXPECT_FALSE(fields.contains("COMPOSER"));
  EXPECT_EQ(TagLib::StringList("2021"), fields["DATE"]);

}

// Most players read LYRICS, so plain lyrics of Opus, FLAC and Ogg Vorbis files are only saved in UNSYNCEDLYRICS when LYRICS has the synchronized lyrics.
void TaggerTest::TestPlainLyricsInLyricsField(const QString &resource) {

  SCOPED_TRACE(resource.toStdString());
  TemporaryResource r(resource);
  SetXiphFields(r.fileName(), { { "UNSYNCEDLYRICS", "old lyrics" }, { "LYRICS", "" } });

  EXPECT_TRUE(SaveLyricsToFile(u"plain lyrics"_s, r.fileName()).success());
  TagLib::Ogg::FieldListMap fields = XiphFields(r.fileName());
  EXPECT_EQ(TagLib::StringList("plain lyrics"), fields["LYRICS"]);
  EXPECT_FALSE(fields.contains("UNSYNCEDLYRICS"));
  EXPECT_EQ(u"plain lyrics"_s, ReadSongFromFile(r.fileName()).lyrics());

  EXPECT_TRUE(SaveSyncedLyricsToFile(u"[00:01.00]Line one"_s, r.fileName()).success());
  fields = XiphFields(r.fileName());
  EXPECT_EQ(TagLib::StringList("[00:01.00]Line one"), fields["LYRICS"]);
  EXPECT_EQ(TagLib::StringList("plain lyrics"), fields["UNSYNCEDLYRICS"]);

  // Saving other tags keeps both.
  Song song = ReadSongFromFile(r.fileName());
  song.set_title(u"New title"_s);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());
  fields = XiphFields(r.fileName());
  EXPECT_EQ(TagLib::StringList("[00:01.00]Line one"), fields["LYRICS"]);
  EXPECT_EQ(TagLib::StringList("plain lyrics"), fields["UNSYNCEDLYRICS"]);

  // LYRICS is free again.
  EXPECT_TRUE(SaveSyncedLyricsToFile(QString(), r.fileName()).success());
  fields = XiphFields(r.fileName());
  EXPECT_EQ(TagLib::StringList("plain lyrics"), fields["LYRICS"]);
  EXPECT_FALSE(fields.contains("UNSYNCEDLYRICS"));

  EXPECT_TRUE(SaveLyricsToFile(QString(), r.fileName()).success());
  fields = XiphFields(r.fileName());
  EXPECT_FALSE(fields.contains("LYRICS"));
  EXPECT_FALSE(fields.contains("UNSYNCEDLYRICS"));

}

TEST_F(TaggerTest, TestOpusAudioFileLyricsFields) {
  TestPlainLyricsInLyricsField(u":/audio/strawberry.opus"_s);
}

TEST_F(TaggerTest, TestFLACAudioFileLyricsFields) {
  TestPlainLyricsInLyricsField(u":/audio/strawberry.flac"_s);
}

TEST_F(TaggerTest, TestOggVorbisAudioFileLyricsFields) {
  TestPlainLyricsInLyricsField(u":/audio/strawberry.ogg"_s);
}

// Regression test: empty values were set as empty APE items, which are not written, but are counted in the number of items of the tag, so the number of items in the footer was wrong.
TEST_F(TaggerTest, TestWavPackAudioFileEmptyValuesAreNotCountedAsItems) {

  TemporaryResource r(u":/audio/strawberry.wv"_s);

  const auto check_items = [&r](const bool expect_values) {
    TagLib::WavPack::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    ASSERT_TRUE(file.hasAPETag());
    const TagLib::APE::Tag *tag = file.APETag();
    EXPECT_EQ(static_cast<unsigned int>(tag->itemListMap().size()), tag->footer()->itemCount());
    for (const char *key : { "ALBUM ARTIST", "COMPOSER", "GROUPING", "PERFORMER", "LYRICS" }) {
      SCOPED_TRACE(key);
      EXPECT_EQ(expect_values, tag->itemListMap().contains(key));
    }
  };

  Song song;
  song.set_title(u"Title"_s);
  song.set_albumartist(u"Album Artist"_s);
  song.set_composer(u"Composer"_s);
  song.set_grouping(u"Grouping"_s);
  song.set_performer(u"Performer"_s);
  song.set_lyrics(u"Lyrics"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  check_items(true);

  // Clearing the values removes the items.
  song.set_albumartist(QString());
  song.set_composer(QString());
  song.set_grouping(QString());
  song.set_performer(QString());
  song.set_lyrics(QString());
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  check_items(false);

}

TEST_F(TaggerTest, TestWavPackAudioFileSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.wv"_s);

  { // Stored as is
    const QString synced_lyrics = u"[00:01.00]Line one\n[00:02.50]Line two"_s;
    EXPECT_TRUE(WriteSyncedLyricsToFile(synced_lyrics, r.fileName()).success());
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(synced_lyrics, song.synced_lyrics());
  }

  { // Clear
    EXPECT_TRUE(WriteSyncedLyricsToFile(QString(), r.fileName()).success());
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_TRUE(song.synced_lyrics().isEmpty());
  }

}

TEST_F(TaggerTest, TestFLACAudioFileRating) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  {
    Song song;
    song.set_rating(0.4F);
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0.4F, song.rating());
  }

}

TEST_F(TaggerTest, TestWavPackAudioFileRating) {

  TemporaryResource r(u":/audio/strawberry.wv"_s);

  {
    Song song;
    song.set_rating(0.4F);
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0.4F, song.rating());
  }

}

TEST_F(TaggerTest, TestOggFLACAudioFileRating) {

  TemporaryResource r(u":/audio/strawberry.oga"_s);

  {
    Song song;
    song.set_rating(0.4F);
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0.4F, song.rating());
  }

}

TEST_F(TaggerTest, TestOggVorbisAudioFileRating) {

  TemporaryResource r(u":/audio/strawberry.ogg"_s);

  {
    Song song;
    song.set_rating(0.4F);
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0.4F, song.rating());
  }

}

TEST_F(TaggerTest, TestOggOpusAudioFileRating) {

  TemporaryResource r(u":/audio/strawberry.opus"_s);

  {
    Song song;
    song.set_rating(0.4F);
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0.4F, song.rating());
  }

}

TEST_F(TaggerTest, TestOggSpeexAudioFileRating) {

  TemporaryResource r(u":/audio/strawberry.spx"_s);

  {
    Song song;
    song.set_rating(0.4F);
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0.4F, song.rating());
  }

}

TEST_F(TaggerTest, TestASFAudioFileRating) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  {
    Song song;
    song.set_rating(0.4F);
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0.4F, song.rating());
  }

}

TEST_F(TaggerTest, TestASFAudioFilePlaycountAndRatingReplaced) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  {
    Song song;
    song.set_playcount(4);
    song.set_rating(0.4F);
    WriteSongPlaycountToFile(song, r.fileName());
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song;
    song.set_playcount(5);
    song.set_rating(0.8F);
    WriteSongPlaycountToFile(song, r.fileName());
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(5, song.playcount());
    EXPECT_EQ(0.8F, song.rating());
  }

}

// Regression test: The first value of an attribute was the last one after each saving, since TagLib writes the first value to another object than the others.
TEST_F(TaggerTest, TestASFAudioFileSavingKeepsOrderOfValues) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  QMap<QString, QStringList> properties;
  properties.insert(u"TITLE"_s, QStringList() << u"Title"_s);
  properties.insert(u"GENRE"_s, QStringList() << u"A"_s << u"B"_s << u"C"_s);
  properties.insert(u"COMPOSER"_s, QStringList() << u"D"_s << u"E"_s);
  ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(r.fileName(), properties).success());

  for (int i = 0; i < 3; ++i) {
    QMap<QString, QStringList> saved_properties;
    ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(r.fileName(), &saved_properties).success());
    EXPECT_EQ(properties.value(u"GENRE"_s), saved_properties.value(u"GENRE"_s)) << i;
    EXPECT_EQ(properties.value(u"COMPOSER"_s), saved_properties.value(u"COMPOSER"_s)) << i;
    ASSERT_TRUE(tagger_client_->SaveSongRatingBlocking(r.fileName(), 0.2F * static_cast<float>(i + 1)).success());
  }

}

// The tags as they are in the file have the values and types the text tags don't have.
TEST_F(TaggerTest, TestASFAudioFileRawTags) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->setTitle("Title");
    file.tag()->setArtist("Artist");
    file.tag()->setCopyright("Copyright");
    TagLib::ASF::AttributeList authors;
    authors.append(TagLib::ASF::Attribute(TagLib::String("Author A")));
    authors.append(TagLib::ASF::Attribute(TagLib::String("Author B")));
    file.tag()->setAttribute("Author", authors);
    file.tag()->setAttribute("WM/TrackNumber", TagLib::ASF::Attribute(static_cast<unsigned int>(3)));
    file.tag()->setAttribute("Own/Bool", TagLib::ASF::Attribute(true));
    file.tag()->setAttribute("Own/Number", TagLib::ASF::Attribute(static_cast<unsigned long long>(12345678901ULL)));
    file.tag()->setAttribute("Own/Data", TagLib::ASF::Attribute(TagLib::ByteVector("\x00\x01\x02 ", 4)));
    TagLib::ASF::Attribute stream_attribute(TagLib::String("Stream 2"));
    stream_attribute.setStream(2);
    file.tag()->setAttribute("Own/Stream", stream_attribute);
    ASSERT_TRUE(file.save());
  }

  TaggerTagLib tagger;
  QMap<QString, QStringList> raw_tags;
  ASSERT_TRUE(tagger.ReadRawTags(r.fileName(), &raw_tags).success());
  EXPECT_EQ(QStringList() << u"Title"_s, raw_tags.value(u"ASF:Content Description/Title"_s));
  EXPECT_EQ(2, raw_tags.value(u"ASF:Author"_s).count());
  EXPECT_TRUE(raw_tags.contains(u"ASF:Own/Data"_s));

  // Everything is replaced by other tags, and by nothing.
  for (const bool clear : {false, true}) {
    QMap<QString, QStringList> properties;
    if (!clear) {
      properties.insert(u"TITLE"_s, QStringList() << u"New"_s);
      properties.insert(u"ARTIST"_s, QStringList() << u"New"_s);
    }
    ASSERT_TRUE(tagger.WriteProperties(r.fileName(), properties).success());
    QMap<QString, QStringList> changed_tags;
    ASSERT_TRUE(tagger.ReadRawTags(r.fileName(), &changed_tags).success());
    EXPECT_NE(raw_tags, changed_tags);

    ASSERT_TRUE(tagger.WriteProperties(r.fileName(), raw_tags).success());
    QMap<QString, QStringList> restored_tags;
    ASSERT_TRUE(tagger.ReadRawTags(r.fileName(), &restored_tags).success());
    EXPECT_EQ(raw_tags, restored_tags);
  }

  // A file without any tags, everything which was added is removed again.
  {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->attributeListMap().clear();
    file.tag()->setTitle("");
    file.tag()->setArtist("");
    file.tag()->setCopyright("");
    ASSERT_TRUE(file.save());
  }
  QMap<QString, QStringList> no_tags;
  ASSERT_TRUE(tagger.ReadRawTags(r.fileName(), &no_tags).success());
  EXPECT_FALSE(no_tags.isEmpty());
  ASSERT_TRUE(tagger.WriteProperties(r.fileName(), raw_tags).success());
  // Text tags are ignored when there are raw tags.
  QMap<QString, QStringList> no_tags_with_text = no_tags;
  no_tags_with_text.insert(u"TITLE"_s, QStringList() << u"Text"_s);
  ASSERT_TRUE(tagger.WriteProperties(r.fileName(), no_tags_with_text).success());
  QMap<QString, QStringList> removed_tags;
  ASSERT_TRUE(tagger.ReadRawTags(r.fileName(), &removed_tags).success());
  EXPECT_EQ(no_tags, removed_tags);

  // Files of other types have only text tags.
  TemporaryResource flac(u":/audio/strawberry.flac"_s);
  QMap<QString, QStringList> flac_tags;
  EXPECT_TRUE(tagger.ReadRawTags(flac.fileName(), &flac_tags).success());
  EXPECT_TRUE(flac_tags.isEmpty());

}

TEST_F(TaggerTest, TestASFAudioFileWritePlaycountAndRating) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  {
    Song song;
    song.set_playcount(3);
    song.set_rating(0.6F);
    SaveTagsOptions save_tags_options;
    save_tags_options.setFlag(SaveTagsOption::Playcount);
    save_tags_options.setFlag(SaveTagsOption::Rating);
    TaggerReplyPtr reply = tagger_client_->WriteFileAsync(r.fileName(), song, save_tags_options, SaveTagCoverData());
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();
    EXPECT_TRUE(reply->result().success());
  }

  {
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(3, song.playcount());
    EXPECT_EQ(0.6F, song.rating());
  }

}

TEST_F(TaggerTest, TestASFAudioFileWritePlaycountAndRatingKeepsTags) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  {
    Song song;
    song.set_albumartist(u"strawberry album artist"_s);
    song.set_composer(u"strawberry composer"_s);
    EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());
  }

  // Saving only the play count and rating should not touch the other tags.
  {
    Song song;
    song.set_playcount(3);
    song.set_rating(0.6F);
    SaveTagsOptions save_tags_options;
    save_tags_options.setFlag(SaveTagsOption::Playcount);
    save_tags_options.setFlag(SaveTagsOption::Rating);
    TaggerReplyPtr reply = tagger_client_->WriteFileAsync(r.fileName(), song, save_tags_options, SaveTagCoverData());
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();
    EXPECT_TRUE(reply->result().success());
  }

  {
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"strawberry album artist"_s, song.albumartist());
    EXPECT_EQ(u"strawberry composer"_s, song.composer());
    EXPECT_EQ(3, song.playcount());
    EXPECT_EQ(0.6F, song.rating());
  }

}

TEST_F(TaggerTest, TestASFAudioFilePlaycountAndRatingRemoved) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  {
    Song song;
    song.set_playcount(4);
    song.set_rating(0.4F);
    WriteSongPlaycountToFile(song, r.fileName());
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song;
    song.set_playcount(0);
    song.set_rating(0.0F);
    WriteSongPlaycountToFile(song, r.fileName());
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0, song.playcount());
    EXPECT_LE(song.rating(), 0.0F);
  }

  {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    EXPECT_FALSE(file.tag()->contains("FMPS/Playcount"));
    EXPECT_FALSE(file.tag()->contains("FMPS/Rating"));
  }

}

TEST_F(TaggerTest, TestASFAudioFileReadDiscWithNumberOfDiscs) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  // The disc can include the number of discs.
  {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->setAttribute("WM/PartOfSet", TagLib::ASF::Attribute(TagLib::String("2/3")));
    ASSERT_TRUE(file.save());
  }
  EXPECT_EQ(2, ReadSongFromFile(r.fileName()).disc());

  // Some taggers write it as a number.
  {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->setAttribute("WM/PartOfSet", TagLib::ASF::Attribute(static_cast<unsigned int>(4)));
    ASSERT_TRUE(file.save());
  }
  EXPECT_EQ(4, ReadSongFromFile(r.fileName()).disc());

  // Written by Strawberry.
  Song song;
  song.set_disc(5);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(5, ReadSongFromFile(r.fileName()).disc());

}

// Regression test: the AcoustID and MusicBrainz IDs of ASF files were read without the spaces removed and the separators replaced, like they are for the other tag types.
TEST_F(TaggerTest, TestASFAudioFileReadIdsLikeOtherTags) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->setAttribute("WM/AlbumArtist", TagLib::ASF::Attribute(TagLib::String("Album artist")));
    file.tag()->setAttribute("Acoustid/Id", TagLib::ASF::Attribute(TagLib::String("acoustid1; acoustid2")));
    file.tag()->setAttribute("MusicBrainz/Artist Id", TagLib::ASF::Attribute(TagLib::String("artistid1; artistid2")));
    file.tag()->setAttribute("MusicBrainz/Album Id", TagLib::ASF::Attribute(TagLib::String("albumid")));
    ASSERT_TRUE(file.save());
  }

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"Album artist"_s, song.albumartist());
  EXPECT_EQ(u"acoustid1/acoustid2"_s, song.acoustid_id());
  EXPECT_EQ(u"artistid1/artistid2"_s, song.musicbrainz_artist_id());
  EXPECT_EQ(u"albumid"_s, song.musicbrainz_album_id());
  // Attributes the file doesn't have are not set.
  EXPECT_TRUE(song.musicbrainz_work_id().isEmpty());

}

// Regression test: the original year was written on every save, so an original release time with a date was replaced by the year, and the original release year was added.
TEST_F(TaggerTest, TestASFAudioFileWriteKeepsOriginalReleaseDate) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  const auto attribute_values = [&r](const char *attribute_name) {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    QStringList values;
    if (!file.isValid()) return values;
    const TagLib::ASF::AttributeListMap attributes_map = file.tag()->attributeListMap();
    if (!attributes_map.contains(attribute_name)) return values;
    for (const TagLib::ASF::Attribute &attribute : attributes_map[attribute_name]) {
      values << TaggerTagLib::TagLibStringToQString(attribute.toString());
    }
    return values;
  };

  {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->removeItem("WM/OriginalReleaseYear");
    file.tag()->setAttribute("WM/OriginalReleaseTime", TagLib::ASF::Attribute(TagLib::String("1999-05-12")));
    ASSERT_TRUE(file.save());
  }

  // Saving the tags keeps the date.
  Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(1999, song.originalyear());
  song.set_title(u"New Title"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(QStringList() << u"1999-05-12"_s, attribute_values("WM/OriginalReleaseTime"));
  EXPECT_TRUE(attribute_values("WM/OriginalReleaseYear").isEmpty());

  // A changed original year is written.
  song.set_originalyear(2001);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(QStringList() << u"2001"_s, attribute_values("WM/OriginalReleaseTime"));
  EXPECT_EQ(QStringList() << u"2001"_s, attribute_values("WM/OriginalReleaseYear"));
  EXPECT_EQ(2001, ReadSongFromFile(r.fileName()).originalyear());

  // No original year removes it.
  song.set_originalyear(-1);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_TRUE(attribute_values("WM/OriginalReleaseTime").isEmpty());
  EXPECT_TRUE(attribute_values("WM/OriginalReleaseYear").isEmpty());

}

// Regression test: the disc was written as a number, so the number of discs was removed on every save.
TEST_F(TaggerTest, TestASFAudioFileWriteDiscKeepsNumberOfDiscs) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  const auto disc_attributes = [&r]() {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    QStringList values;
    if (!file.isValid()) return values;
    const TagLib::ASF::AttributeListMap attributes_map = file.tag()->attributeListMap();
    if (!attributes_map.contains("WM/PartOfSet")) return values;
    for (const TagLib::ASF::Attribute &attribute : attributes_map["WM/PartOfSet"]) {
      values << TaggerTagLib::TagLibStringToQString(attribute.toString());
    }
    return values;
  };

  {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->setAttribute("WM/PartOfSet", TagLib::ASF::Attribute(TagLib::String("2/3")));
    ASSERT_TRUE(file.save());
  }

  // Saving the tags keeps the number of discs.
  Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(2, song.disc());
  song.set_title(u"New Title"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(QStringList() << u"2/3"_s, disc_attributes());

  // Changing the disc keeps the number of discs.
  song.set_disc(3);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(QStringList() << u"3/3"_s, disc_attributes());
  EXPECT_EQ(3, ReadSongFromFile(r.fileName()).disc());

  // A disc written as a number by another tagger is written as text.
  {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->setAttribute("WM/PartOfSet", TagLib::ASF::Attribute(static_cast<unsigned int>(4)));
    ASSERT_TRUE(file.save());
  }
  song.set_disc(4);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(QStringList() << u"4"_s, disc_attributes());

  // No disc removes it, like for the other tag types.
  song.set_disc(0);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_TRUE(disc_attributes().isEmpty());

}

TEST_F(TaggerTest, TestASFAudioFileReadLegacyPlaycountAndRating) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);

  // Older versions added a new value on every save, so the file has several values, and TagLib does not keep their order.
  {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->addAttribute("FMPS/Playcount", TagLib::ASF::Attribute(TagLib::String("4")));
    file.tag()->addAttribute("FMPS/Playcount", TagLib::ASF::Attribute(TagLib::String("5")));
    file.tag()->addAttribute("FMPS/Rating", TagLib::ASF::Attribute(TagLib::String("0.4")));
    file.tag()->addAttribute("FMPS/Rating", TagLib::ASF::Attribute(TagLib::String("0.8")));
    ASSERT_TRUE(file.save());
  }

  {
    const Song song = ReadSongFromFile(r.fileName());
    // The highest play count is the most recent, but for the rating it can't be known, so it can be either of them.
    EXPECT_EQ(5, song.playcount());
    EXPECT_TRUE(song.rating() == 0.4F || song.rating() == 0.8F);
  }

  // Saving again replaces all the old values.
  {
    Song song;
    song.set_playcount(6);
    song.set_rating(0.6F);
    WriteSongPlaycountToFile(song, r.fileName());
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    TagLib::ASF::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    EXPECT_EQ(1U, file.tag()->attribute("FMPS/Playcount").size());
    EXPECT_EQ(1U, file.tag()->attribute("FMPS/Rating").size());
  }

  {
    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(6, song.playcount());
    EXPECT_EQ(0.6F, song.rating());
  }

}

TEST_F(TaggerTest, TestMP3AudioFileRating) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    Song song;
    song.set_rating(0.4F);
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0.4F, song.rating());
  }

}

// Ratings computed with floats can be slightly lower, like 0.59999996 for 3 stars, which should still be written as 3 stars.
TEST_F(TaggerTest, TestMP3AudioFilePOPMRatingRounding) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  const auto popm_rating = [&r]() {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    if (!file.isValid() || !file.hasID3v2Tag()) return -1;
    const TagLib::ID3v2::FrameList frames = file.ID3v2Tag()->frameListMap()["POPM"];
    if (frames.isEmpty()) return -1;
    const TagLib::ID3v2::PopularimeterFrame *frame = dynamic_cast<TagLib::ID3v2::PopularimeterFrame*>(frames.front());
    return frame ? frame->rating() : -1;
  };

  const QList<QPair<float, int>> ratings = QList<QPair<float, int>>()
    << qMakePair(1.0F / 5.0F, 0x01)
    << qMakePair(2.0F / 5.0F, 0x40)
    << qMakePair(0.59999996F, 0x80)
    << qMakePair(3.0F / 5.0F, 0x80)
    << qMakePair(0.79999995F, 0xC0)
    << qMakePair(0.99999994F, 0xFF)
    << qMakePair(0.5F, 0x40);

  for (const QPair<float, int> &rating : ratings) {
    Song song;
    song.set_rating(rating.first);
    WriteSongRatingToFile(song, r.fileName());
    EXPECT_EQ(rating.second, popm_rating()) << "Rating " << rating.first;
  }

}

TEST_F(TaggerTest, TestMP4AudioFileRating) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);

  {
    Song song;
    song.set_rating(0.4F);
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0.4F, song.rating());
  }

}

TEST_F(TaggerTest, TestWAVAudioFileRating) {

  TemporaryResource r(u":/audio/strawberry.wav"_s);

  {
    Song song;
    song.set_rating(0.4F);
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0.4F, song.rating());
  }

}

// Regression test: DSF, DSDIFF and TrueAudio files store the tags in an ID3v2 tag, but only the tags which TagLib has for all files were read and written, and the play count and rating could not be saved.
TEST_F(TaggerTest, TestID3v2FilesReadAndWriteTags) {

  QStringList resources;
#ifdef HAVE_TAGLIB_DSFFILE
  resources << u":/audio/strawberry.dsf"_s;
#endif
#ifdef HAVE_TAGLIB_DSDIFFFILE
  resources << u":/audio/strawberry.dff"_s;
#endif
  resources << u":/audio/strawberry.tta"_s;

  for (const QString &resource : std::as_const(resources)) {

    SCOPED_TRACE(resource.toStdString());
    TemporaryResource r(resource);

    {
      Song song;
      song.set_title(u"Title"_s);
      song.set_artist(u"Artist"_s);
      song.set_album(u"Album"_s);
      song.set_albumartist(u"Album Artist"_s);
      song.set_composer(u"Composer"_s);
      song.set_grouping(u"Grouping"_s);
      song.set_track(3);
      song.set_disc(2);
      song.set_year(2001);
      song.set_compilation(true);
      song.set_lyrics(u"Lyrics"_s);
      ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
    }

    {
      const Song song = ReadSongFromFile(r.fileName());
      EXPECT_EQ(u"Title"_s, song.title());
      EXPECT_EQ(u"Artist"_s, song.artist());
      EXPECT_EQ(u"Album"_s, song.album());
      EXPECT_EQ(u"Album Artist"_s, song.albumartist());
      EXPECT_EQ(u"Composer"_s, song.composer());
      EXPECT_EQ(u"Grouping"_s, song.grouping());
      EXPECT_EQ(3, song.track());
      EXPECT_EQ(2, song.disc());
      EXPECT_EQ(2001, song.year());
      EXPECT_TRUE(song.compilation());
      EXPECT_EQ(u"Lyrics"_s, song.lyrics());
    }

    // The total of the track number is kept.
    // The properties are of the file, FileRef only has properties() and setProperties() since TagLib 2.
    {
      TagLib::FileRef fileref(TagLibFileName(r.fileName()).data());
      ASSERT_FALSE(fileref.isNull());
      TagLib::PropertyMap properties = fileref.file()->properties();
      properties.replace("TRACKNUMBER", TagLib::StringList("3/12"));
      fileref.file()->setProperties(properties);
      ASSERT_TRUE(fileref.save());
    }
    {
      Song song = ReadSongFromFile(r.fileName());
      ASSERT_EQ(3, song.track());
      song.set_title(u"New Title"_s);
      ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
      TagLib::FileRef fileref(TagLibFileName(r.fileName()).data());
      ASSERT_FALSE(fileref.isNull());
      EXPECT_EQ(TagLib::StringList("3/12"), fileref.file()->properties()["TRACKNUMBER"]);
    }

    // The play count and rating are saved.
    {
      Song song;
      song.set_playcount(4);
      song.set_rating(0.6F);
      WriteSongPlaycountToFile(song, r.fileName());
      WriteSongRatingToFile(song, r.fileName());
      const Song song_read = ReadSongFromFile(r.fileName());
      EXPECT_EQ(4U, song_read.playcount());
      EXPECT_EQ(0.6F, song_read.rating());
      EXPECT_EQ(u"New Title"_s, song_read.title());
    }

  }

}

TEST_F(TaggerTest, TestAIFFAudioFileRating) {

  TemporaryResource r(u":/audio/strawberry.aif"_s);

  {
    Song song;
    song.set_rating(0.4F);
    WriteSongRatingToFile(song, r.fileName());
  }

  {
    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(0.4F, song.rating());
  }

}

// Regression test: a rating below 0, which is sent when the rating is cleared, was not saved, so the rating in the file was read again on the next scan.
TEST_F(TaggerTest, TestClearedRatingIsRemoved) {

  const auto file_data = [](const QString &filename) {
    QFile file(filename);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
  };

  // The list is a variable, the range of a range-based for loop over a temporary list with operator<<() is the reference returned by operator<<(), and the temporary list is destroyed before the loop.
  const QStringList resources = QStringList() << u":/audio/strawberry.mp3"_s << u":/audio/strawberry.flac"_s << u":/audio/strawberry.m4a"_s << u":/audio/strawberry.wv"_s << u":/audio/strawberry.ogg"_s << u":/audio/strawberry.oga"_s << u":/audio/strawberry.opus"_s << u":/audio/strawberry.spx"_s << u":/audio/strawberry.asf"_s << u":/audio/strawberry.wav"_s << u":/audio/strawberry.aif"_s;
  for (const QString &resource : resources) {

    SCOPED_TRACE(resource.toStdString());
    TemporaryResource r(resource);

    // Both -1 and 0 clear the rating.
    for (const float cleared_rating : { -1.0F, 0.0F }) {
      SCOPED_TRACE(cleared_rating);
      Song song;
      song.set_rating(0.4F);
      WriteSongRatingToFile(song, r.fileName());
      ASSERT_EQ(0.4F, ReadSongFromFile(r.fileName()).rating());
      song.set_rating(cleared_rating);
      WriteSongRatingToFile(song, r.fileName());
      EXPECT_LE(ReadSongFromFile(r.fileName()).rating(), 0.0F);
    }

    // Clearing the rating of a file without a rating doesn't write the file.
    const QByteArray data = file_data(r.fileName());
    ASSERT_FALSE(data.isEmpty());
    Song song;
    song.set_rating(-1.0F);
    WriteSongRatingToFile(song, r.fileName());
    EXPECT_EQ(data, file_data(r.fileName()));

  }

}

// Clearing the rating keeps the play count of the POPM frame, and only clears the rating of it.
TEST_F(TaggerTest, TestMP3AudioFileClearedRatingKeepsPOPMPlaycount) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  Song song;
  song.set_playcount(3);
  song.set_rating(0.8F);
  WriteSongPlaycountToFile(song, r.fileName());
  WriteSongRatingToFile(song, r.fileName());

  song.set_rating(-1.0F);
  WriteSongRatingToFile(song, r.fileName());

  {
    // The file is closed before reading it again, since TagLib doesn't allow other handles to the file on Windows while it's open for writing.
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    ASSERT_TRUE(file.hasID3v2Tag());
    EXPECT_EQ(nullptr, TagLib::ID3v2::UserTextIdentificationFrame::find(file.ID3v2Tag(), "FMPS_Rating"));
    const TagLib::ID3v2::FrameList frames = file.ID3v2Tag()->frameList("POPM");
    ASSERT_FALSE(frames.isEmpty());
    const TagLib::ID3v2::PopularimeterFrame *frame = dynamic_cast<TagLib::ID3v2::PopularimeterFrame*>(frames.front());
    ASSERT_NE(nullptr, frame);
    EXPECT_EQ(0, frame->rating());
    EXPECT_EQ(3U, frame->counter());
  }

  const Song song_read = ReadSongFromFile(r.fileName());
  EXPECT_LE(song_read.rating(), 0.0F);
  EXPECT_EQ(3U, song_read.playcount());

}

// Regression test: saving a play count of 0 added a FMPS_Playcount frame and a POPM frame to ID3v2 tags, while the other formats remove the play count.
TEST_F(TaggerTest, TestID3v2FilesZeroPlaycountIsRemoved) {

  for (const QString &resource : QStringList({ u":/audio/strawberry.mp3"_s, u":/audio/strawberry.wav"_s, u":/audio/strawberry.tta"_s })) {
    SCOPED_TRACE(resource.toStdString());
    TemporaryResource r(resource);

    const auto frame_counts = [&r]() {
      TagLib::FileRef fileref(TagLibFileName(r.fileName()).data());
      TagLib::ID3v2::Tag *tag = nullptr;
      if (TagLib::MPEG::File *file_mpeg = dynamic_cast<TagLib::MPEG::File*>(fileref.file())) tag = file_mpeg->ID3v2Tag();
      else if (TagLib::RIFF::WAV::File *file_wav = dynamic_cast<TagLib::RIFF::WAV::File*>(fileref.file())) tag = file_wav->ID3v2Tag();
      else if (TagLib::TrueAudio::File *file_tta = dynamic_cast<TagLib::TrueAudio::File*>(fileref.file())) tag = file_tta->ID3v2Tag();
      if (!tag) return qMakePair(0, 0);
      int txxx = 0;
      for (TagLib::ID3v2::Frame *frame : tag->frameList("TXXX")) {
        const TagLib::ID3v2::UserTextIdentificationFrame *frame_txxx = dynamic_cast<TagLib::ID3v2::UserTextIdentificationFrame*>(frame);
        if (frame_txxx && frame_txxx->description() == "FMPS_Playcount") ++txxx;
      }
      return qMakePair(txxx, static_cast<int>(tag->frameList("POPM").size()));
    };

    // A play count of 0 doesn't add frames.
    {
      Song song;
      song.set_playcount(0);
      WriteSongPlaycountToFile(song, r.fileName());
      EXPECT_EQ(qMakePair(0, 0), frame_counts());
      EXPECT_EQ(0U, ReadSongFromFile(r.fileName()).playcount());
    }

    // A play count of 0 with a rating, saved together, only adds the rating.
    {
      Song song;
      song.set_playcount(0);
      song.set_rating(0.6F);
      SaveTagsOptions save_tags_options;
      save_tags_options.setFlag(SaveTagsOption::Playcount);
      save_tags_options.setFlag(SaveTagsOption::Rating);
      TaggerReplyPtr reply = tagger_client_->WriteFileAsync(r.fileName(), song, save_tags_options, SaveTagCoverData());
      QEventLoop loop;
      QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
      loop.exec();
      EXPECT_TRUE(reply->result().success());
      EXPECT_EQ(qMakePair(0, 1), frame_counts());
      const Song song_read = ReadSongFromFile(r.fileName());
      EXPECT_EQ(0U, song_read.playcount());
      EXPECT_EQ(0.6F, song_read.rating());
    }

    // Saving a play count of 0 removes the play count, and keeps the rating.
    {
      Song song;
      song.set_playcount(7);
      WriteSongPlaycountToFile(song, r.fileName());
      EXPECT_EQ(qMakePair(1, 1), frame_counts());
      song.set_playcount(0);
      WriteSongPlaycountToFile(song, r.fileName());
      EXPECT_EQ(qMakePair(0, 1), frame_counts());
      const Song song_read = ReadSongFromFile(r.fileName());
      EXPECT_EQ(0U, song_read.playcount());
      EXPECT_EQ(0.6F, song_read.rating());
    }
  }

}

// Regression test: only the first TXXX frame with the description was removed when saving, so with a duplicate frame from another tagger, the duplicate was then the first frame and was read instead of the saved value.
TEST_F(TaggerTest, TestMP3AudioFileDuplicateUserTextFramesAreReplaced) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  const auto user_text_values = [&r](const char *description) {
    QStringList values;
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    if (!file.isValid() || !file.hasID3v2Tag()) return values;
    for (TagLib::ID3v2::Frame *frame : file.ID3v2Tag()->frameList("TXXX")) {
      const TagLib::ID3v2::UserTextIdentificationFrame *user_text_frame = dynamic_cast<const TagLib::ID3v2::UserTextIdentificationFrame*>(frame);
      if (user_text_frame && user_text_frame->description() == description && user_text_frame->fieldList().size() > 1) {
        values << TaggerTagLib::TagLibStringToQString(user_text_frame->fieldList()[1]);
      }
    }
    return values;
  };

  const auto add_user_text_frame = [](TagLib::ID3v2::Tag *tag, const char *description, const char *value) {
    TagLib::ID3v2::UserTextIdentificationFrame *frame = new TagLib::ID3v2::UserTextIdentificationFrame(TagLib::String::UTF8);
    frame->setDescription(description);
    frame->setText(value);
    tag->addFrame(frame);
  };

  // Duplicate frames, like from another tagger.
  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    add_user_text_frame(tag, "FMPS_Rating", "0.2");
    add_user_text_frame(tag, "FMPS_Rating", "0.4");
    add_user_text_frame(tag, "FMPS_Playcount", "2");
    add_user_text_frame(tag, "FMPS_Playcount", "4");
    ASSERT_TRUE(file.save(TagLib::MPEG::File::ID3v2));
  }
  ASSERT_EQ(2, user_text_values("FMPS_Rating").size());
  ASSERT_EQ(2, user_text_values("FMPS_Playcount").size());

  Song song;
  song.set_rating(0.8F);
  song.set_playcount(7);
  WriteSongRatingToFile(song, r.fileName());
  WriteSongPlaycountToFile(song, r.fileName());
  EXPECT_EQ(QStringList() << u"0.8"_s, user_text_values("FMPS_Rating"));
  EXPECT_EQ(QStringList() << u"7"_s, user_text_values("FMPS_Playcount"));
  const Song song_read = ReadSongFromFile(r.fileName());
  EXPECT_EQ(0.8F, song_read.rating());
  EXPECT_EQ(7U, song_read.playcount());

  // Clearing the rating removes all the rating frames.
  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    add_user_text_frame(file.ID3v2Tag(true), "FMPS_Rating", "0.2");
    ASSERT_TRUE(file.save(TagLib::MPEG::File::ID3v2));
  }
  ASSERT_EQ(2, user_text_values("FMPS_Rating").size());
  song.set_rating(-1.0F);
  WriteSongRatingToFile(song, r.fileName());
  EXPECT_TRUE(user_text_values("FMPS_Rating").isEmpty());

}

TEST_F(TaggerTest, TestFLACAudioFileSaveLyrics) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  TestSaveLyrics(r.fileName());

}

TEST_F(TaggerTest, TestWavPackAudioFileSaveLyrics) {

  TemporaryResource r(u":/audio/strawberry.wv"_s);
  TestSaveLyrics(r.fileName());

}

TEST_F(TaggerTest, TestOggFLACAudioFileSaveLyrics) {

  TemporaryResource r(u":/audio/strawberry.oga"_s);
  TestSaveLyrics(r.fileName());

}

TEST_F(TaggerTest, TestOggVorbisAudioFileSaveLyrics) {

  TemporaryResource r(u":/audio/strawberry.ogg"_s);
  TestSaveLyrics(r.fileName());

}

TEST_F(TaggerTest, TestOggOpusAudioFileSaveLyrics) {

  TemporaryResource r(u":/audio/strawberry.opus"_s);
  TestSaveLyrics(r.fileName());

}

TEST_F(TaggerTest, TestOggSpeexAudioFileSaveLyrics) {

  TemporaryResource r(u":/audio/strawberry.spx"_s);
  TestSaveLyrics(r.fileName());

}

TEST_F(TaggerTest, TestASFAudioFileSaveLyrics) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);
  TestSaveLyrics(r.fileName());

}

TEST_F(TaggerTest, TestMP3AudioFileSaveLyrics) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  TestSaveLyrics(r.fileName());

}

TEST_F(TaggerTest, TestMP4AudioFileSaveLyrics) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);
  TestSaveLyrics(r.fileName());

}

TEST_F(TaggerTest, TestFLACAudioFileSaveSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  TestSaveSyncedLyrics(r.fileName());

}

TEST_F(TaggerTest, TestWavPackAudioFileSaveSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.wv"_s);
  TestSaveSyncedLyrics(r.fileName());

}

TEST_F(TaggerTest, TestOggFLACAudioFileSaveSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.oga"_s);
  TestSaveSyncedLyrics(r.fileName());

}

TEST_F(TaggerTest, TestOggVorbisAudioFileSaveSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.ogg"_s);
  TestSaveSyncedLyrics(r.fileName());

}

TEST_F(TaggerTest, TestOggOpusAudioFileSaveSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.opus"_s);
  TestSaveSyncedLyrics(r.fileName());

}

TEST_F(TaggerTest, TestOggSpeexAudioFileSaveSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.spx"_s);
  TestSaveSyncedLyrics(r.fileName());

}

TEST_F(TaggerTest, TestMP3AudioFileSaveSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  TestSaveSyncedLyrics(r.fileName());

}

TEST_F(TaggerTest, TestMP3AudioFileSaveInvalidSyncedLyrics) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  // Synchronized lyrics are converted to SYLT frames for ID3v2, so they need to be valid LRC, and the existing ones are kept otherwise.
  EXPECT_TRUE(SaveSyncedLyricsToFile(u"[00:01.00]Line one"_s, r.fileName()).success());
  EXPECT_FALSE(SaveSyncedLyricsToFile(u"Not LRC"_s, r.fileName()).success());

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"[00:01.00]Line one"_s, song.synced_lyrics());

}

TEST_F(TaggerTest, TestMP4AudioFileSaveSyncedLyricsUnsupported) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);
  EXPECT_FALSE(SaveSyncedLyricsToFile(u"[00:01.00]Line one"_s, r.fileName()).success());

}

TEST_F(TaggerTest, TestASFAudioFileSaveSyncedLyricsUnsupported) {

  TemporaryResource r(u":/audio/strawberry.asf"_s);
  EXPECT_FALSE(SaveSyncedLyricsToFile(u"[00:01.00]Line one"_s, r.fileName()).success());

}

TEST_F(TaggerTest, TestFLACAudioFileCover) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;

  QImage original_image;
  EXPECT_TRUE(original_image.load(cover_filename));

  TaggerResult result = WriteCoverToFile(r.fileName(), cover_filename);
  EXPECT_TRUE(result.success());

  const QImage new_image = ReadCoverFromFile(r.fileName());
  EXPECT_TRUE(!new_image.isNull());
  EXPECT_EQ(new_image, original_image);

}

TEST_F(TaggerTest, TestCoverThatCannotBeLoadedKeepsExistingCover) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;

  QImage original_image;
  EXPECT_TRUE(original_image.load(cover_filename));

  EXPECT_TRUE(WriteCoverToFile(r.fileName(), cover_filename).success());

  // A cover file that does not exist.
  EXPECT_FALSE(WriteCoverToFile(r.fileName(), SaveTagCoverData(u"/nonexistent/strawberry-cover.png"_s)).success());
  EXPECT_EQ(ReadCoverFromFile(r.fileName()), original_image);

  // Cover data that is not an image.
  EXPECT_FALSE(WriteCoverToFile(r.fileName(), SaveTagCoverData(QByteArray("not an image"))).success());
  EXPECT_EQ(ReadCoverFromFile(r.fileName()), original_image);

  // Corrupt cover data with a JPEG or PNG mimetype.
  EXPECT_FALSE(WriteCoverToFile(r.fileName(), SaveTagCoverData(QByteArray("\xff\xd8\xff\xe0 not a JPEG"), u"image/jpeg"_s)).success());
  EXPECT_EQ(ReadCoverFromFile(r.fileName()), original_image);

  QFile cover_file(cover_filename);
  ASSERT_TRUE(cover_file.open(QIODevice::ReadOnly));
  const QByteArray png_data = cover_file.readAll();
  cover_file.close();
  EXPECT_FALSE(WriteCoverToFile(r.fileName(), SaveTagCoverData(png_data.left(png_data.size() / 2), u"image/png"_s)).success());
  EXPECT_EQ(ReadCoverFromFile(r.fileName()), original_image);

  // Data with the wrong mimetype is converted.
  EXPECT_TRUE(WriteCoverToFile(r.fileName(), SaveTagCoverData(png_data, u"image/jpeg"_s)).success());
  EXPECT_FALSE(ReadCoverFromFile(r.fileName()).isNull());

}

TEST_F(TaggerTest, TestEmptyCoverRemovesCover) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;

  EXPECT_TRUE(WriteCoverToFile(r.fileName(), cover_filename).success());
  EXPECT_FALSE(ReadCoverFromFile(r.fileName()).isNull());

  EXPECT_TRUE(WriteCoverToFile(r.fileName(), SaveTagCoverData()).success());
  EXPECT_TRUE(ReadCoverFromFile(r.fileName()).isNull());

}

constexpr char kBackCoverData[] = "back cover";

TagLib::FLAC::Picture *CreateBackCoverPicture() {

  TagLib::FLAC::Picture *picture = new TagLib::FLAC::Picture();
  picture->setType(TagLib::FLAC::Picture::BackCover);
  picture->setMimeType("image/png");
  picture->setData(TagLib::ByteVector(kBackCoverData));
  return picture;

}

int BackCoverCount(const TagLib::List<TagLib::FLAC::Picture*> &pictures) {

  int count = 0;
  for (const TagLib::FLAC::Picture *picture : pictures) {
    if (picture->type() == TagLib::FLAC::Picture::BackCover && picture->data() == TagLib::ByteVector(kBackCoverData)) ++count;
  }
  return count;

}

int ID3v2BackCoverCount(const QString &filename) {

  TagLib::MPEG::File file(TagLibFileName(filename).data());
  if (!file.isValid() || !file.ID3v2Tag()) return -1;
  int count = 0;
  const TagLib::ID3v2::FrameList frames = file.ID3v2Tag()->frameList("APIC");
  for (TagLib::ID3v2::Frame *frame : frames) {
    const TagLib::ID3v2::AttachedPictureFrame *picture = dynamic_cast<const TagLib::ID3v2::AttachedPictureFrame*>(frame);
    if (picture && picture->type() == TagLib::ID3v2::AttachedPictureFrame::BackCover && picture->picture() == TagLib::ByteVector(kBackCoverData)) ++count;
  }
  return count;

}

// Setting and removing the cover only replaces the front cover, the other pictures, like the back cover, are kept.
TEST_F(TaggerTest, TestMP3AudioFileCoverKeepsOtherPictures) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;
  QImage original_image;
  ASSERT_TRUE(original_image.load(cover_filename));

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::AttachedPictureFrame *frame = new TagLib::ID3v2::AttachedPictureFrame();
    frame->setType(TagLib::ID3v2::AttachedPictureFrame::BackCover);
    frame->setMimeType("image/png");
    frame->setPicture(TagLib::ByteVector(kBackCoverData));
    file.ID3v2Tag(true)->addFrame(frame);
    ASSERT_TRUE(file.save());
  }

  // The front cover is read, not the back cover before it.
  ASSERT_TRUE(WriteCoverToFile(r.fileName(), cover_filename).success());
  EXPECT_EQ(1, ID3v2BackCoverCount(r.fileName()));
  EXPECT_EQ(original_image, ReadCoverFromFile(r.fileName()));
  EXPECT_TRUE(ReadSongFromFile(r.fileName()).art_embedded());

  ASSERT_TRUE(WriteCoverToFile(r.fileName(), SaveTagCoverData()).success());
  EXPECT_EQ(1, ID3v2BackCoverCount(r.fileName()));
  EXPECT_TRUE(ReadCoverFromFile(r.fileName()).isNull());
  EXPECT_FALSE(ReadSongFromFile(r.fileName()).art_embedded());

}

// Returns a small PNG image in one color, to tell pictures apart.
QByteArray ColorPNGData(const QColor &color) {

  QImage image(8, 8, QImage::Format_RGB32);
  image.fill(color);
  QByteArray data;
  QBuffer buffer(&data);
  buffer.open(QIODevice::WriteOnly);
  image.save(&buffer, "PNG");
  return data;

}

// Regression test: the cover of FLAC files was only read from the pictures of the FLAC file, not from the pictures in the Vorbis comment, which TagLib reads from METADATA_BLOCK_PICTURE and COVERART fields.
TEST_F(TaggerTest, TestFLACAudioFileCoverInVorbisCommentIsRead) {

  const QByteArray red_data = ColorPNGData(Qt::red);
  const QByteArray blue_data = ColorPNGData(Qt::blue);
  const QImage red_image = QImage::fromData(red_data);
  const QImage blue_image = QImage::fromData(blue_data);
  ASSERT_FALSE(red_image.isNull());
  ASSERT_FALSE(blue_image.isNull());

  const auto new_picture = [](const QByteArray &data) {
    TagLib::FLAC::Picture *picture = new TagLib::FLAC::Picture();
    picture->setType(TagLib::FLAC::Picture::FrontCover);
    picture->setMimeType("image/png");
    picture->setData(TagLib::ByteVector(data.constData(), static_cast<uint>(data.size())));
    return picture;
  };

  // A METADATA_BLOCK_PICTURE field in the Vorbis comment.
  {
    TemporaryResource r(u":/audio/strawberry.flac"_s);
    {
      TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
      ASSERT_TRUE(file.isValid());
      file.removePictures();
      file.xiphComment(true)->removeAllPictures();
      file.xiphComment()->addPicture(new_picture(red_data));
      ASSERT_TRUE(file.save());
    }
    EXPECT_TRUE(ReadSongFromFile(r.fileName()).art_embedded());
    EXPECT_EQ(red_image, ReadCoverFromFile(r.fileName()));

    // The picture of the FLAC file is used before the picture in the Vorbis comment.
    {
      TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
      ASSERT_TRUE(file.isValid());
      file.addPicture(new_picture(blue_data));
      ASSERT_TRUE(file.save());
    }
    EXPECT_TRUE(ReadSongFromFile(r.fileName()).art_embedded());
    EXPECT_EQ(blue_image, ReadCoverFromFile(r.fileName()));
  }

  // The old COVERART field in the Vorbis comment.
  {
    TemporaryResource r(u":/audio/strawberry.flac"_s);
    {
      TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
      ASSERT_TRUE(file.isValid());
      file.removePictures();
      file.xiphComment(true)->removeAllPictures();
      file.xiphComment()->addField("COVERART", TagLib::String(TagLib::ByteVector(red_data.constData(), static_cast<uint>(red_data.size())).toBase64()));
      ASSERT_TRUE(file.save());
    }
    EXPECT_TRUE(ReadSongFromFile(r.fileName()).art_embedded());
    EXPECT_EQ(red_image, ReadCoverFromFile(r.fileName()));
  }

}

// The old COVERART field is read as a picture by TagLib, so it's read without reading the field.
TEST_F(TaggerTest, TestOggVorbisAudioFileCoverInCoverArtFieldIsRead) {

  TemporaryResource r(u":/audio/strawberry.ogg"_s);
  const QByteArray red_data = ColorPNGData(Qt::red);
  const QImage red_image = QImage::fromData(red_data);
  ASSERT_FALSE(red_image.isNull());

  {
    TagLib::Ogg::Vorbis::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->removeAllPictures();
    file.tag()->addField("COVERART", TagLib::String(TagLib::ByteVector(red_data.constData(), static_cast<uint>(red_data.size())).toBase64()));
    ASSERT_TRUE(file.save());
  }

  EXPECT_TRUE(ReadSongFromFile(r.fileName()).art_embedded());
  EXPECT_EQ(red_image, ReadCoverFromFile(r.fileName()));

}

void AddID3v2Picture(TagLib::ID3v2::Tag *tag, const TagLib::ID3v2::AttachedPictureFrame::Type type, const QByteArray &data) {

  TagLib::ID3v2::AttachedPictureFrame *frame = new TagLib::ID3v2::AttachedPictureFrame();
  frame->setType(type);
  frame->setMimeType("image/png");
  frame->setPicture(TagLib::ByteVector(data.constData(), static_cast<uint>(data.size())));
  tag->addFrame(frame);

}

// The front cover is preferred over a picture of type other before it, a picture of type other is used when there's no front cover.
TEST_F(TaggerTest, TestMP3AudioFileCoverPrefersFrontCoverOverOther) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    AddID3v2Picture(file.ID3v2Tag(true), TagLib::ID3v2::AttachedPictureFrame::Other, ColorPNGData(Qt::red));
    AddID3v2Picture(file.ID3v2Tag(true), TagLib::ID3v2::AttachedPictureFrame::FrontCover, ColorPNGData(Qt::blue));
    ASSERT_TRUE(file.save());
  }
  QImage image = ReadCoverFromFile(r.fileName());
  ASSERT_FALSE(image.isNull());
  EXPECT_EQ(QColor(Qt::blue), image.pixelColor(0, 0));

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    const TagLib::ID3v2::FrameList frames = file.ID3v2Tag()->frameList("APIC");
    for (TagLib::ID3v2::Frame *frame : frames) {
      const TagLib::ID3v2::AttachedPictureFrame *picture = dynamic_cast<const TagLib::ID3v2::AttachedPictureFrame*>(frame);
      if (picture && picture->type() == TagLib::ID3v2::AttachedPictureFrame::FrontCover) file.ID3v2Tag()->removeFrame(frame);
    }
    ASSERT_TRUE(file.save());
  }
  image = ReadCoverFromFile(r.fileName());
  ASSERT_FALSE(image.isNull());
  EXPECT_EQ(QColor(Qt::red), image.pixelColor(0, 0));
  EXPECT_TRUE(ReadSongFromFile(r.fileName()).art_embedded());

}

// An empty front cover is not embedded art, it can't be loaded.
TEST_F(TaggerTest, TestMP3AudioFileEmptyFrontCoverIsNotEmbeddedArt) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    AddID3v2Picture(file.ID3v2Tag(true), TagLib::ID3v2::AttachedPictureFrame::FrontCover, QByteArray());
    ASSERT_TRUE(file.save());
  }
  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    ASSERT_EQ(1U, file.ID3v2Tag()->frameList("APIC").size());
  }

  EXPECT_FALSE(ReadSongFromFile(r.fileName()).art_embedded());

}

TEST_F(TaggerTest, TestFLACAudioFileCoverKeepsOtherPictures) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;
  QImage original_image;
  ASSERT_TRUE(original_image.load(cover_filename));

  {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.addPicture(CreateBackCoverPicture());
    ASSERT_TRUE(file.save());
  }

  ASSERT_TRUE(WriteCoverToFile(r.fileName(), cover_filename).success());
  {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    EXPECT_EQ(1, BackCoverCount(file.pictureList()));
  }
  EXPECT_EQ(original_image, ReadCoverFromFile(r.fileName()));

  ASSERT_TRUE(WriteCoverToFile(r.fileName(), SaveTagCoverData()).success());
  {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    EXPECT_EQ(1, BackCoverCount(file.pictureList()));
  }
  EXPECT_TRUE(ReadCoverFromFile(r.fileName()).isNull());

}

TEST_F(TaggerTest, TestOggVorbisAudioFileCoverKeepsOtherPictures) {

  TemporaryResource r(u":/audio/strawberry.ogg"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;
  QImage original_image;
  ASSERT_TRUE(original_image.load(cover_filename));

  {
    TagLib::Ogg::Vorbis::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->addPicture(CreateBackCoverPicture());
    ASSERT_TRUE(file.save());
  }

  ASSERT_TRUE(WriteCoverToFile(r.fileName(), cover_filename).success());
  {
    TagLib::Ogg::Vorbis::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    EXPECT_EQ(1, BackCoverCount(file.tag()->pictureList()));
  }
  EXPECT_EQ(original_image, ReadCoverFromFile(r.fileName()));

  ASSERT_TRUE(WriteCoverToFile(r.fileName(), SaveTagCoverData()).success());
  {
    TagLib::Ogg::Vorbis::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    EXPECT_EQ(1, BackCoverCount(file.tag()->pictureList()));
  }
  EXPECT_TRUE(ReadCoverFromFile(r.fileName()).isNull());

}

TEST_F(TaggerTest, TestOggVorbisAudioFileCover) {

  TemporaryResource r(u":/audio/strawberry.ogg"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;

  QImage original_image;
  EXPECT_TRUE(original_image.load(cover_filename));

  TaggerResult result = WriteCoverToFile(r.fileName(), cover_filename);
  EXPECT_TRUE(result.success());

  const QImage new_image = ReadCoverFromFile(r.fileName());
  EXPECT_TRUE(!new_image.isNull());
  EXPECT_EQ(new_image, original_image);

}

TEST_F(TaggerTest, TestOggOpusAudioFileCover) {

  TemporaryResource r(u":/audio/strawberry.opus"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;

  QImage original_image;
  EXPECT_TRUE(original_image.load(cover_filename));

  TaggerResult result = WriteCoverToFile(r.fileName(), cover_filename);
  EXPECT_TRUE(result.success());

  const QImage new_image = ReadCoverFromFile(r.fileName());
  EXPECT_TRUE(!new_image.isNull());
  EXPECT_EQ(new_image, original_image);

}

TEST_F(TaggerTest, TestOggSpeexAudioFileCover) {

  TemporaryResource r(u":/audio/strawberry.spx"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;

  QImage original_image;
  EXPECT_TRUE(original_image.load(cover_filename));

  TaggerResult result = WriteCoverToFile(r.fileName(), cover_filename);
  EXPECT_TRUE(result.success());

  const QImage new_image = ReadCoverFromFile(r.fileName());
  EXPECT_TRUE(!new_image.isNull());
  EXPECT_EQ(new_image, original_image);

}

TEST_F(TaggerTest, TestMP3AudioFileCover) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;

  QImage original_image;
  EXPECT_TRUE(original_image.load(cover_filename));

  TaggerResult result = WriteCoverToFile(r.fileName(), cover_filename);
  EXPECT_TRUE(result.success());

  const QImage new_image = ReadCoverFromFile(r.fileName());
  EXPECT_TRUE(!new_image.isNull());
  EXPECT_EQ(new_image, original_image);

}

TEST_F(TaggerTest, TestMP3AudioFileWithoutID3v2TagCover) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    ASSERT_TRUE(file.strip(TagLib::MPEG::File::ID3v2));
  }

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    ASSERT_FALSE(file.hasID3v2Tag());
  }

  QImage original_image;
  EXPECT_TRUE(original_image.load(cover_filename));

  TaggerResult result = WriteCoverToFile(r.fileName(), cover_filename);
  EXPECT_TRUE(result.success());

  const QImage new_image = ReadCoverFromFile(r.fileName());
  EXPECT_TRUE(!new_image.isNull());
  EXPECT_EQ(new_image, original_image);

}

TEST_F(TaggerTest, TestMP3KeepsID3v2VersionWhenSaving) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  const auto id3v2_version = [&r]() {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    return file.isValid() && file.hasID3v2Tag() ? static_cast<int>(file.ID3v2Tag()->header()->majorVersion()) : 0;
  };

  // Convert the tag to ID3v2.3.
  Song song;
  song.set_title(u"Strawberry"_s);
  {
    TaggerReplyPtr reply = tagger_client_->WriteFileAsync(r.fileName(), song, SaveTagsOption::Tags, SaveTagCoverData(), TagID3v2Version::V3);
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();
    ASSERT_TRUE(reply->result().success());
  }
  ASSERT_EQ(3, id3v2_version());

  // Saving without an explicit version keeps ID3v2.3.
  song.set_artist(u"Strawberry Artist"_s);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(3, id3v2_version());

  song.set_playcount(5);
  WriteSongPlaycountToFile(song, r.fileName());
  EXPECT_EQ(3, id3v2_version());

  {
    TaggerReplyPtr reply = tagger_client_->SaveSongRatingAsync(r.fileName(), 0.8F);
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();
    EXPECT_TRUE(reply->result().success());
  }
  EXPECT_EQ(3, id3v2_version());

  EXPECT_TRUE(SaveLyricsToFile(u"strawberry lyrics"_s, r.fileName()).success());
  EXPECT_EQ(3, id3v2_version());

  EXPECT_TRUE(WriteCoverToFile(r.fileName(), u":/pictures/strawberry.png"_s).success());
  EXPECT_EQ(3, id3v2_version());

  // An explicit version is still used.
  {
    TaggerReplyPtr reply = tagger_client_->WriteFileAsync(r.fileName(), song, SaveTagsOption::Tags, SaveTagCoverData(), TagID3v2Version::V4);
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();
    EXPECT_TRUE(reply->result().success());
  }
  EXPECT_EQ(4, id3v2_version());

}

// Regression test: the frames were rendered and parsed again when saving, the frames of an ID3v2.3 tag are rendered with the ID3v2.3 frame size, which was parsed as an ID3v2.4 frame size, so the text of the other frames with the same ID was truncated.
TEST_F(TaggerTest, TestMP3ID3v23KeepsTextOfOtherFramesWhenSaving) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  // A frame size of 300 has no bytes with the high bit set, so it's parsed as 172 as an ID3v2.4 frame size.
  const TagLib::String second_composer(std::string(299, 'c'));
  const TagLib::String second_lyrics(std::string(295, 'l'));
  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("TCOM");
    tag->removeFrames("USLT");
    for (const TagLib::String &composer : { TagLib::String("First Composer"), second_composer }) {
      TagLib::ID3v2::TextIdentificationFrame *frame = new TagLib::ID3v2::TextIdentificationFrame("TCOM", TagLib::String::Latin1);
      frame->setText(composer);
      tag->addFrame(frame);
    }
    for (const TagLib::String &lyrics : { TagLib::String("First lyrics"), second_lyrics }) {
      TagLib::ID3v2::UnsynchronizedLyricsFrame *frame = new TagLib::ID3v2::UnsynchronizedLyricsFrame(TagLib::String::Latin1);
      frame->setText(lyrics);
      tag->addFrame(frame);
    }
    ASSERT_TRUE(file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripOthers, TagLib::ID3v2::v3));
  }

  Song song = ReadSongFromFile(r.fileName());
  ASSERT_TRUE(song.is_valid());
  song.set_composer(u"New Composer"_s);
  song.set_lyrics(u"New lyrics"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());

  {
    // The file is closed before it is saved again, an open file can't be replaced on Windows.
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid() && file.hasID3v2Tag());
    EXPECT_EQ(3U, file.ID3v2Tag()->header()->majorVersion());

    const TagLib::ID3v2::FrameList composer_frames = file.ID3v2Tag()->frameList("TCOM");
    ASSERT_EQ(2U, composer_frames.size());
    EXPECT_EQ(TagLib::String("New Composer"), composer_frames.front()->toString());
    EXPECT_EQ(second_composer, composer_frames.back()->toString());

    const TagLib::ID3v2::FrameList lyrics_frames = file.ID3v2Tag()->frameList("USLT");
    ASSERT_EQ(2U, lyrics_frames.size());
    const TagLib::ID3v2::UnsynchronizedLyricsFrame *first_lyrics_frame = dynamic_cast<const TagLib::ID3v2::UnsynchronizedLyricsFrame*>(lyrics_frames.front());
    const TagLib::ID3v2::UnsynchronizedLyricsFrame *second_lyrics_frame = dynamic_cast<const TagLib::ID3v2::UnsynchronizedLyricsFrame*>(lyrics_frames.back());
    ASSERT_NE(nullptr, first_lyrics_frame);
    ASSERT_NE(nullptr, second_lyrics_frame);
    EXPECT_EQ(TagLib::String("New lyrics"), first_lyrics_frame->text());
    EXPECT_EQ(second_lyrics, second_lyrics_frame->text());
  }

  // Clearing the value removes all the frames.
  song.set_composer(QString());
  song.set_lyrics(QString());
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  TagLib::MPEG::File cleared_file(TagLibFileName(r.fileName()).data());
  ASSERT_TRUE(cleared_file.isValid() && cleared_file.hasID3v2Tag());
  EXPECT_TRUE(cleared_file.ID3v2Tag()->frameList("TCOM").isEmpty());
  EXPECT_TRUE(cleared_file.ID3v2Tag()->frameList("USLT").isEmpty());

}

TEST_F(TaggerTest, TestMP4AudioFileCover) {

  TemporaryResource r(u":/audio/strawberry.mp4"_s);
  const QString cover_filename = u":/pictures/strawberry.png"_s;

  QImage original_image;
  EXPECT_TRUE(original_image.load(cover_filename));

  TaggerResult result = WriteCoverToFile(r.fileName(), cover_filename);
  EXPECT_TRUE(result.success());

  const QImage new_image = ReadCoverFromFile(r.fileName());
  EXPECT_TRUE(!new_image.isNull());
  EXPECT_EQ(new_image, original_image);

}

// Regression test: a loop sample count larger than the sample count in a VGM header must not make the length underflow.
TEST(TaggerGMETest, VGMPlaybackLength) {

  const auto pack = [](const quint32 value) {
    QByteArray bytes(4, '\0');
    for (int i = 0; i < 4; ++i) bytes[i] = static_cast<char>((value >> (8 * i)) & 0xFF);
    return bytes;
  };

  quint64 length = 0;

  // 10 seconds without a loop.
  ASSERT_TRUE(GME::VGM::GetPlaybackLength(pack(441000), pack(0), length));
  EXPECT_EQ(10000ULL, length);

  // 2 seconds intro and 8 seconds loop, played twice, plus the fade out.
  ASSERT_TRUE(GME::VGM::GetPlaybackLength(pack(441000), pack(352800), length));
  EXPECT_EQ(2000ULL + (8000ULL * 2) + GME::VGM::GST_GME_LOOP_TIME_MS, length);

  // A loop longer than the song is ignored.
  ASSERT_TRUE(GME::VGM::GetPlaybackLength(pack(441000), pack(441001), length));
  EXPECT_EQ(10000ULL, length);

  EXPECT_FALSE(GME::VGM::GetPlaybackLength(pack(0), pack(0), length));

}

// Regression test: non-ASCII titles in SPC files were garbled, since they were decoded as Latin-1 twice.
TEST(TaggerGMETest, SPCNonASCIIStrings) {

  QByteArray data(0x10200, '\0');
  data.replace(0, 33, "SNES-SPC700 Sound File Data v0.30");
  const auto set_field = [&data](const int offset, const QByteArray &value) { data.replace(offset, static_cast<int>(value.size()), value); };
  set_field(GME::SPC::SONG_TITLE_OFFSET, "Caf\xe9");
  set_field(GME::SPC::GAME_TITLE_OFFSET, "Gr\xfc\xdf" "e");
  set_field(GME::SPC::ARTIST_OFFSET, "Bj\xf6rk");

  QTemporaryDir temp_dir;
  ASSERT_TRUE(temp_dir.isValid());
  const QString filename = temp_dir.filePath(u"test.spc"_s);
  QFile file(filename);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  ASSERT_EQ(data.size(), file.write(data));
  file.close();

  Song song;
  ASSERT_TRUE(GME::ReadFile(QFileInfo(filename), song).success());
  EXPECT_EQ(u"Café"_s, song.title());
  EXPECT_EQ(u"Grüße"_s, song.album());
  EXPECT_EQ(u"Björk"_s, song.artist());

}

// Regression test: the values of an APE tag in an SPC file replaced the values from the header even when the APE tag did not have them, so an APE tag with only some of the values cleared the title, album and artist.
TEST(TaggerGMETest, SPCAPETagKeepsHeaderValues) {

  QByteArray data(0x10200, '\0');
  data.replace(0, 33, "SNES-SPC700 Sound File Data v0.30");
  const auto set_field = [&data](const int offset, const QByteArray &value) { data.replace(offset, static_cast<int>(value.size()), value); };
  set_field(GME::SPC::SONG_TITLE_OFFSET, "Header Title");
  set_field(GME::SPC::GAME_TITLE_OFFSET, "Header Game");
  set_field(GME::SPC::ARTIST_OFFSET, "Header Artist");

  // An APE tag with only the genre and the year, and a value which isn't read.
  TagLib::APE::Tag ape_tag;
  ape_tag.setGenre("Chiptune");
  ape_tag.setYear(1995);
  ape_tag.addValue("REPLAYGAIN_TRACK_GAIN", "-3.00 dB");
  const TagLib::ByteVector ape_data = ape_tag.render();
  data.append(ape_data.data(), static_cast<qsizetype>(ape_data.size()));

  QTemporaryDir temp_dir;
  ASSERT_TRUE(temp_dir.isValid());
  // A filename with non-ASCII characters, the APE tag is read with the filename encoded for the platform.
  const QString filename = temp_dir.filePath(u"tëst.spc"_s);
  QFile file(filename);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  ASSERT_EQ(data.size(), file.write(data));
  file.close();

  Song song;
  ASSERT_TRUE(GME::ReadFile(QFileInfo(filename), song).success());
  EXPECT_EQ(u"Header Title"_s, song.title());
  EXPECT_EQ(u"Header Game"_s, song.album());
  EXPECT_EQ(u"Header Artist"_s, song.artist());
  EXPECT_EQ(u"Chiptune"_s, song.genre());
  EXPECT_EQ(1995, song.year());
  EXPECT_EQ(-1, song.track());

}

namespace {

// An SPC file with the ID666 status byte, and the title, game and artist in the header.
QByteArray SPCData(const char id666_status) {

  QByteArray data(0x10200, '\0');
  data.replace(0, 33, "SNES-SPC700 Sound File Data v0.30");
  data[GME::SPC::HAS_ID666_OFFSET] = id666_status;
  const auto set_field = [&data](const int offset, const QByteArray &value) { data.replace(offset, static_cast<int>(value.size()), value); };
  set_field(GME::SPC::SONG_TITLE_OFFSET, "Header Title");
  set_field(GME::SPC::GAME_TITLE_OFFSET, "Header Game");
  set_field(GME::SPC::ARTIST_OFFSET, "Header Artist");
  set_field(GME::SPC::INTRO_LENGTH_OFFSET, "120");
  return data;

}

Song ReadSPC(const QByteArray &data) {

  QTemporaryDir temp_dir;
  if (!temp_dir.isValid()) return Song();
  const QString filename = temp_dir.filePath(u"test.spc"_s);
  QFile file(filename);
  if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) return Song();
  file.close();

  Song song;
  if (!GME::ReadFile(QFileInfo(filename), song).success()) return Song();
  return song;

}

}  // namespace

// Regression test: the title, game, artist and length were read from the header of SPC files, also when the header said it had no ID666 data.
TEST(TaggerGMETest, SPCHeaderWithoutID666) {

  const Song song = ReadSPC(SPCData(static_cast<char>(GME::SPC::ID666_STATUS::NoID666)));
  ASSERT_TRUE(song.is_valid());
  EXPECT_TRUE(song.title().isEmpty());
  EXPECT_TRUE(song.album().isEmpty());
  EXPECT_TRUE(song.artist().isEmpty());
  EXPECT_EQ(-1, song.length_nanosec());

}

TEST(TaggerGMETest, SPCHeaderWithID666) {

  for (const char id666_status : { static_cast<char>(GME::SPC::ID666_STATUS::HasID666), '\0' }) {
    SCOPED_TRACE(static_cast<int>(id666_status));
    const Song song = ReadSPC(SPCData(id666_status));
    ASSERT_TRUE(song.is_valid());
    EXPECT_EQ(u"Header Title"_s, song.title());
    EXPECT_EQ(u"Header Game"_s, song.album());
    EXPECT_EQ(u"Header Artist"_s, song.artist());
    EXPECT_EQ(120LL * kNsecPerSec, song.length_nanosec());
  }

}

// The extended ID666 data is skipped, also items of type 0, which have their data in the length field, and items longer than 32767 bytes.
TEST(TaggerGMETest, SPCWithXID6Data) {

  QByteArray data = SPCData(static_cast<char>(GME::SPC::ID666_STATUS::HasID666));
  QByteArray items;
  items.append("\x14\x00\x02\x00", 4);  // Type 0, the data is in the length field.
  items.append("\x01\x01\x05\x00" "Title\0\0\0", 12);  // A string of 5 bytes, padded to 8 bytes.
  items.append("\x07\x01\x00\x90", 4);  // A length of 36864 bytes, past the end of the file.
  const quint32 size = static_cast<quint32>(items.size());
  data.append("xid6");
  for (int i = 0; i < 4; ++i) data.append(static_cast<char>((size >> (8 * i)) & 0xFF));
  data.append(items);

  const Song song = ReadSPC(data);
  ASSERT_TRUE(song.is_valid());
  EXPECT_EQ(u"Header Title"_s, song.title());

}

// Regression test: non-ASCII titles in VGM files were garbled, since they were decoded as UTF-16, then encoded as UTF-8 and decoded as Latin-1.
TEST(TaggerGMETest, VGMNonASCIIStrings) {

  const auto pack = [](const quint32 value) {
    QByteArray bytes(4, '\0');
    for (int i = 0; i < 4; ++i) bytes[i] = static_cast<char>((value >> (8 * i)) & 0xFF);
    return bytes;
  };

  // The GD3 strings are UTF-16LE, each terminated by a null character, in the order title, title (Japanese), album, album (Japanese), system, system (Japanese), artist, artist (Japanese), date, dumper and notes.
  const QStringList strings = { u"Café"_s, u"カフェ"_s, u"Grüße"_s, QString(), QString(), QString(), u"Björk"_s, QString(), u"1994/01/01"_s, QString(), QString() };
  QByteArray gd3_strings;
  for (const QString &string : strings) {
    for (const QChar c : string) {
      gd3_strings.append(static_cast<char>(c.unicode() & 0xFF));
      gd3_strings.append(static_cast<char>(c.unicode() >> 8));
    }
    gd3_strings.append(2, '\0');
  }

  QByteArray data(0x40, '\0');
  data.replace(0, 4, "Vgm ");
  data.replace(GME::VGM::SAMPLE_COUNT, 4, pack(441000));
  data.replace(GME::VGM::GD3_TAG_PTR, 4, pack(static_cast<quint32>(data.size() - GME::VGM::GD3_TAG_PTR)));
  data.append("Gd3 ");
  data.append(pack(0x100));
  data.append(pack(static_cast<quint32>(gd3_strings.size())));
  data.append(gd3_strings);

  QTemporaryDir temp_dir;
  ASSERT_TRUE(temp_dir.isValid());
  const QString filename = temp_dir.filePath(u"test.vgm"_s);
  QFile file(filename);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  ASSERT_EQ(data.size(), file.write(data));
  file.close();

  Song song;
  ASSERT_TRUE(GME::ReadFile(QFileInfo(filename), song).success());
  EXPECT_EQ(u"Café"_s, song.title());
  EXPECT_EQ(u"Grüße"_s, song.album());
  EXPECT_EQ(u"Björk"_s, song.artist());
  EXPECT_EQ(1994, song.year());

}

namespace {

QByteArray PackVGM32(const quint32 value) {

  QByteArray bytes(4, '\0');
  for (int i = 0; i < 4; ++i) bytes[i] = static_cast<char>((value >> (8 * i)) & 0xFF);
  return bytes;

}

// Writes a VGM file with the GD3 offset and the data after the header, and reads it.
TaggerResult ReadVGM(const quint32 gd3_offset, const QByteArray &data_after_header, Song &song) {

  QTemporaryDir temp_dir;
  if (!temp_dir.isValid()) return TaggerResult(TaggerResult::ErrorCode::FileOpenError);

  QByteArray data(0x40, '\0');
  data.replace(0, 4, "Vgm ");
  data.replace(GME::VGM::SAMPLE_COUNT, 4, PackVGM32(441000));
  data.replace(GME::VGM::GD3_TAG_PTR, 4, PackVGM32(gd3_offset));
  data.append(data_after_header);

  const QString filename = temp_dir.filePath(u"test.vgm"_s);
  QFile file(filename);
  if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) return TaggerResult(TaggerResult::ErrorCode::FileOpenError);
  file.close();

  return GME::ReadFile(QFileInfo(filename), song);

}

// Returns a GD3 tag, or other data with the identifier, with the title "Junk" and the other 10 strings empty, right after the header.
QByteArray VGMGD3Data(const QByteArray &identifier) {

  QByteArray strings;
  for (const char c : QByteArray("Junk")) {
    strings.append(c);
    strings.append('\0');
  }
  strings.append(QByteArray(11 * 2, '\0'));

  return identifier + PackVGM32(0x100) + PackVGM32(static_cast<quint32>(strings.size())) + strings;

}

constexpr quint32 kVGMGD3OffsetAfterHeader = 0x40 - GME::VGM::GD3_TAG_PTR;

}  // namespace

// Regression test: a GD3 offset of 0, which means that there is no GD3 tag, was read as a GD3 tag at the offset field, so the file failed to be read.
TEST(TaggerGMETest, VGMWithoutGD3Tag) {

  Song song;
  ASSERT_TRUE(ReadVGM(0, QByteArray(), song).success());
  EXPECT_TRUE(song.is_valid());
  EXPECT_GT(song.length_nanosec(), 0);
  EXPECT_TRUE(song.title().isEmpty());

}

// Regression test: a GD3 offset past the end of the file failed an assert.
TEST(TaggerGMETest, VGMGD3OffsetPastEndOfFile) {

  Song song;
  ASSERT_TRUE(ReadVGM(0x1000, QByteArray(), song).success());
  EXPECT_TRUE(song.is_valid());
  EXPECT_TRUE(song.title().isEmpty());

}

// Regression test: the GD3 identifier was not checked, so other data was read as tags.
TEST(TaggerGMETest, VGMGD3OffsetToOtherData) {

  Song song;
  ASSERT_TRUE(ReadVGM(kVGMGD3OffsetAfterHeader, VGMGD3Data("Bad "), song).success());
  EXPECT_TRUE(song.is_valid());
  EXPECT_TRUE(song.title().isEmpty());

  // A valid GD3 tag is still read.
  Song song_with_tag;
  ASSERT_TRUE(ReadVGM(kVGMGD3OffsetAfterHeader, VGMGD3Data("Gd3 "), song_with_tag).success());
  EXPECT_EQ(u"Junk"_s, song_with_tag.title());

}

// Files which TagLib can't read are read with GME when they are read asynchronously, by ReadFileBlocking().
TEST_F(TaggerTest, TestSPCAudioFileReadAsync) {

  QByteArray data(0x10200, '\0');
  data.replace(0, 33, "SNES-SPC700 Sound File Data v0.30");
  data.replace(GME::SPC::SONG_TITLE_OFFSET, 10, "Song Title");

  QTemporaryDir temp_dir;
  ASSERT_TRUE(temp_dir.isValid());
  const QString filename = temp_dir.filePath(u"test.spc"_s);
  QFile file(filename);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  ASSERT_EQ(data.size(), file.write(data));
  file.close();

  const Song song = ReadSongFromFile(filename);
  EXPECT_TRUE(song.is_valid());
  EXPECT_EQ(Song::FileType::SPC, song.filetype());
  EXPECT_EQ(u"Song Title"_s, song.title());

}

// Regression test: the error text was only used for a custom error, so the cause of the other errors, like why a file could not be opened, was lost.
TEST(TaggerResultTest, ErrorStringIncludesErrorText) {

  EXPECT_EQ(u"File could not be opened"_s, TaggerResult(TaggerResult::ErrorCode::FileOpenError).error_string());
  EXPECT_EQ(u"File could not be opened: Permission denied"_s, TaggerResult(TaggerResult::ErrorCode::FileOpenError, u"Permission denied"_s).error_string());
  EXPECT_EQ(u"Custom error"_s, TaggerResult(TaggerResult::ErrorCode::CustomError, u"Custom error"_s).error_string());
  EXPECT_EQ(u"Success"_s, TaggerResult(TaggerResult::ErrorCode::Success).error_string());

}

// The reason why a GME file could not be opened is in the error string.
TEST(TaggerGMETest, OpenErrorHasReason) {

  QTemporaryDir temp_dir;
  ASSERT_TRUE(temp_dir.isValid());
  const QString filename = temp_dir.filePath(u"test.spc"_s);
  QFile file(filename);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.close();
  // On Windows the permissions can't be removed, only the file can be made read-only.
  if (!file.setPermissions(QFileDevice::Permissions())) GTEST_SKIP() << "The permissions of the file can't be removed.";
  if (file.open(QIODevice::ReadOnly)) GTEST_SKIP() << "The file can be read without permissions, like when running as root.";
  const QString open_error = file.errorString();

  Song song;
  const TaggerResult result = GME::ReadFile(QFileInfo(filename), song);
  EXPECT_EQ(TaggerResult::ErrorCode::FileOpenError, result.error_code);
  EXPECT_TRUE(result.error_string().contains(open_error)) << result.error_string().toStdString();

}

// Regression test: loading the embedded cover of a file without one was reported as an error, since the empty data could not be loaded as an image.
TEST_F(TaggerTest, TestLoadCoverImageWithoutCoverIsNotAnError) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  ASSERT_TRUE(WriteCoverToFile(r.fileName(), SaveTagCoverData()).success());

  QImage image(1, 1, QImage::Format_RGB32);
  const TaggerResult result = tagger_client_->LoadCoverImageBlocking(r.fileName(), image);
  EXPECT_TRUE(result.success()) << result.error_string().toStdString();
  EXPECT_TRUE(image.isNull());

  TaggerLoadCoverImageReplyPtr reply = tagger_client_->LoadCoverImageAsync(r.fileName());
  QEventLoop loop;
  QObject::connect(&*reply, &TaggerLoadCoverImageReply::Finished, &loop, &QEventLoop::quit);
  loop.exec();
  EXPECT_TRUE(reply->success()) << reply->error().toStdString();
  EXPECT_TRUE(reply->image().isNull());

}

// Regression test: when the last reference to a reply was released in the tagger thread, the reply was deleted in the tagger thread, while it belongs to the thread which created it, which could be processing an event for it.
TEST_F(TaggerTest, TestReplyIsDeletedInItsOwnThread) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  // Block the tagger thread, so the reference to the reply is released here before the request is processed, and the tagger thread releases the last reference.
  QSemaphore blocker;
  QMetaObject::invokeMethod(tagger_client_, [&blocker]() { blocker.acquire(); }, Qt::QueuedConnection);

  std::atomic<bool> deleted = false;
  std::atomic<QThread*> deleted_in_thread = nullptr;
  {
    TaggerReplyPtr reply = tagger_client_->SaveSongPlaycountAsync(r.fileName(), 5);
    // Without a context object, the functor is called directly, in the thread which deletes the reply.
    QObject::connect(&*reply, &QObject::destroyed, [&deleted, &deleted_in_thread]() {
      deleted_in_thread = QThread::currentThread();
      deleted = true;
    });
  }

  blocker.release();
  ASSERT_TRUE(QTest::qWaitFor([&deleted]() { return deleted.load(); }, 10000));
  EXPECT_EQ(QThread::currentThread(), deleted_in_thread.load());

}

TEST_F(TaggerTest, TestExitWritesQueuedRequests) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  // Block the tagger thread, and queue the exit before the requests, so Exit() runs before the requests are processed, and has to write them itself.
  QSemaphore blocker;
  QMetaObject::invokeMethod(tagger_client_, [&blocker]() { blocker.acquire(); }, Qt::QueuedConnection);

  // Wait for the exit without an event loop, since the queued ProcessRequests() is moved to this thread with the tagger, and would otherwise process the requests here.
  QSemaphore exit_finished;
  QObject::connect(tagger_client_, &TaggerClient::ExitFinished, tagger_client_, [&exit_finished]() { exit_finished.release(); }, Qt::DirectConnection);
  tagger_client_->ExitAsync();

  TaggerReadFileReplyPtr read_reply = tagger_client_->ReadFileAsync(r.fileName());
  TaggerReplyPtr playcount_reply = tagger_client_->SaveSongPlaycountAsync(r.fileName(), 42);
  TaggerReplyPtr lyrics_reply = tagger_client_->SaveSongLyricsAsync(r.fileName(), u"Lyrics saved when exiting"_s);

  blocker.release();
  ASSERT_TRUE(exit_finished.tryAcquire(1, 10000));

  // Reading the file is not needed anymore when exiting, but the changes to the tags are written.
  EXPECT_FALSE(read_reply->finished());
  EXPECT_TRUE(playcount_reply->finished());
  EXPECT_TRUE(playcount_reply->success());
  EXPECT_TRUE(lyrics_reply->finished());
  EXPECT_TRUE(lyrics_reply->success());

  Song song;
  ASSERT_TRUE(TaggerTagLib().ReadFile(r.fileName(), song).success());
  EXPECT_EQ(42U, song.playcount());
  EXPECT_EQ(u"Lyrics saved when exiting"_s, song.lyrics());

}

TEST_F(TaggerTest, TestAbortReadsKeepsWrites) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  // Block the tagger thread, so both requests are queued when the reads are aborted.
  QSemaphore blocker;
  QMetaObject::invokeMethod(tagger_client_, [&blocker]() { blocker.acquire(); }, Qt::QueuedConnection);

  tagger_client_->AbortReads();
  TaggerReadFileReplyPtr read_reply = tagger_client_->ReadFileAsync(r.fileName());
  TaggerReplyPtr playcount_reply = tagger_client_->SaveSongPlaycountAsync(r.fileName(), 5);

  QEventLoop loop;
  QObject::connect(&*playcount_reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
  blocker.release();
  loop.exec();

  // The reads are dropped when the application starts exiting, before the tagger exits, but the writes are still processed.
  EXPECT_FALSE(read_reply->finished());
  EXPECT_TRUE(playcount_reply->finished());
  EXPECT_TRUE(playcount_reply->success());

}

namespace {

// Adds a comments frame with the description, like the gapless and normalization info of iTunes.
void AddID3v2CommentsFrame(TagLib::ID3v2::Tag *tag, const TagLib::String &description, const TagLib::String &text) {

  TagLib::ID3v2::CommentsFrame *frame = new TagLib::ID3v2::CommentsFrame(TagLib::String::UTF8);
  frame->setLanguage("eng");
  frame->setDescription(description);
  frame->setText(text);
  tag->addFrame(frame);

}

// Returns the text of the comments frames by description.
QMap<QString, QString> ID3v2CommentsFrames(const QString &filename) {

  QMap<QString, QString> frames;
  TagLib::MPEG::File file(TagLibFileName(filename).data());
  if (!file.isValid() || !file.ID3v2Tag()) return frames;
  for (TagLib::ID3v2::Frame *frame : file.ID3v2Tag()->frameList("COMM")) {
    if (TagLib::ID3v2::CommentsFrame *comments_frame = dynamic_cast<TagLib::ID3v2::CommentsFrame*>(frame)) {
      frames.insert(QString::fromStdString(comments_frame->description().to8Bit(true)), QString::fromStdString(comments_frame->text().to8Bit(true)));
    }
  }
  return frames;

}

// Makes the text of the comments frame with the description and the text "X" empty in the file.
// TagLib writes an empty text without the terminator, which it reads back as the description, so the text is replaced by the terminator in the file, like other taggers write an empty text.
bool EmptyID3v2CommentsFrameText(const QString &filename, const QByteArray &description) {

  QFile file(filename);
  if (!file.open(QIODevice::ReadWrite)) return false;
  QByteArray data = file.readAll();
  const QByteArray text = description + QByteArray("\0X", 2);
  if (data.count(text) != 1) return false;
  const QByteArray empty_text = description + QByteArray("\0\0", 2);
  data.replace(text, empty_text);
  return file.seek(0) && file.write(data) == data.size();

}

constexpr char kITunesSMPB[] = " 00000000 00000210 000004C8 0000000000108A28 00000000 00000000";
constexpr char kITunesNORM[] = " 0000044E 00000474 00002C9B 00002D9A 000071B7 0000628E 00007F21 00007F17 0000B1A5 0000A29D";

}  // namespace

// Regression test: saving an empty comment removed all the comments frames, also the gapless and normalization info of iTunes.
TEST_F(TaggerTest, TestMP3AudioFileSaveEmptyCommentKeepsITunesFrames) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("COMM");
    AddID3v2CommentsFrame(tag, "", "A comment");
    AddID3v2CommentsFrame(tag, "iTunSMPB", kITunesSMPB);
    AddID3v2CommentsFrame(tag, "iTunNORM", kITunesNORM);
    ASSERT_TRUE(file.save());
  }

  Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(u"A comment"_s, song.comment());
  song.set_comment(QString());
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());

  const QMap<QString, QString> frames = ID3v2CommentsFrames(r.fileName());
  EXPECT_FALSE(frames.contains(QString()));
  EXPECT_EQ(QLatin1String(kITunesSMPB), frames.value(u"iTunSMPB"_s));
  EXPECT_EQ(QLatin1String(kITunesNORM), frames.value(u"iTunNORM"_s));
  EXPECT_TRUE(ReadSongFromFile(r.fileName()).comment().isEmpty());

  // Regression test: TagLib copied the comment of the ID3v2 tag to the empty comment of the ID3v1 tag when saving, which was the normalization info of iTunes.
  TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
  ASSERT_TRUE(file.isValid());
  ASSERT_NE(nullptr, file.ID3v1Tag());
  EXPECT_TRUE(file.ID3v1Tag()->comment().isEmpty()) << file.ID3v1Tag()->comment().to8Bit(true);

}

// Regression test: clearing the comment removed all the comments frames, also the frames with a description of other taggers, and without a comment, the comment was read from such a frame, and saved to it.
TEST_F(TaggerTest, TestMP3AudioFileCommentKeepsCommentsFramesWithDescription) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("COMM");
    AddID3v2CommentsFrame(tag, "Songs-DB_Custom1", "Custom 1");
    AddID3v2CommentsFrame(tag, "", "A comment");
    AddID3v2CommentsFrame(tag, "Songs-DB_Custom2", "Custom 2");
    ASSERT_TRUE(file.save());
  }

  // Clearing the comment only removes the comment.
  Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(u"A comment"_s, song.comment());
  song.set_comment(QString());
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  {
    const QMap<QString, QString> frames = ID3v2CommentsFrames(r.fileName());
    EXPECT_FALSE(frames.contains(QString()));
    EXPECT_EQ(u"Custom 1"_s, frames.value(u"Songs-DB_Custom1"_s));
    EXPECT_EQ(u"Custom 2"_s, frames.value(u"Songs-DB_Custom2"_s));
  }

  // The frames with a description are not the comment.
  song = ReadSongFromFile(r.fileName());
  EXPECT_TRUE(song.comment().isEmpty()) << song.comment().toStdString();

  // Setting the comment adds a frame without a description, and doesn't change the other frames.
  song.set_comment(u"New comment"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  {
    const QMap<QString, QString> frames = ID3v2CommentsFrames(r.fileName());
    EXPECT_EQ(u"New comment"_s, frames.value(QString()));
    EXPECT_EQ(u"Custom 1"_s, frames.value(u"Songs-DB_Custom1"_s));
    EXPECT_EQ(u"Custom 2"_s, frames.value(u"Songs-DB_Custom2"_s));
  }
  EXPECT_EQ(u"New comment"_s, ReadSongFromFile(r.fileName()).comment());

}

// Regression test: without a comment, the comment was read from the first comments frame, and saved to it, which was the normalization info of iTunes.
TEST_F(TaggerTest, TestMP3AudioFileITunesFramesAreNotComment) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("COMM");
    AddID3v2CommentsFrame(tag, "iTunNORM", kITunesNORM);
    // TagLib copies the normalization info to the empty ID3v1 comment when saving.
    file.ID3v1Tag(true)->setComment(TagLib::String());
    ASSERT_TRUE(file.save());
    ASSERT_FALSE(file.ID3v1Tag()->comment().isEmpty());
  }

  Song song = ReadSongFromFile(r.fileName());
  EXPECT_TRUE(song.comment().isEmpty()) << song.comment().toStdString();

  song.set_comment(u"A comment"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());

  const QMap<QString, QString> frames = ID3v2CommentsFrames(r.fileName());
  EXPECT_EQ(u"A comment"_s, frames.value(QString()));
  EXPECT_EQ(QLatin1String(kITunesNORM), frames.value(u"iTunNORM"_s));
  EXPECT_EQ(u"A comment"_s, ReadSongFromFile(r.fileName()).comment());

}

// Regression test: when the first frame of iTunes was empty, TagLib saw no comment when copying the empty ID3v1 comment to the ID3v2 tag when saving, and removed all the comments frames.
TEST_F(TaggerTest, TestMP3AudioFileSaveEmptyCommentKeepsITunesFramesAfterEmptyFrame) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("COMM");
    AddID3v2CommentsFrame(tag, "", "A comment");
    AddID3v2CommentsFrame(tag, "iTunNORM", "X");
    AddID3v2CommentsFrame(tag, "iTunSMPB", kITunesSMPB);
    ASSERT_TRUE(file.save(TagLib::MPEG::File::AllTags, TagLib::File::StripOthers, TagLib::ID3v2::v4, TagLib::File::DoNotDuplicate));
  }
  ASSERT_TRUE(EmptyID3v2CommentsFrameText(r.fileName(), "iTunNORM"));
  ASSERT_EQ(QString(), ID3v2CommentsFrames(r.fileName()).value(u"iTunNORM"_s, u"missing"_s));

  Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(u"A comment"_s, song.comment());
  song.set_comment(QString());
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());

  // The empty frame is written by TagLib without the terminator, so only the other frame is checked.
  EXPECT_EQ(QLatin1String(kITunesSMPB), ID3v2CommentsFrames(r.fileName()).value(u"iTunSMPB"_s));
  EXPECT_TRUE(ReadSongFromFile(r.fileName()).comment().isEmpty());

}

// The comment of the ID3v1 tag is used when the ID3v2 tag only has the comments frames of iTunes, also when they are empty.
TEST_F(TaggerTest, TestMP3AudioFileITunesFramesUseID3v1Comment) {

  for (const bool empty_itunes_norm : {false, true}) {
    TemporaryResource r(u":/audio/strawberry.mp3"_s);

    {
      TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
      ASSERT_TRUE(file.isValid());
      TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
      tag->removeFrames("COMM");
      AddID3v2CommentsFrame(tag, "iTunNORM", empty_itunes_norm ? "X" : kITunesNORM);
      file.ID3v1Tag(true)->setComment("User note");
      ASSERT_TRUE(file.save(TagLib::MPEG::File::AllTags, TagLib::File::StripOthers, TagLib::ID3v2::v4, TagLib::File::DoNotDuplicate));
    }
    if (empty_itunes_norm) {
      ASSERT_TRUE(EmptyID3v2CommentsFrameText(r.fileName(), "iTunNORM"));
    }
    const QMap<QString, QString> frames = ID3v2CommentsFrames(r.fileName());
    ASSERT_TRUE(frames.contains(u"iTunNORM"_s));
    ASSERT_EQ(empty_itunes_norm ? QString() : QLatin1String(kITunesNORM), frames.value(u"iTunNORM"_s));

    Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(u"User note"_s, song.comment()) << empty_itunes_norm;

    // Saving other tags keeps the comment.
    song.set_title(u"Another title"_s);
    ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
    EXPECT_EQ(u"User note"_s, ReadSongFromFile(r.fileName()).comment()) << empty_itunes_norm;
    // TagLib writes the empty frame without the terminator, so only the frame with the data is checked after saving.
    if (!empty_itunes_norm) {
      EXPECT_EQ(QLatin1String(kITunesNORM), ID3v2CommentsFrames(r.fileName()).value(u"iTunNORM"_s));
    }
  }

}

// Regression test: a short ID3v1 comment which is the start of the data of a frame of iTunes was not used as the comment, only the data copied by TagLib, which is the first 28 characters, is not used.
TEST_F(TaggerTest, TestMP3AudioFileITunesFramesUseShortID3v1Comment) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("COMM");
    AddID3v2CommentsFrame(tag, "iTunNORM", kITunesNORM);
    file.ID3v1Tag(true)->setComment("0000044E");
    ASSERT_TRUE(file.save(TagLib::MPEG::File::AllTags, TagLib::File::StripOthers, TagLib::ID3v2::v4, TagLib::File::DoNotDuplicate));
  }

  EXPECT_EQ(u"0000044E"_s, ReadSongFromFile(r.fileName()).comment());

}

// Regression test: when the first frame of iTunes was empty, TagLib read the comment from the ID3v1 tag, which was used also when it was the data of another frame of iTunes copied by TagLib.
TEST_F(TaggerTest, TestMP3AudioFileITunesDataInID3v1IsNotCommentAfterEmptyFrame) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("COMM");
    AddID3v2CommentsFrame(tag, "iTunNORM", "X");
    AddID3v2CommentsFrame(tag, "iTunSMPB", kITunesSMPB);
    // TagLib copies the first 28 characters of the text when saving.
    file.ID3v1Tag(true)->setComment(TagLib::String(kITunesSMPB).substr(0, 28));
    ASSERT_TRUE(file.save(TagLib::MPEG::File::AllTags, TagLib::File::StripOthers, TagLib::ID3v2::v4, TagLib::File::DoNotDuplicate));
  }
  ASSERT_TRUE(EmptyID3v2CommentsFrameText(r.fileName(), "iTunNORM"));
  ASSERT_EQ(QString(), ID3v2CommentsFrames(r.fileName()).value(u"iTunNORM"_s, u"missing"_s));

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_TRUE(song.comment().isEmpty()) << song.comment().toStdString();

}

// Regression test: when the ID3v2 tag only had the comments frames of iTunes, the comment was read from the ID3v1 tag, not from the APE tag, which TagLib reads first.
TEST_F(TaggerTest, TestMP3AudioFileITunesFramesUseAPEComment) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("COMM");
    AddID3v2CommentsFrame(tag, "iTunNORM", kITunesNORM);
    file.APETag(true)->setComment("APE note");
    file.ID3v1Tag(true)->setComment("ID3v1 note");
    ASSERT_TRUE(file.save(TagLib::MPEG::File::AllTags, TagLib::File::StripOthers, TagLib::ID3v2::v4, TagLib::File::DoNotDuplicate));
  }

  Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"APE note"_s, song.comment());

  // Regression test: saving only the rating copied the ID3v1 comment to the ID3v2 tag, which was read before the APE comment after that.
  song.set_rating(0.8F);
  WriteSongRatingToFile(song, r.fileName());
  EXPECT_EQ(u"APE note"_s, ReadSongFromFile(r.fileName()).comment());

}

// Regression test: when the ID3v2 comment was empty and the ID3v1 comment was the data of a frame of iTunes, saving cleared the comment, which removed all the comments frames, also a comment with a description.
TEST_F(TaggerTest, TestMP3AudioFileSaveKeepsCommentsFramesWithITunesDataInID3v1) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("COMM");
    AddID3v2CommentsFrame(tag, "", "X");
    AddID3v2CommentsFrame(tag, "Note", "A comment");
    AddID3v2CommentsFrame(tag, "iTunSMPB", kITunesSMPB);
    // TagLib copies the first 28 characters of the text when saving.
    file.ID3v1Tag(true)->setComment(TagLib::String(kITunesSMPB).substr(0, 28));
    ASSERT_TRUE(file.save(TagLib::MPEG::File::AllTags, TagLib::File::StripOthers, TagLib::ID3v2::v4, TagLib::File::DoNotDuplicate));
  }
  // The comments frame without a description is after the language, so its text is made empty by the language.
  ASSERT_TRUE(EmptyID3v2CommentsFrameText(r.fileName(), "eng"));
  ASSERT_EQ(QString(), ID3v2CommentsFrames(r.fileName()).value(QString(), u"missing"_s));

  Song song = ReadSongFromFile(r.fileName());
  EXPECT_TRUE(song.comment().isEmpty()) << song.comment().toStdString();
  song.set_rating(0.8F);
  WriteSongRatingToFile(song, r.fileName());

  const QMap<QString, QString> frames = ID3v2CommentsFrames(r.fileName());
  EXPECT_EQ(u"A comment"_s, frames.value(u"Note"_s));
  EXPECT_EQ(QLatin1String(kITunesSMPB), frames.value(u"iTunSMPB"_s));

}

// Regression test: when the ID3v2 tag of a WAV file only had the comments frames of iTunes, the comment was not read from the INFO tag, which TagLib reads after the ID3v2 tag, and saving other tags removed it.
TEST_F(TaggerTest, TestWAVAudioFileITunesFramesUseInfoComment) {

  TemporaryResource r(u":/audio/strawberry.wav"_s);

  {
    TagLib::RIFF::WAV::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag();
    tag->removeFrames("COMM");
    AddID3v2CommentsFrame(tag, "iTunNORM", kITunesNORM);
    file.InfoTag()->setComment("User note");
    ASSERT_TRUE(file.save());
  }

  Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"User note"_s, song.comment());

  // Saving other tags keeps the comment.
  song.set_title(u"Another title"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(u"User note"_s, ReadSongFromFile(r.fileName()).comment());
  TagLib::RIFF::WAV::File file(TagLibFileName(r.fileName()).data());
  ASSERT_TRUE(file.isValid());
  EXPECT_EQ(TagLib::String("User note"), file.InfoTag()->comment());

}

// Regression test: TagLib writes nothing to WAV and AIFF files without any chunk, but returns success, so saving them was reported as successful.
TEST_F(TaggerTest, TestRIFFFileWithoutChunksIsNotSaved) {

  QTemporaryDir directory;
  ASSERT_TRUE(directory.isValid());
  const QList<std::pair<QString, QByteArray>> files = QList<std::pair<QString, QByteArray>>()
    << std::make_pair(u"empty.wav"_s, QByteArray("RIFF\x04\x00\x00\x00WAVE", 12))
    << std::make_pair(u"damaged.wav"_s, QByteArray("RIFF\x0c\x00\x00\x00WAVE\x01\x02\x03\x04\xff\xff\xff\x7f", 20))
    << std::make_pair(u"empty.aif"_s, QByteArray("FORM\x00\x00\x00\x04" "AIFF", 12));
  for (const std::pair<QString, QByteArray> &file : files) {
    const QString filename = directory.filePath(file.first);
    QFile f(filename);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.second.size(), f.write(file.second));
    f.close();

    Song song;
    song.set_title(u"Title"_s);
    song.set_artist(u"Artist"_s);
    EXPECT_FALSE(WriteSongToFile(song, filename).success()) << file.first.toStdString();

    // The file is not changed.
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.second, f.readAll()) << file.first.toStdString();
  }

}

// Damaged files where the tags can be saved are still saved, like without audio data.
TEST_F(TaggerTest, TestWAVFileWithoutAudioDataIsSaved) {

  QTemporaryDir directory;
  ASSERT_TRUE(directory.isValid());
  const QString filename = directory.filePath(u"nodata.wav"_s);
  QFile f(filename);
  ASSERT_TRUE(f.open(QIODevice::WriteOnly));
  f.write(QByteArray("RIFF\x1c\x00\x00\x00WAVEfmt \x10\x00\x00\x00\x01\x00\x01\x00\x44\xac\x00\x00\x88\x58\x01\x00\x02\x00\x10\x00", 36));
  f.close();

  Song song;
  song.set_title(u"Title"_s);
  EXPECT_TRUE(WriteSongToFile(song, filename).success());
  EXPECT_EQ(u"Title"_s, ReadSongFromFile(filename).title());

}

// Creates the fields of the INFO tag of a WAV file, and removes its ID3v2 tag.
void SetWAVInfoTag(const QString &filename, const TagLib::String &title, const TagLib::String &artist) {

  TagLib::RIFF::WAV::File file(TagLibFileName(filename).data());
  ASSERT_TRUE(file.isValid());
  TagLib::RIFF::Info::Tag *tag = file.InfoTag();
  tag->setTitle(title);
  tag->setArtist(artist);
  tag->setAlbum("Info album");
  tag->setGenre("Info genre");
  tag->setComment("Info comment");
  tag->setYear(1999);
  tag->setTrack(7);
  ASSERT_TRUE(file.save(TagLib::RIFF::WAV::File::Info));
  ASSERT_FALSE(file.hasID3v2Tag());

}

// Regression test: the tags of a WAV file which only has an INFO tag were not read, except for the comment, and saving the file removed them.
TEST_F(TaggerTest, TestWAVAudioFileInfoTagOnly) {

  TemporaryResource r(u":/audio/strawberry.wav"_s);
  const QString title = u"Übermäßig schön – 夜"_s;
  SetWAVInfoTag(r.fileName(), TaggerTagLib::QStringToTagLibString(title), TaggerTagLib::QStringToTagLibString(u"Ärzte"_s));

  Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(title, song.title());
  EXPECT_EQ(u"Ärzte"_s, song.artist());
  EXPECT_EQ(u"Info album"_s, song.album());
  EXPECT_EQ(u"Info genre"_s, song.genre());
  EXPECT_EQ(u"Info comment"_s, song.comment());
  EXPECT_EQ(1999, song.year());
  EXPECT_EQ(7, song.track());

  // Saving another tag keeps all tags, in both tags of the file.
  song.set_albumartist(u"Album artist"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(title, song.title());
  EXPECT_EQ(u"Ärzte"_s, song.artist());
  EXPECT_EQ(u"Album artist"_s, song.albumartist());
  EXPECT_EQ(1999, song.year());
  EXPECT_EQ(7, song.track());

  // A changed value is changed in both tags, and a removed value doesn't come back from the INFO tag.
  song.set_title(u"Neuer Titel"_s);
  song.set_artist(QString());
  song.set_album(QString());
  song.set_genre(QString());
  song.set_comment(QString());
  song.set_year(-1);
  song.set_track(-1);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"Neuer Titel"_s, song.title());
  EXPECT_EQ(QString(), song.artist());
  EXPECT_EQ(QString(), song.album());
  EXPECT_EQ(QString(), song.genre());
  EXPECT_EQ(QString(), song.comment());
  EXPECT_EQ(-1, song.year());
  EXPECT_EQ(-1, song.track());
  {
    TagLib::RIFF::WAV::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    EXPECT_EQ(TagLib::String("Neuer Titel"), file.ID3v2Tag()->title());
    EXPECT_EQ(TagLib::String("Neuer Titel"), file.InfoTag()->title());
    EXPECT_TRUE(file.InfoTag()->artist().isEmpty());
  }

  // Removing the last value too.
  song.set_title(QString());
  song.set_albumartist(QString());
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(QString(), ReadSongFromFile(r.fileName()).title());

}

// The values of the ID3v2 tag are used before the values of the INFO tag, a value the ID3v2 tag doesn't have is read from the INFO tag.
TEST_F(TaggerTest, TestWAVAudioFileID3v2TagBeforeInfoTag) {

  TemporaryResource r(u":/audio/strawberry.wav"_s);
  SetWAVInfoTag(r.fileName(), "Info title", "Info artist");
  {
    TagLib::RIFF::WAV::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.ID3v2Tag()->setTitle("ID3v2 title");
    file.ID3v2Tag()->setYear(2020);
    ASSERT_TRUE(file.save());
  }

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"ID3v2 title"_s, song.title());
  EXPECT_EQ(2020, song.year());
  EXPECT_EQ(u"Info artist"_s, song.artist());
  EXPECT_EQ(u"Info album"_s, song.album());
  EXPECT_EQ(7, song.track());

}

// An ID3v2 tag with only a play count or rating doesn't hide the values of the INFO tag, and saving them doesn't change the INFO tag.
TEST_F(TaggerTest, TestWAVAudioFileInfoTagWithOnlyRatingInID3v2Tag) {

  TemporaryResource r(u":/audio/strawberry.wav"_s);
  SetWAVInfoTag(r.fileName(), "Info title", "Info artist");
  Song song = ReadSongFromFile(r.fileName());
  song.set_rating(0.8F);
  tagger_client_->SaveSongRatingBlocking(r.fileName(), 0.8F);

  song = ReadSongFromFile(r.fileName());
  EXPECT_FLOAT_EQ(0.8F, song.rating());
  EXPECT_EQ(u"Info title"_s, song.title());
  EXPECT_EQ(u"Info artist"_s, song.artist());

}

// An ID3v2 tag without frames doesn't hide the values of the INFO tag, for example when another program removed its frames.
TEST_F(TaggerTest, TestWAVAudioFileInfoTagWithEmptyID3v2Tag) {

  TemporaryResource r(u":/audio/strawberry.wav"_s);
  SetWAVInfoTag(r.fileName(), "Info title", "Info artist");
  {
    // An ID3v2.4 tag with only padding in an "ID3 " chunk at the end.
    QFile file(r.fileName());
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    QByteArray data = file.readAll();
    data += QByteArray("ID3 \x14\x00\x00\x00", 8) + QByteArray("ID3\x04\x00\x00\x00\x00\x00\x0A", 10) + QByteArray(10, '\0');
    const quint32 size = static_cast<quint32>(data.size() - 8);
    for (int i = 0; i < 4; ++i) data[4 + i] = static_cast<char>((size >> (8 * i)) & 0xFF);
    ASSERT_TRUE(file.seek(0));
    ASSERT_EQ(data.size(), file.write(data));
  }
  {
    TagLib::RIFF::WAV::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.hasID3v2Tag());
    ASSERT_TRUE(file.ID3v2Tag()->isEmpty());
  }

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"Info title"_s, song.title());
  EXPECT_EQ(u"Info artist"_s, song.artist());

}

// The text of an INFO tag has no defined encoding, programs on Windows write it in the local encoding, TagLib reads only UTF-8.
TEST_F(TaggerTest, TestWAVAudioFileInfoTagLocalEncoding) {

  TemporaryResource r(u":/audio/strawberry.wav"_s);
  SetWAVInfoTag(r.fileName(), "Xber", "Info artist");
  {
    QFile file(r.fileName());
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    QByteArray data = file.readAll();
    ASSERT_EQ(1, data.count("Xber"));
    // The euro sign is different from Latin-1.
    data.replace("Xber", "\xDC" "b\x80r");
    ASSERT_TRUE(file.seek(0));
    ASSERT_EQ(data.size(), file.write(data));
  }

  Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"Üb€r"_s, song.title());
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(u"Üb€r"_s, ReadSongFromFile(r.fileName()).title());

}

// Removing a field with the properties of the file also removes it from the INFO tag.
TEST_F(TaggerTest, TestWAVAudioFileInfoTagProperties) {

  TemporaryResource r(u":/audio/strawberry.wav"_s);
  SetWAVInfoTag(r.fileName(), "Info title", "Info artist");

  const TaggerTagLib tagger;
  QMap<QString, QStringList> properties;
  ASSERT_TRUE(tagger.ReadProperties(r.fileName(), &properties).success());
  EXPECT_EQ(QStringList() << u"Info title"_s, properties.value(u"TITLE"_s));
  properties.remove(u"ARTIST"_s);
  ASSERT_TRUE(tagger.WriteProperties(r.fileName(), properties, nullptr).success());

  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"Info title"_s, song.title());
  EXPECT_EQ(QString(), song.artist());

}

// Regression test: when the first frame of iTunes was empty, TagLib read the comment from the ID3v1 tag, and the comment was saved to that frame.
// A comments frame with a description is not the comment, so the ID3v1 comment is used, and the frame is kept.
TEST_F(TaggerTest, TestMP3AudioFileITunesFramesUseID3v1CommentAfterEmptyFrame) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("COMM");
    AddID3v2CommentsFrame(tag, "iTunNORM", "X");
    AddID3v2CommentsFrame(tag, "Note", "A comment");
    file.ID3v1Tag(true)->setComment("ID3v1 note");
    ASSERT_TRUE(file.save(TagLib::MPEG::File::AllTags, TagLib::File::StripOthers, TagLib::ID3v2::v4, TagLib::File::DoNotDuplicate));
  }
  ASSERT_TRUE(EmptyID3v2CommentsFrameText(r.fileName(), "iTunNORM"));
  ASSERT_EQ(QString(), ID3v2CommentsFrames(r.fileName()).value(u"iTunNORM"_s, u"missing"_s));

  Song song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"ID3v1 note"_s, song.comment());

  // Saving other tags keeps the comment, and the frame with a description.
  // The empty frame is written by TagLib without the terminator, so only the other frame is checked.
  song.set_title(u"Another title"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());
  EXPECT_EQ(u"A comment"_s, ID3v2CommentsFrames(r.fileName()).value(u"Note"_s));
  EXPECT_EQ(u"ID3v1 note"_s, ReadSongFromFile(r.fileName()).comment());

}

// The track and disc totals are not stored in the song, saving the tags keeps them.
TEST_F(TaggerTest, TestMP3AudioFileSaveKeepsTrackAndDiscTotals) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    tag->removeFrames("TRCK");
    tag->removeFrames("TPOS");
    TagLib::ID3v2::TextIdentificationFrame *track_frame = new TagLib::ID3v2::TextIdentificationFrame("TRCK", TagLib::String::UTF8);
    track_frame->setText("3/12");
    tag->addFrame(track_frame);
    TagLib::ID3v2::TextIdentificationFrame *disc_frame = new TagLib::ID3v2::TextIdentificationFrame("TPOS", TagLib::String::UTF8);
    disc_frame->setText("1/2");
    tag->addFrame(disc_frame);
    ASSERT_TRUE(file.save());
  }

  Song song;
  song.set_track(4);
  song.set_disc(2);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());

  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag();
    ASSERT_TRUE(tag);
    ASSERT_FALSE(tag->frameList("TRCK").isEmpty());
    ASSERT_FALSE(tag->frameList("TPOS").isEmpty());
    EXPECT_EQ(TagLib::String("4/12"), tag->frameList("TRCK").front()->toString());
    EXPECT_EQ(TagLib::String("2/2"), tag->frameList("TPOS").front()->toString());
  }

  const Song song_read = ReadSongFromFile(r.fileName());
  EXPECT_EQ(4, song_read.track());
  EXPECT_EQ(2, song_read.disc());

}

TEST_F(TaggerTest, TestFLACAudioFileSaveKeepsTrackAndDiscTotals) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::Ogg::XiphComment *vorbis_comment = file.xiphComment(true);
    vorbis_comment->addField("TRACKNUMBER", "3/12", true);
    vorbis_comment->addField("DISCNUMBER", "1/2", true);
    ASSERT_TRUE(file.save());
  }

  Song song;
  song.set_track(4);
  song.set_disc(2);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());

  {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    const TagLib::Ogg::FieldListMap fields = file.xiphComment()->fieldListMap();
    EXPECT_EQ(TagLib::StringList("4/12"), fields["TRACKNUMBER"]);
    EXPECT_EQ(TagLib::StringList("2/2"), fields["DISCNUMBER"]);
  }

  const Song song_read = ReadSongFromFile(r.fileName());
  EXPECT_EQ(4, song_read.track());
  EXPECT_EQ(2, song_read.disc());

}

TEST_F(TaggerTest, TestWavPackAudioFileSaveKeepsTrackAndDiscTotals) {

  TemporaryResource r(u":/audio/strawberry.wv"_s);

  {
    TagLib::WavPack::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    TagLib::APE::Tag *tag = file.APETag(true);
    tag->addValue("TRACK", "3/12", true);
    tag->addValue("DISC", "1/2", true);
    ASSERT_TRUE(file.save());
  }

  Song song;
  song.set_track(4);
  song.set_disc(2);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());

  {
    TagLib::WavPack::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    const TagLib::APE::ItemListMap items = file.APETag()->itemListMap();
    EXPECT_EQ(TagLib::String("4/12"), items["TRACK"].toString());
    EXPECT_EQ(TagLib::String("2/2"), items["DISC"].toString());
  }

  const Song song_read = ReadSongFromFile(r.fileName());
  EXPECT_EQ(4, song_read.track());
  EXPECT_EQ(2, song_read.disc());

}

TEST_F(TaggerTest, TestM4AAudioFileSaveKeepsTrackAndDiscTotals) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);

  {
    TagLib::MP4::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    file.tag()->setItem("trkn", TagLib::MP4::Item(3, 12));
    file.tag()->setItem("disk", TagLib::MP4::Item(1, 2));
    ASSERT_TRUE(file.save());
  }

  Song song;
  song.set_track(4);
  song.set_disc(2);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());

  {
    TagLib::MP4::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    const TagLib::MP4::Item::IntPair track = file.tag()->item("trkn").toIntPair();
    const TagLib::MP4::Item::IntPair disc = file.tag()->item("disk").toIntPair();
    EXPECT_EQ(4, track.first);
    EXPECT_EQ(12, track.second);
    EXPECT_EQ(2, disc.first);
    EXPECT_EQ(2, disc.second);
  }

  const Song song_read = ReadSongFromFile(r.fileName());
  EXPECT_EQ(4, song_read.track());
  EXPECT_EQ(2, song_read.disc());

}

TEST_F(TaggerTest, TestRequestsAfterExit) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  QEventLoop loop;
  QObject::connect(tagger_client_, &TaggerClient::ExitFinished, &loop, &QEventLoop::quit);
  tagger_client_->ExitAsync();
  loop.exec();

  // Requests made after exiting, from the thread the tagger moved back to, for example when a write finished during exiting and the file is read again.
  // Reading is not done, writing is done directly.
  TaggerReadFileReplyPtr read_reply = tagger_client_->ReadFileAsync(r.fileName());
  TaggerReplyPtr playcount_reply = tagger_client_->SaveSongPlaycountAsync(r.fileName(), 9);

  EXPECT_FALSE(read_reply->finished());
  EXPECT_TRUE(playcount_reply->finished());
  EXPECT_TRUE(playcount_reply->success());

  Song song;
  ASSERT_TRUE(TaggerTagLib().ReadFile(r.fileName(), song).success());
  EXPECT_EQ(9U, song.playcount());

}

// Updating a file reads the tags from the file, and writes only the changed tags.
TEST_F(TaggerTest, TestUpdateFile) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  Song song;
  song.set_title(u"Title"_s);
  song.set_artist(u"Artist"_s);
  song.set_composer(u"Composer"_s);
  ASSERT_TRUE(WriteSongToFile(song, r.fileName()).success());

  const auto update_file = [this, &r](const std::function<bool(Song &song)> &update_song) {
    TaggerReplyPtr reply = tagger_client_->UpdateFileAsync(r.fileName(), update_song);
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();
    return reply->result();
  };

  // The update gets the tags of the file.
  QString composer;
  EXPECT_TRUE(update_file([&composer](Song &file_song) {
    composer = file_song.composer();
    file_song.set_artist(u"Updated artist"_s);
    return true;
  }).success());
  EXPECT_EQ(u"Composer"_s, composer);
  song = ReadSongFromFile(r.fileName());
  EXPECT_EQ(u"Updated artist"_s, song.artist());
  EXPECT_EQ(u"Title"_s, song.title());
  EXPECT_EQ(u"Composer"_s, song.composer());

  // The file isn't written when the update can't change the tags.
  EXPECT_FALSE(update_file([](Song &file_song) {
    file_song.set_title(u"Not written"_s);
    return false;
  }).success());
  EXPECT_EQ(u"Title"_s, ReadSongFromFile(r.fileName()).title());

}

// Adds a cover in the old base64 encoded COVERART field, TagLib reads it as a picture of the Vorbis comment.
void AddLegacyCoverArt(TagLib::Ogg::XiphComment *vorbis_comment) {
  QFile cover_file(u":/pictures/strawberry.png"_s);
  ASSERT_TRUE(cover_file.open(QIODevice::ReadOnly));
  const QByteArray cover_data = cover_file.readAll().toBase64();
  vorbis_comment->addField("COVERART", TagLib::String(cover_data.constData()), true);
  vorbis_comment->addField("COVERARTMIME", "image/png", true);
}

// Regression test: removing the cover left the COVERARTMIME field of the cover in the old COVERART field.
TEST_F(TaggerTest, TestOggLegacyCoverArtRemoved) {

  TemporaryResource r(u":/audio/strawberry.ogg"_s);
  {
    TagLib::Ogg::Vorbis::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    AddLegacyCoverArt(file.tag());
    ASSERT_TRUE(file.save());
  }
  ASSERT_FALSE(ReadCoverFromFile(r.fileName()).isNull());

  EXPECT_TRUE(WriteCoverToFile(r.fileName(), SaveTagCoverData()).success());
  EXPECT_TRUE(ReadCoverFromFile(r.fileName()).isNull());
  EXPECT_FALSE(ReadSongFromFile(r.fileName()).art_embedded());

  TagLib::Ogg::Vorbis::File file(TagLibFileName(r.fileName()).data());
  ASSERT_TRUE(file.isValid());
  EXPECT_TRUE(file.tag()->pictureList().isEmpty());
  EXPECT_FALSE(file.tag()->contains("COVERART"));
  EXPECT_FALSE(file.tag()->contains("COVERARTMIME"));

}

// Regression test: the covers in the Vorbis comment of a FLAC file, like the cover in the old COVERART field, were not removed when the cover was removed or replaced, and other players show them.
TEST_F(TaggerTest, TestFLACVorbisCommentCoverRemoved) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);
  {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    AddLegacyCoverArt(file.xiphComment(true));
    ASSERT_TRUE(file.save());
  }
  {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    ASSERT_TRUE(file.xiphComment());
    ASSERT_EQ(1U, file.xiphComment()->pictureList().size());
  }

  // Replacing the cover saves it as a picture of the FLAC file, the old cover is removed.
  EXPECT_TRUE(WriteCoverToFile(r.fileName(), u":/pictures/strawberry.png"_s).success());
  {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    EXPECT_EQ(1U, file.pictureList().size());
    EXPECT_TRUE(!file.xiphComment() || file.xiphComment()->pictureList().isEmpty());
    EXPECT_TRUE(!file.xiphComment() || !file.xiphComment()->contains("COVERARTMIME"));
  }

  EXPECT_TRUE(WriteCoverToFile(r.fileName(), SaveTagCoverData()).success());
  {
    TagLib::FLAC::File file(TagLibFileName(r.fileName()).data());
    ASSERT_TRUE(file.isValid());
    EXPECT_TRUE(file.pictureList().isEmpty());
    EXPECT_TRUE(!file.xiphComment() || file.xiphComment()->pictureList().isEmpty());
  }

}

#if defined(HAVE_TAGLIB_DSFFILE) || defined(HAVE_TAGLIB_DSDIFFFILE)

// Writes a file with one block of DSD silence, the size of the samples is 1 bit.
constexpr quint32 kDSDSampleRate = 2822400;
constexpr quint32 kDSDBlockSize = 4096;
constexpr char kDSDSilence = 0x69;

// Checks that saving keeps the ID3v2 version of the file, and that an explicit version is used.
template <typename ID3v2VersionFunc>
void CheckKeepsID3v2Version(TaggerClient *tagger_client, const QString &filename, ID3v2VersionFunc id3v2_version) {

  const auto write_file = [tagger_client, &filename](const Song &song, const TagID3v2Version tag_id3v2_version) {
    TaggerReplyPtr reply = tagger_client->WriteFileAsync(filename, song, SaveTagsOption::Tags, SaveTagCoverData(), tag_id3v2_version);
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();
    return reply->result().success();
  };

  Song song;
  song.set_title(u"Strawberry"_s);
  ASSERT_TRUE(write_file(song, TagID3v2Version::V3));
  ASSERT_EQ(3, id3v2_version());

  song.set_artist(u"Strawberry Artist"_s);
  EXPECT_TRUE(write_file(song, TagID3v2Version::Default));
  EXPECT_EQ(3, id3v2_version());

  EXPECT_TRUE(write_file(song, TagID3v2Version::V4));
  EXPECT_EQ(4, id3v2_version());

}

#endif

#ifdef HAVE_TAGLIB_DSFFILE

QByteArray DSFFileData() {

  QByteArray data;
  QDataStream s(&data, QIODevice::WriteOnly);
  s.setByteOrder(QDataStream::LittleEndian);
  const quint64 data_chunk_size = 12 + (kDSDBlockSize * 2);
  const quint64 file_size = 28 + 52 + data_chunk_size;
  s.writeRawData("DSD ", 4);
  s << quint64(28) << file_size << quint64(0);
  s.writeRawData("fmt ", 4);
  // Version, DSD raw, stereo, 2 channels, sample rate, bits per sample, samples, block size per channel, reserved.
  s << quint64(52) << quint32(1) << quint32(0) << quint32(2) << quint32(2) << kDSDSampleRate << quint32(1) << quint64(kDSDBlockSize * 8) << kDSDBlockSize << quint32(0);
  s.writeRawData("data", 4);
  s << data_chunk_size;
  data.append(QByteArray(kDSDBlockSize * 2, kDSDSilence));
  return data;

}

// Regression test: DSF files were saved with ID3v2.4 tags, ID3v2.3 tags were converted.
TEST_F(TaggerTest, TestDSFKeepsID3v2VersionWhenSaving) {

  TemporaryDataFile temporary_file(u"dsf"_s, DSFFileData());
  const QString filename = temporary_file.fileName();
  {
    TagLib::DSF::File file(TagLibFileName(filename).data());
    ASSERT_TRUE(file.isValid());
  }

  CheckKeepsID3v2Version(tagger_client_, filename, [&filename]() {
    TagLib::DSF::File file(TagLibFileName(filename).data());
    return file.isValid() && file.tag() && !file.tag()->isEmpty() ? static_cast<int>(file.tag()->header()->majorVersion()) : 0;
  });

}

#endif

#ifdef HAVE_TAGLIB_DSDIFFFILE

// Writes a chunk of a DSDIFF file, the chunks have an even size.
void WriteDSDIFFChunk(QDataStream &s, const char *id, const QByteArray &chunk_data) {
  s.writeRawData(id, 4);
  s << quint64(chunk_data.size());
  s.writeRawData(chunk_data.constData(), static_cast<int>(chunk_data.size()));
  if (chunk_data.size() % 2 != 0) s << quint8(0);
}

QByteArray DSDIFFFileData() {

  QByteArray fver;
  QDataStream(&fver, QIODevice::WriteOnly) << quint32(0x01050000);

  QByteArray fs;
  QDataStream(&fs, QIODevice::WriteOnly) << kDSDSampleRate;
  QByteArray chnl;
  {
    QDataStream s(&chnl, QIODevice::WriteOnly);
    s << quint16(2);
    s.writeRawData("SLFT", 4);
    s.writeRawData("SRGT", 4);
  }
  QByteArray cmpr;
  {
    QDataStream s(&cmpr, QIODevice::WriteOnly);
    s.writeRawData("DSD ", 4);
    s << quint8(14);
    s.writeRawData("not compressed", 14);
  }
  QByteArray prop;
  {
    QDataStream s(&prop, QIODevice::WriteOnly);
    s.writeRawData("SND ", 4);
    WriteDSDIFFChunk(s, "FS  ", fs);
    WriteDSDIFFChunk(s, "CHNL", chnl);
    WriteDSDIFFChunk(s, "CMPR", cmpr);
  }

  QByteArray form;
  {
    QDataStream s(&form, QIODevice::WriteOnly);
    s.writeRawData("DSD ", 4);
    WriteDSDIFFChunk(s, "FVER", fver);
    WriteDSDIFFChunk(s, "PROP", prop);
    WriteDSDIFFChunk(s, "DSD ", QByteArray(kDSDBlockSize * 2, kDSDSilence));
  }

  QByteArray data;
  QDataStream s(&data, QIODevice::WriteOnly);
  WriteDSDIFFChunk(s, "FRM8", form);
  return data;

}

// Regression test: DSDIFF files were saved with ID3v2.4 tags, ID3v2.3 tags were converted.
TEST_F(TaggerTest, TestDSDIFFKeepsID3v2VersionWhenSaving) {

  TemporaryDataFile temporary_file(u"dff"_s, DSDIFFFileData());
  const QString filename = temporary_file.fileName();
  {
    TagLib::DSDIFF::File file(TagLibFileName(filename).data());
    ASSERT_TRUE(file.isValid());
  }

  CheckKeepsID3v2Version(tagger_client_, filename, [&filename]() {
    TagLib::DSDIFF::File file(TagLibFileName(filename).data());
    return file.isValid() && file.hasID3v2Tag() ? static_cast<int>(file.ID3v2Tag()->header()->majorVersion()) : 0;
  });

}


#endif

// The extended tags of the tag table: all text fields as a property map, a custom field is added, kept and removed, the standard fields stay readable.
TEST_F(TaggerTest, TestReadWriteProperties) {

  for (const QString &resource : {u":/audio/strawberry.mp3"_s, u":/audio/strawberry.flac"_s, u":/audio/strawberry.ogg"_s, u":/audio/strawberry.m4a"_s}) {
    SCOPED_TRACE(resource.toStdString());
    TemporaryResource r(resource);

    QMap<QString, QStringList> properties;
    ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(r.fileName(), &properties).success());

    properties.insert(u"TITLE"_s, QStringList() << u"Extended title"_s);
    properties.insert(u"ARTIST"_s, QStringList() << u"Artist A"_s << u"Artist B"_s);
    properties.insert(u"ISRC"_s, QStringList() << u"DEA620900001"_s);
    properties.insert(u"MUSICBRAINZ_ALBUMID"_s, QStringList() << u"1c5f4b3a-0000-4000-8000-000000000000"_s);
    QStringList unsupported;
    ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(r.fileName(), properties, &unsupported).success());
    EXPECT_TRUE(unsupported.isEmpty()) << unsupported.join(u", "_s).toStdString();

    QMap<QString, QStringList> read_properties;
    ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(r.fileName(), &read_properties).success());
    EXPECT_EQ(read_properties.value(u"TITLE"_s), QStringList() << u"Extended title"_s);
    EXPECT_EQ(read_properties.value(u"ARTIST"_s), QStringList() << u"Artist A"_s << u"Artist B"_s);
    EXPECT_EQ(read_properties.value(u"ISRC"_s), QStringList() << u"DEA620900001"_s);
    EXPECT_EQ(read_properties.value(u"MUSICBRAINZ_ALBUMID"_s), QStringList() << u"1c5f4b3a-0000-4000-8000-000000000000"_s);

    const Song song = ReadSongFromFile(r.fileName());
    EXPECT_EQ(song.title(), u"Extended title"_s);

    read_properties.remove(u"ISRC"_s);
    ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(r.fileName(), read_properties).success());
    QMap<QString, QStringList> removed_properties;
    ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(r.fileName(), &removed_properties).success());
    EXPECT_FALSE(removed_properties.contains(u"ISRC"_s));
    EXPECT_EQ(removed_properties.value(u"TITLE"_s), QStringList() << u"Extended title"_s);
  }

}

// The song and the text tags are read from one opening of the file, and an update of the text tags is written with the song in the same write.
TEST_F(TaggerTest, TestUpdateFileWithProperties) {

  for (const QString &resource : {u":/audio/strawberry.mp3"_s, u":/audio/strawberry.flac"_s, u":/audio/strawberry.opus"_s, u":/audio/strawberry.m4a"_s}) {
    SCOPED_TRACE(resource.toStdString());
    TemporaryResource r(resource);

    QMap<QString, QStringList> properties;
    properties.insert(u"TITLE"_s, QStringList() << u"Title"_s);
    properties.insert(u"GENRE"_s, QStringList() << u"Rock"_s << u"Pop"_s);
    ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(r.fileName(), properties).success());

    Song song;
    QMap<QString, QStringList> read_properties;
    ASSERT_TRUE(tagger_client_->ReadFileBlocking(r.fileName(), song, &read_properties).success());
    EXPECT_EQ(song.title(), u"Title"_s);
    QMap<QString, QStringList> expected_properties;
    ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(r.fileName(), &expected_properties).success());
    EXPECT_EQ(read_properties, expected_properties);
    EXPECT_EQ(read_properties.value(u"GENRE"_s), QStringList() << u"Rock"_s << u"Pop"_s);

    QMap<QString, QStringList> properties_before_update;
    TaggerReplyPtr reply = tagger_client_->UpdateFileAsync(r.fileName(), [](Song &update_song) {
      update_song.set_title(u"New title"_s);
      update_song.set_artist(u"Artist A Artist B"_s);
      return true;
    }, [&properties_before_update](const QMap<QString, QStringList> &properties_before, QMap<QString, QStringList> *update_properties) {
      properties_before_update = properties_before;
      EXPECT_EQ(update_properties->value(u"TITLE"_s), QStringList() << u"New title"_s);
      update_properties->insert(u"ARTIST"_s, QStringList() << u"Artist A"_s << u"Artist B"_s);
      // Like the tag table, the values of an unchanged field are written as the file had them.
      update_properties->insert(u"GENRE"_s, properties_before.value(u"GENRE"_s));
      return true;
    });
    QEventLoop loop;
    QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();
    ASSERT_TRUE(reply->success()) << reply->error().toStdString();
    EXPECT_EQ(properties_before_update.value(u"GENRE"_s), QStringList() << u"Rock"_s << u"Pop"_s);

    QMap<QString, QStringList> updated_properties;
    ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(r.fileName(), &updated_properties).success());
    EXPECT_EQ(updated_properties.value(u"TITLE"_s), QStringList() << u"New title"_s);
    EXPECT_EQ(updated_properties.value(u"ARTIST"_s), QStringList() << u"Artist A"_s << u"Artist B"_s);
    EXPECT_EQ(updated_properties.value(u"GENRE"_s), QStringList() << u"Rock"_s << u"Pop"_s);
  }

}

namespace {

void WaitForReply(const TaggerReplyPtr &reply) {

  QEventLoop loop;
  QObject::connect(&*reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
  if (!reply->finished()) loop.exec();

}

// The values of the tags which the tag table can change.
QMap<QString, QString> TagTableValues(const Song &song) {

  QMap<QString, QString> values;
  values.insert(u"title"_s, song.title());
  values.insert(u"artist"_s, song.artist());
  values.insert(u"album"_s, song.album());
  values.insert(u"albumartist"_s, song.albumartist());
  values.insert(u"track"_s, QString::number(song.track()));
  values.insert(u"disc"_s, QString::number(song.disc()));
  values.insert(u"year"_s, QString::number(song.year()));
  values.insert(u"genre"_s, song.genre());
  values.insert(u"bpm"_s, QString::number(song.bpm()));
  values.insert(u"composer"_s, song.composer());
  values.insert(u"performer"_s, song.performer());
  values.insert(u"grouping"_s, song.grouping());
  values.insert(u"comment"_s, song.comment());
  values.insert(u"titlesort"_s, song.titlesort());
  values.insert(u"artistsort"_s, song.artistsort());
  values.insert(u"albumsort"_s, song.albumsort());
  values.insert(u"albumartistsort"_s, song.albumartistsort());
  values.insert(u"composersort"_s, song.composersort());
  values.insert(u"performersort"_s, song.performersort());
  values.insert(u"compilation"_s, song.compilation() ? u"1"_s : u"0"_s);
  return values;

}

void SetTagTableValue(Song *song, const QString &field, const bool clear) {

  const QString text = clear ? QString() : u"New "_s + field;
  const int number = clear ? -1 : 7;
  if (field == "title"_L1) song->set_title(text);
  else if (field == "artist"_L1) song->set_artist(text);
  else if (field == "album"_L1) song->set_album(text);
  else if (field == "albumartist"_L1) song->set_albumartist(text);
  else if (field == "track"_L1) song->set_track(number);
  else if (field == "disc"_L1) song->set_disc(number);
  else if (field == "year"_L1) song->set_year(clear ? -1 : 1987);
  else if (field == "genre"_L1) song->set_genre(text);
  else if (field == "composer"_L1) song->set_composer(text);
  else if (field == "performer"_L1) song->set_performer(text);
  else if (field == "grouping"_L1) song->set_grouping(text);
  else if (field == "comment"_L1) song->set_comment(text);
  else if (field == "titlesort"_L1) song->set_titlesort(text);
  else if (field == "artistsort"_L1) song->set_artistsort(text);
  else if (field == "albumsort"_L1) song->set_albumsort(text);
  else if (field == "albumartistsort"_L1) song->set_albumartistsort(text);
  else if (field == "composersort"_L1) song->set_composersort(text);
  else if (field == "performersort"_L1) song->set_performersort(text);
  else if (field == "compilation"_L1) song->set_compilation(!clear);

}

}  // namespace

// Every tag the tag table changes is in the text tags which are reported before and after writing, so writing the previous text tags again restores all of them.
// Not with ASF files, TagLib joins several artists to one, and doesn't keep the order of other values.
TEST_F(TaggerTest, TestSavedPropertiesRestoreAllFields) {

  QStringList resources = QStringList() << u"aif"_s << u"flac"_s << u"m4a"_s << u"mp3"_s << u"oga"_s << u"ogg"_s << u"opus"_s << u"spx"_s << u"tta"_s << u"wav"_s << u"wv"_s;
  QMap<QString, QByteArray> file_data;
#ifdef HAVE_TAGLIB_DSFFILE
  file_data.insert(u"dsf"_s, DSFFileData());
#endif
#ifdef HAVE_TAGLIB_DSDIFFFILE
  file_data.insert(u"dff"_s, DSDIFFFileData());
#endif
  resources << file_data.keys();
  for (const QString &extension : resources) {
    for (const bool empty : {false, true}) {
      for (const bool clear : {false, true}) {
        if (empty && clear) continue;
        SCOPED_TRACE(QString(extension + (empty ? u" without tags"_s : u" with tags"_s) + (clear ? u", clearing"_s : u", setting"_s)).toStdString());
        TemporaryResource r(u":/audio/strawberry."_s + extension);
        if (file_data.contains(extension)) {
          QFile file(r.fileName());
          ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
          file.write(file_data.value(extension));
        }
        QMap<QString, QStringList> properties;
        if (!empty) {
          const QStringList keys = QStringList() << u"TITLE"_s << u"ALBUM"_s << u"ALBUMARTIST"_s << u"COMPOSER"_s << u"PERFORMER"_s << u"ORIGINALARTIST"_s << u"WORK"_s << u"GROUPING"_s << u"COMMENT"_s << u"TITLESORT"_s << u"ARTISTSORT"_s << u"ALBUMSORT"_s << u"ALBUMARTISTSORT"_s << u"COMPOSERSORT"_s << u"PERFORMERSORT"_s << u"ISRC"_s;
          for (const QString &key : keys) properties.insert(key, QStringList() << u"Old "_s + key);
          properties.insert(u"ARTIST"_s, QStringList() << u"Artist A"_s << u"Artist B"_s);
          properties.insert(u"GENRE"_s, QStringList() << u"Rock"_s << u"Own genre"_s);
          properties.insert(u"DATE"_s, QStringList() << u"2001-05-06"_s);
          properties.insert(u"TRACKNUMBER"_s, QStringList() << u"3/12"_s);
          properties.insert(u"DISCNUMBER"_s, QStringList() << u"1/2"_s);
          properties.insert(u"BPM"_s, QStringList() << u"120"_s);
          properties.insert(u"COMPILATION"_s, QStringList() << (clear ? u"1"_s : u"0"_s));
        }
        ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(r.fileName(), properties).success());

        QMap<QString, QStringList> original_properties;
        Song original_song;
        ASSERT_TRUE(tagger_client_->ReadFileBlocking(r.fileName(), original_song, &original_properties).success());
        const QMap<QString, QString> original_values = TagTableValues(original_song);

        const QStringList fields = original_values.keys();
        for (const QString &field : fields) {
          SCOPED_TRACE(field.toStdString());
          QMap<QString, QStringList> before;
          QMap<QString, QStringList> after;
          TaggerReplyPtr reply = tagger_client_->UpdateFileAsync(r.fileName(), [field, clear](Song &song) {
            SetTagTableValue(&song, field, clear);
            return true;
          }, [field, clear](const QMap<QString, QStringList>&, QMap<QString, QStringList> *update_properties) {
            if (field != "bpm"_L1) return false;
            if (clear) return update_properties->remove(u"BPM"_s) > 0;
            update_properties->insert(u"BPM"_s, QStringList() << u"133"_s);
            return true;
          }, [&before, &after](const QMap<QString, QStringList> &properties_before, const QMap<QString, QStringList> &properties_after) {
            before = properties_before;
            after = properties_after;
          });
          WaitForReply(reply);
          ASSERT_TRUE(reply->success()) << reply->error().toStdString();
          EXPECT_EQ(before, original_properties);

          QMap<QString, QStringList> changed_properties;
          Song changed_song;
          ASSERT_TRUE(tagger_client_->ReadFileBlocking(r.fileName(), changed_song, &changed_properties).success());
          EXPECT_EQ(after, changed_properties);
          // A field which was changed in the file is also changed in the text tags.
          if (TagTableValues(changed_song) != original_values) {
            EXPECT_NE(before, after);
          }

          TaggerReplyPtr restore_reply = tagger_client_->UpdatePropertiesAsync(r.fileName(), [before, after](const QMap<QString, QStringList> &current, QMap<QString, QStringList> *update_properties) {
            EXPECT_EQ(current, after);
            *update_properties = before;
            return true;
          });
          WaitForReply(restore_reply);
          ASSERT_TRUE(restore_reply->success()) << restore_reply->error().toStdString();
          QMap<QString, QStringList> restored_properties;
          Song restored_song;
          ASSERT_TRUE(tagger_client_->ReadFileBlocking(r.fileName(), restored_song, &restored_properties).success());
          EXPECT_EQ(restored_properties, original_properties);
          EXPECT_EQ(TagTableValues(restored_song), original_values);
        }
      }
    }
  }

}

// The comments with a description, like the normalization info of iTunes, are other tags than the comment, and the full date is kept in both versions of ID3v2.
TEST_F(TaggerTest, TestSavedPropertiesRestoreID3v2Tags) {

  for (const TagID3v2Version version : {TagID3v2Version::V3, TagID3v2Version::V4}) {
    SCOPED_TRACE(version == TagID3v2Version::V3 ? "ID3v2.3" : "ID3v2.4");
    TemporaryResource r(u":/audio/strawberry.mp3"_s);
    {
      TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
      ASSERT_TRUE(file.isValid());
      TagLib::PropertyMap map;
      map.insert("DATE", TagLib::String("2001-05-06"));
      // The frame for the grouping is the work in the text tags.
      map.insert("WORK", TagLib::String("Grouping"));
      map.insert("TITLE", TagLib::String("Title"));
      file.ID3v2Tag(true)->setProperties(map);
      for (const char *description : {"iTunNORM", ""}) {
        TagLib::ID3v2::CommentsFrame *frame = new TagLib::ID3v2::CommentsFrame(TagLib::String::Latin1);
        frame->setLanguage("eng");
        frame->setDescription(description);
        frame->setText(*description ? " 0000 0001" : "Comment");
        file.ID3v2Tag()->addFrame(frame);
      }
      ASSERT_TRUE(file.save());
    }
    // Saved again to convert the version.
    {
      Song song;
      ASSERT_TRUE(tagger_client_->ReadFileBlocking(r.fileName(), song).success());
      TaggerReplyPtr reply = tagger_client_->WriteFileAsync(r.fileName(), song, SaveTagsOption::Tags, SaveTagCoverData(), version);
      WaitForReply(reply);
      ASSERT_TRUE(reply->success());
    }
    const auto id3v2_version = [&r]() {
      TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
      return file.isValid() && file.hasID3v2Tag() ? file.ID3v2Tag()->header()->majorVersion() : 0;
    };
    ASSERT_EQ(version == TagID3v2Version::V3 ? 3U : 4U, id3v2_version());
    QMap<QString, QStringList> original_properties;
    ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(r.fileName(), &original_properties).success());
    ASSERT_EQ(QStringList() << u"2001-05-06"_s, original_properties.value(u"DATE"_s));
    ASSERT_EQ(QStringList() << u"Comment"_s, original_properties.value(u"COMMENT"_s));
    ASSERT_EQ(QStringList() << u" 0000 0001"_s, original_properties.value(u"COMMENT:ITUNNORM"_s));

    QMap<QString, QStringList> before;
    QMap<QString, QStringList> after;
    TaggerReplyPtr reply = tagger_client_->UpdateFileAsync(r.fileName(), [](Song &song) {
      song.set_comment(u"New comment"_s);
      song.set_grouping(QString());
      song.set_year(1987);
      return true;
    }, TaggerClient::UpdateProperties(), [&before, &after](const QMap<QString, QStringList> &properties_before, const QMap<QString, QStringList> &properties_after) {
      before = properties_before;
      after = properties_after;
    });
    WaitForReply(reply);
    ASSERT_TRUE(reply->success());
    EXPECT_EQ(original_properties, before);
    EXPECT_EQ(QStringList() << u"New comment"_s, after.value(u"COMMENT"_s));
    EXPECT_EQ(QStringList() << u"1987"_s, after.value(u"DATE"_s));
    EXPECT_EQ(QStringList() << u"Grouping"_s, before.value(u"WORK"_s));
    EXPECT_FALSE(after.contains(u"WORK"_s));
    EXPECT_EQ(QStringList() << u" 0000 0001"_s, after.value(u"COMMENT:ITUNNORM"_s));

    TaggerReplyPtr restore_reply = tagger_client_->UpdatePropertiesAsync(r.fileName(), [before](const QMap<QString, QStringList>&, QMap<QString, QStringList> *properties) {
      *properties = before;
      return true;
    });
    WaitForReply(restore_reply);
    ASSERT_TRUE(restore_reply->success());
    QMap<QString, QStringList> restored_properties;
    ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(r.fileName(), &restored_properties).success());
    EXPECT_EQ(original_properties, restored_properties);
    EXPECT_EQ(version == TagID3v2Version::V3 ? 3U : 4U, id3v2_version());
  }

}

// Without a change the file is not written, and it's not an error.
TEST_F(TaggerTest, TestUpdatePropertiesWithoutChange) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  const auto data = [&r]() {
    QFile file(r.fileName());
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
  };
  const QByteArray data_before = data();
  bool saved = false;
  TaggerReplyPtr reply = tagger_client_->UpdatePropertiesAsync(r.fileName(), [](const QMap<QString, QStringList>&, QMap<QString, QStringList> *properties) {
    properties->clear();
    return false;
  }, [&saved](const QMap<QString, QStringList>&, const QMap<QString, QStringList>&) { saved = true; });
  WaitForReply(reply);
  EXPECT_TRUE(reply->success());
  EXPECT_FALSE(saved);
  EXPECT_EQ(data_before, data());

}

namespace {

TagLib::StringList StringList(const std::initializer_list<const char*> values) {

  TagLib::StringList list;
  for (const char *value : values) list.append(TagLib::String(value, TagLib::String::UTF8));
  return list;

}

void SetMP4Items(const QString &filename, const std::initializer_list<std::pair<const char*, TagLib::MP4::Item>> items) {

  TagLib::MP4::File file(TagLibFileName(filename).data());
  ASSERT_TRUE(file.isValid());
  for (const auto &[name, item] : items) file.tag()->setItem(name, item);
  ASSERT_TRUE(file.save());

}

TagLib::MP4::ItemMap MP4Items(const QString &filename) {

  TagLib::MP4::File file(TagLibFileName(filename).data());
  return file.isValid() && file.tag() ? file.tag()->itemMap() : TagLib::MP4::ItemMap();

}

}  // namespace

// Regression test: saving one tag replaced items with multiple values by one value, the date by the year, and added empty items.
TEST_F(TaggerTest, TestMP4AudioFileSavingOneTagKeepsOtherTags) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);
  TagLib::MP4::CoverArtList covers;
  for (const char *data : { "front", "back", "booklet" }) covers.append(TagLib::MP4::CoverArt(TagLib::MP4::CoverArt::PNG, data));
  SetMP4Items(r.fileName(), {
    { "\251ART", StringList({ "Artist 1", "Artist 2" }) },
    { "\251gen", StringList({ "Rock", "Pop" }) },
    { "\251wrt", StringList({ "Composer 1", "Composer 2" }) },
    { "aART", StringList({ "Album artist 1", "Album artist 2" }) },
    { "\251day", StringList({ "2020-05-17" }) },
    { "\251lyr", StringList({ "Line one", "Line two" }) },
    { "----:com.apple.iTunes:CONDUCTOR", StringList({ "Conductor" }) },
    { "----:com.apple.iTunes:MY FIELD", StringList({ "Value 1", "Value 2" }) },
    { "----:com.apple.iTunes:replaygain_track_gain", StringList({ "-7.00 dB" }) },
    { "covr", covers },
  });
  {
    TagLib::MP4::File file(TagLibFileName(r.fileName()).data());
    file.tag()->removeItem("\251grp");
    file.tag()->removeItem("cpil");
    ASSERT_TRUE(file.save());
  }
  const TagLib::MP4::ItemMap expected = MP4Items(r.fileName());

  Song song = ReadSongFromFile(r.fileName());
  song.set_title(u"New title"_s);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());

  const TagLib::MP4::ItemMap items = MP4Items(r.fileName());
  EXPECT_EQ(StringList({ "New title" }), items["\251nam"].toStringList());
  for (const char *name : { "\251ART", "\251gen", "\251wrt", "aART", "\251day", "\251lyr", "----:com.apple.iTunes:CONDUCTOR", "----:com.apple.iTunes:MY FIELD", "----:com.apple.iTunes:replaygain_track_gain" }) {
    EXPECT_EQ(expected[name].toStringList(), items[name].toStringList()) << name;
  }
  EXPECT_FALSE(items.contains("\251grp"));
  EXPECT_FALSE(items.contains("cpil"));
  for (TagLib::MP4::ItemMap::ConstIterator it = items.begin(); it != items.end(); ++it) {
    EXPECT_TRUE(expected.contains(it->first)) << it->first.to8Bit(true);
  }
  ASSERT_EQ(3U, items["covr"].toCoverArtList().size());
  EXPECT_EQ(TagLib::ByteVector("booklet"), items["covr"].toCoverArtList()[2].data());

}

// An item which was changed is replaced, also when it had multiple values.
TEST_F(TaggerTest, TestMP4AudioFileSavingChangedTagReplacesAllValues) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);
  SetMP4Items(r.fileName(), { { "\251ART", StringList({ "Artist 1", "Artist 2" }) }, { "\251wrt", StringList({ "Composer 1", "Composer 2" }) }, { "\251day", StringList({ "2020-05-17" }) } });

  Song song = ReadSongFromFile(r.fileName());
  song.set_artist(u"New artist"_s);
  song.set_composer(QString());
  song.set_year(2021);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());

  const TagLib::MP4::ItemMap items = MP4Items(r.fileName());
  EXPECT_EQ(StringList({ "New artist" }), items["\251ART"].toStringList());
  EXPECT_TRUE(!items.contains("\251wrt") || items["\251wrt"].toStringList().toString().isEmpty());
  EXPECT_EQ(StringList({ "2021" }), items["\251day"].toStringList());

}

// Fields without an MP4 item are saved as iTunes freeform items, which TagLib 1 doesn't read and write as properties.
TEST_F(TaggerTest, TestMP4AudioFileFreeformProperties) {

  TemporaryResource r(u":/audio/strawberry.m4a"_s);
  SetMP4Items(r.fileName(), { { "----:com.apple.iTunes:replaygain_album_gain", StringList({ "+2.50 dB" }) } });

  QMap<QString, QStringList> properties;
  ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(r.fileName(), &properties).success());
  EXPECT_EQ(QStringList(u"+2.50 dB"_s), properties.value(u"REPLAYGAIN_ALBUM_GAIN"_s));

  properties.insert(u"MY OWN FIELD"_s, QStringList() << u"Value 1"_s << u"Value 2"_s);
  properties.insert(u"REPLAYGAIN_TRACK_GAIN"_s, QStringList() << u"-7.00 dB"_s);
  properties.insert(u"FMPS_RATING"_s, QStringList() << u"0.8"_s);
  properties.insert(u"ORIGINALYEAR"_s, QStringList() << u"1999"_s);
  properties.insert(u"ARTIST"_s, QStringList() << u"Artist 1"_s << u"Artist 2"_s);
  properties.insert(u"LYRICS:ENG"_s, QStringList() << u"Lyrics"_s);
  QStringList unsupported_keys;
  ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(r.fileName(), properties, &unsupported_keys).success());
#if TAGLIB_MAJOR_VERSION >= 2
  EXPECT_TRUE(unsupported_keys.isEmpty());
#else
  EXPECT_EQ(QStringList(u"LYRICS:ENG"_s), unsupported_keys);
#endif

  TagLib::MP4::ItemMap items = MP4Items(r.fileName());
  EXPECT_EQ(StringList({ "Value 1", "Value 2" }), items["----:com.apple.iTunes:MY OWN FIELD"].toStringList());
  EXPECT_EQ(StringList({ "-7.00 dB" }), items["----:com.apple.iTunes:replaygain_track_gain"].toStringList());
  EXPECT_EQ(StringList({ "+2.50 dB" }), items["----:com.apple.iTunes:replaygain_album_gain"].toStringList());
  EXPECT_EQ(StringList({ "Artist 1", "Artist 2" }), items["\251ART"].toStringList());

  // Strawberry reads the rating and the original year from these items.
  const Song song = ReadSongFromFile(r.fileName());
  EXPECT_FLOAT_EQ(0.8F, song.rating());
  EXPECT_EQ(1999, song.originalyear());

  QMap<QString, QStringList> read_properties;
  ASSERT_TRUE(tagger_client_->ReadPropertiesBlocking(r.fileName(), &read_properties).success());
  EXPECT_EQ(QStringList() << u"Value 1"_s << u"Value 2"_s, read_properties.value(u"MY OWN FIELD"_s));
  EXPECT_EQ(QStringList(u"0.8"_s), read_properties.value(u"FMPS_RATING"_s));
  EXPECT_EQ(QStringList(u"1999"_s), read_properties.value(u"ORIGINALYEAR"_s));

  // A removed field removes the item.
  read_properties.remove(u"MY OWN FIELD"_s);
  read_properties.remove(u"REPLAYGAIN_ALBUM_GAIN"_s);
  ASSERT_TRUE(tagger_client_->WritePropertiesBlocking(r.fileName(), read_properties).success());
  items = MP4Items(r.fileName());
  EXPECT_FALSE(items.contains("----:com.apple.iTunes:MY OWN FIELD"));
  EXPECT_FALSE(items.contains("----:com.apple.iTunes:replaygain_album_gain"));
  EXPECT_TRUE(items.contains("----:com.apple.iTunes:replaygain_track_gain"));

}

namespace {

TagLib::ID3v2::TextIdentificationFrame *NewTextFrame(const char *id, const std::initializer_list<const char*> values) {

  TagLib::ID3v2::TextIdentificationFrame *frame = new TagLib::ID3v2::TextIdentificationFrame(id, TagLib::String::UTF8);
  TagLib::StringList text;
  for (const char *value : values) text.append(TagLib::String(value, TagLib::String::UTF8));
  frame->setText(text);
  return frame;

}

TagLib::ID3v2::UnsynchronizedLyricsFrame *NewLyricsFrame(const char *language, const char *text) {

  TagLib::ID3v2::UnsynchronizedLyricsFrame *frame = new TagLib::ID3v2::UnsynchronizedLyricsFrame(TagLib::String::UTF8);
  frame->setLanguage(language);
  frame->setText(text);
  return frame;

}

// The rendered frames of the MP3 file with these IDs.
QMap<QByteArray, QList<QByteArray>> MP3Frames(const QString &filename, const QList<QByteArray> &ids) {

  QMap<QByteArray, QList<QByteArray>> frames;
  TagLib::MPEG::File file(TagLibFileName(filename).data());
  if (!file.hasID3v2Tag()) return frames;
  for (const QByteArray &id : ids) {
    for (const TagLib::ID3v2::Frame *frame : file.ID3v2Tag()->frameList(id.constData())) {
      const TagLib::ByteVector data = frame->render();
      frames[id] << QByteArray(data.data(), static_cast<qsizetype>(data.size()));
    }
  }
  return frames;

}

}  // namespace

// Regression test: saving one tag replaced frames with multiple values by one value, the date by the year, and removed lyrics in other languages.
TEST_F(TaggerTest, TestMP3AudioFileSavingOneTagKeepsOtherTags) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    for (const char *id : { "TPE1", "TCON", "TCOM", "TDRC", "TPE2", "TIT1", "USLT", "SYLT", "COMM", "TXXX" }) tag->removeFrames(id);
    tag->addFrame(NewTextFrame("TPE1", { "Artist 1", "Artist 2" }));
    tag->addFrame(NewTextFrame("TCON", { "Rock", "Pop" }));
    tag->addFrame(NewTextFrame("TCOM", { "Composer 1", "Composer 2" }));
    tag->addFrame(NewTextFrame("TDRC", { "2020-05-17" }));
    tag->addFrame(NewTextFrame("TPE2", { "Album artist 1", "Album artist 2" }));
    tag->addFrame(NewTextFrame("TPE3", { "Conductor" }));
    tag->addFrame(NewLyricsFrame("eng", "Lyrics"));
    tag->addFrame(NewLyricsFrame("deu", "Liedtext"));
    TagLib::ID3v2::UserTextIdentificationFrame *own = new TagLib::ID3v2::UserTextIdentificationFrame(TagLib::String::UTF8);
    own->setDescription("MY FIELD");
    TagLib::StringList own_values;
    own_values.append("Value 1");
    own_values.append("Value 2");
    own->setText(own_values);
    tag->addFrame(own);
    ASSERT_TRUE(file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripNone, TagLib::ID3v2::v4));
  }
  const QList<QByteArray> ids = { "TPE1", "TCON", "TCOM", "TDRC", "TPE2", "TPE3", "TIT1", "USLT", "COMM", "TXXX" };
  const QMap<QByteArray, QList<QByteArray>> expected = MP3Frames(r.fileName(), ids);

  Song song = ReadSongFromFile(r.fileName());
  song.set_title(u"New title"_s);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());

  const QMap<QByteArray, QList<QByteArray>> frames = MP3Frames(r.fileName(), ids);
  for (const QByteArray &id : ids) {
    EXPECT_EQ(expected.value(id), frames.value(id)) << id.constData();
  }
  EXPECT_EQ(u"New title"_s, ReadSongFromFile(r.fileName()).title());

}

// A frame which was changed is replaced, also when it had multiple values.
TEST_F(TaggerTest, TestMP3AudioFileSavingChangedTagReplacesAllValues) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  {
    TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    for (const char *id : { "TPE1", "TCOM", "TDRC" }) tag->removeFrames(id);
    tag->addFrame(NewTextFrame("TPE1", { "Artist 1", "Artist 2" }));
    tag->addFrame(NewTextFrame("TCOM", { "Composer 1", "Composer 2" }));
    tag->addFrame(NewTextFrame("TDRC", { "2020-05-17" }));
    ASSERT_TRUE(file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripNone, TagLib::ID3v2::v4));
  }

  Song song = ReadSongFromFile(r.fileName());
  song.set_artist(u"New artist"_s);
  song.set_composer(QString());
  song.set_year(2021);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());

  TagLib::MPEG::File file(TagLibFileName(r.fileName()).data());
  TagLib::ID3v2::Tag *tag = file.ID3v2Tag();
  ASSERT_TRUE(tag);
  ASSERT_EQ(1U, tag->frameList("TPE1").size());
  EXPECT_EQ(TagLib::String("New artist"), tag->frameList("TPE1").front()->toString());
  EXPECT_TRUE(tag->frameList("TCOM").isEmpty());
  ASSERT_EQ(1U, tag->frameList("TDRC").size());
  EXPECT_EQ(TagLib::String("2021"), tag->frameList("TDRC").front()->toString());

}

namespace {

// The MP3 file with the ID3v2 tag of this version, flags and frames instead of its tags, the frames are given with their headers.
void SetRawID3v2Tag(const QString &filename, const char major_version, const char flags, const QByteArray &frames) {

  {
    TagLib::MPEG::File file(TagLibFileName(filename).data());
    ASSERT_TRUE(file.isValid());
    ASSERT_TRUE(file.strip(TagLib::MPEG::File::AllTags));
  }
  QFile file(filename);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  const QByteArray audio = file.readAll();
  file.close();

  const quint32 size = static_cast<quint32>(frames.size());
  QByteArray tag("ID3");
  tag.append(major_version).append('\0').append(flags);
  for (const int shift : { 21, 14, 7, 0 }) tag.append(static_cast<char>((size >> shift) & 0x7F));
  tag.append(frames);

  ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  ASSERT_EQ(tag.size() + audio.size(), file.write(tag + audio));

}

QByteArray RawID3v2Frame(const QByteArray &id, const QByteArray &data, const int major_version) {

  QByteArray frame(id);
  const quint32 size = static_cast<quint32>(data.size());
  if (major_version == 2) {
    for (const int shift : { 16, 8, 0 }) frame.append(static_cast<char>((size >> shift) & 0xFF));
  }
  else {
    for (const int shift : { 24, 16, 8, 0 }) frame.append(static_cast<char>((size >> shift) & 0xFF));
    frame.append(2, '\0');
  }
  return frame + data;

}

TagLib::StringList MP3FrameValues(const QString &filename, const char *id) {

  TagLib::MPEG::File file(TagLibFileName(filename).data());
  if (!file.hasID3v2Tag() || file.ID3v2Tag()->frameList(id).isEmpty()) return TagLib::StringList();
  const TagLib::ID3v2::TextIdentificationFrame *frame = dynamic_cast<TagLib::ID3v2::TextIdentificationFrame*>(file.ID3v2Tag()->frameList(id).front());
  return frame ? frame->fieldList() : TagLib::StringList();

}

}  // namespace

// Regression test: the unchanged frames of an ID3v2.2 tag, which TagLib renders with the headers of ID3v2.4, were lost when another tag was saved.
TEST_F(TaggerTest, TestMP3AudioFileWithID3v22TagSavingOneTagKeepsOtherTags) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  QByteArray frames;
  frames += RawID3v2Frame("TT2", QByteArray("\0Title", 6), 2);
  frames += RawID3v2Frame("TP1", QByteArray("\0Artist 1\0Artist 2", 18), 2);
  frames += RawID3v2Frame("TAL", QByteArray("\0Album", 6), 2);
  SetRawID3v2Tag(r.fileName(), 2, 0, frames);

  Song song = ReadSongFromFile(r.fileName());
  ASSERT_EQ(u"Album"_s, song.album());
  song.set_title(u"New title"_s);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());

  TagLib::StringList artists;
  artists.append("Artist 1");
  artists.append("Artist 2");
  EXPECT_EQ(artists, MP3FrameValues(r.fileName(), "TPE1"));
  EXPECT_EQ(TagLib::StringList("Album"), MP3FrameValues(r.fileName(), "TALB"));
  EXPECT_EQ(TagLib::StringList("New title"), MP3FrameValues(r.fileName(), "TIT2"));

}

// Regression test: the unchanged frames of an ID3v2.3 tag with unsynchronisation were decoded a second time, a byte 0xFF followed by 0x00 lost the 0x00.
TEST_F(TaggerTest, TestMP3AudioFileWithUnsynchronisedTagSavingOneTagKeepsOtherTags) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  // The values "Artist \xFF" and "B" in Latin-1, the 0x00 after 0xFF is doubled by the unsynchronisation.
  QByteArray frames;
  frames += RawID3v2Frame("TIT2", QByteArray("\0Title", 6), 3);
  frames += RawID3v2Frame("TPE1", QByteArray("\0Artist \xFF\0B", 11), 3);
  frames.replace(QByteArray("\xFF\0", 2), QByteArray("\xFF\0\0", 3));
  SetRawID3v2Tag(r.fileName(), 3, static_cast<char>(0x80), frames);

  TagLib::StringList artists;
  artists.append(TagLib::String("Artist \xFF", TagLib::String::Latin1));
  artists.append("B");
  ASSERT_EQ(artists, MP3FrameValues(r.fileName(), "TPE1"));

  Song song = ReadSongFromFile(r.fileName());
  song.set_title(u"New title"_s);
  EXPECT_TRUE(WriteSongToFile(song, r.fileName()).success());

  EXPECT_EQ(artists, MP3FrameValues(r.fileName(), "TPE1"));
  EXPECT_EQ(TagLib::StringList("New title"), MP3FrameValues(r.fileName(), "TIT2"));

}

// Regression test: when the play counts and ratings were saved to the files, the songs were read before the files were locked, so a rating saved to the file at the same time was overwritten by the rating read before.
// The song is got while the file is locked, so a rating saved while the song is got is written after it.
TEST_F(TaggerTest, TestTaggerClientWriteFileGetsSongWhileFileIsLocked) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);
  SaveTagsOptions save_tags_options;
  save_tags_options.setFlag(SaveTagsOption::Rating);

  TaggerReplyPtr newer_reply;
  const TaggerResult result = tagger_client_->WriteFileBlocking(r.fileName(), [this, &r, &newer_reply](Song &song) {
    newer_reply = tagger_client_->SaveSongRatingAsync(r.fileName(), 0.8F);
    // The newer rating is saved in the tagger thread, which waits for the file, so it's not saved before the song is written.
    QThread::msleep(200);
    song.set_rating(0.4F);
    return true;
  }, save_tags_options);
  ASSERT_TRUE(result.success());
  ASSERT_TRUE(newer_reply);
  {
    QEventLoop loop;
    QObject::connect(&*newer_reply, &TaggerReply::Finished, &loop, &QEventLoop::quit);
    loop.exec();
  }
  EXPECT_TRUE(newer_reply->result().success());
  EXPECT_EQ(0.8F, ReadSongFromFile(r.fileName()).rating());

  // The file is not written when no song is got.
  QFile file(r.fileName());
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  const QByteArray data = file.readAll();
  file.close();
  EXPECT_TRUE(tagger_client_->WriteFileBlocking(r.fileName(), [](Song &song) {
    song.set_rating(0.2F);
    return false;
  }, save_tags_options).success());
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(data, file.readAll());

}

// A write queued just before exiting is written before the tagger exits, the reply is finished.
TEST_F(TaggerTest, TestTaggerClientWriteQueuedBeforeExitIsWritten) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  Song song;
  song.set_title(u"Written before exit"_s);
  const TaggerReplyPtr reply = tagger_client_->WriteFileAsync(r.fileName(), song);
  ASSERT_TRUE(ExitTaggerClient());

  EXPECT_TRUE(reply->finished());
  EXPECT_TRUE(reply->success());
  Song song_read;
  ASSERT_TRUE(tagger_client_->ReadFileBlocking(r.fileName(), song_read).success());
  EXPECT_EQ(u"Written before exit"_s, song_read.title());

}

// After exiting, a write is processed directly, since the tagger thread no longer processes the requests.
TEST_F(TaggerTest, TestTaggerClientWriteAfterExitIsProcessedDirectly) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  ASSERT_TRUE(ExitTaggerClient());

  Song song;
  song.set_title(u"Written after exit"_s);
  const TaggerReplyPtr reply = tagger_client_->WriteFileAsync(r.fileName(), song);
  EXPECT_TRUE(reply->finished());
  EXPECT_TRUE(reply->success());
  Song song_read;
  ASSERT_TRUE(tagger_client_->ReadFileBlocking(r.fileName(), song_read).success());
  EXPECT_EQ(u"Written after exit"_s, song_read.title());

}

// After exiting, a read is not processed, and the reply is not finished.
TEST_F(TaggerTest, TestTaggerClientReadAfterExitIsDropped) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  ASSERT_TRUE(ExitTaggerClient());

  const TaggerReadFileReplyPtr reply = tagger_client_->ReadFileAsync(r.fileName());
  QSignalSpy spy_finished(&*reply, &TaggerReply::Finished);
  EXPECT_FALSE(spy_finished.wait(200));
  EXPECT_FALSE(reply->finished());

}

// After aborting the reads, reads are dropped, but writes are still processed, in order.
TEST_F(TaggerTest, TestTaggerClientAbortReadsKeepsWrites) {

  TemporaryResource r(u":/audio/strawberry.mp3"_s);

  tagger_client_->AbortReads();

  const TaggerReadFileReplyPtr read_reply = tagger_client_->ReadFileAsync(r.fileName());
  Song song;
  song.set_title(u"Written after abort"_s);
  const TaggerReplyPtr write_reply = tagger_client_->WriteFileAsync(r.fileName(), song);

  // The requests are processed in order, so when the write is finished, the read was dropped.
  QSignalSpy spy_write_finished(&*write_reply, &TaggerReply::Finished);
  ASSERT_TRUE(write_reply->finished() || spy_write_finished.wait(5000));
  EXPECT_TRUE(write_reply->success());
  QCoreApplication::processEvents();
  EXPECT_FALSE(read_reply->finished());

  Song song_read;
  ASSERT_TRUE(tagger_client_->ReadFileBlocking(r.fileName(), song_read).success());
  EXPECT_EQ(u"Written after abort"_s, song_read.title());

}

// Regression test: when TagLib could not read a file, the GME reader was used for every file, which only reads SPC and VGM files, so the error from TagLib, like that the file could not be opened, was replaced by unsupported.
TEST_F(TaggerTest, TestTaggerClientKeepsTagLibErrorForOtherFiles) {

  TemporaryResource r(u":/audio/strawberry.flac"_s);

  ASSERT_TRUE(QFile::setPermissions(r.fileName(), QFileDevice::WriteOwner));
  const auto restore_permissions = qScopeGuard([&r]() { QFile::setPermissions(r.fileName(), QFileDevice::ReadOwner | QFileDevice::WriteOwner); });
  if (QFileInfo(r.fileName()).isReadable()) {
    GTEST_SKIP() << "The file is still readable, like when running as root.";
  }

  Song song;
  const TaggerResult result = tagger_client_->ReadFileBlocking(r.fileName(), song);
  EXPECT_EQ(TaggerResult::ErrorCode::FileOpenError, result.error_code);

}

#ifdef Q_OS_UNIX
// Regression test: TagLib doesn't check the writes, so saving returned success when writing the file failed, like when the disk is full, and on GVFS mounts, the damaged temporary copy then replaced the original.
// The file size limit of the process makes writes which grow the file fail, like a full disk.
TEST_F(TaggerTest, TestFailedWriteIsReported) {

  // A large cover which doesn't fit in the padding of the tag, so the file grows.
  // The pixels are noise, which can't be compressed.
  QImage image(256, 256, QImage::Format_RGB32);
  quint32 noise = 1;
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      noise = noise * 1664525U + 1013904223U;
      image.setPixel(x, y, noise >> 8);
    }
  }
  QByteArray cover_data;
  {
    QBuffer buffer(&cover_data);
    ASSERT_TRUE(buffer.open(QIODevice::WriteOnly));
    ASSERT_TRUE(image.save(&buffer, "PNG"));
  }
  ASSERT_GT(cover_data.size(), 100000);

  QTemporaryDir temp_dir;
  ASSERT_TRUE(temp_dir.isValid());
  // Keeps GIO from starting the GVFS daemon, which isn't needed without a mount.
  qputenv("GIO_USE_VFS", "local");

  // A path with a gvfs directory is handled as a file on a GVFS mount, which is edited as a temporary copy.
  ASSERT_TRUE(QDir(temp_dir.path()).mkdir(u"gvfs"_s));

  for (const QString &filename : QStringList({ temp_dir.filePath(u"strawberry.mp3"_s), temp_dir.filePath(u"gvfs/strawberry.mp3"_s) })) {
    SCOPED_TRACE(filename.toStdString());
    ASSERT_TRUE(QFile::copy(u":/audio/strawberry.mp3"_s, filename));
    ASSERT_TRUE(QFile::setPermissions(filename, QFileDevice::ReadOwner | QFileDevice::WriteOwner));

    const auto file_data = [&filename]() {
      QFile file(filename);
      return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    const QByteArray original_data = file_data();
    ASSERT_FALSE(original_data.isEmpty());

    TaggerResult result;
    {
      struct rlimit original_limit {};
      ASSERT_EQ(0, getrlimit(RLIMIT_FSIZE, &original_limit));
      const auto original_handler = std::signal(SIGXFSZ, SIG_IGN);
      const auto restore = qScopeGuard([&original_limit, original_handler]() {
        setrlimit(RLIMIT_FSIZE, &original_limit);
        std::signal(SIGXFSZ, original_handler);
      });
      struct rlimit limit = original_limit;
      limit.rlim_cur = static_cast<rlim_t>(original_data.size());
      ASSERT_EQ(0, setrlimit(RLIMIT_FSIZE, &limit));
      result = WriteCoverToFile(filename, SaveTagCoverData(cover_data, u"image/png"_s));
    }

    EXPECT_FALSE(result.success());
    EXPECT_EQ(TaggerResult::ErrorCode::FileSaveError, result.error_code);
    // On GVFS mounts the temporary copy is not copied back, so the original is not changed.
    if (filename.contains(u"/gvfs/"_s)) {
      EXPECT_EQ(original_data, file_data());
    }

    // Without the limit the cover is saved.
    ASSERT_TRUE(WriteCoverToFile(filename, SaveTagCoverData(cover_data, u"image/png"_s)).success());
    EXPECT_FALSE(ReadCoverFromFile(filename).isNull());
  }

}
#endif

#ifdef Q_OS_UNIX
// Regression test: files on GVFS mounts are edited as a temporary copy which is renamed over the original, which only needs write permission on the directory, so a read-only file was changed, while writing it directly fails.
TEST_F(TaggerTest, TestGVFSReadOnlyFileIsNotWritten) {

  QTemporaryDir temp_dir;
  ASSERT_TRUE(temp_dir.isValid());
  // Keeps GIO from starting the GVFS daemon, which isn't needed without a mount.
  qputenv("GIO_USE_VFS", "local");

  // A path with a gvfs directory is handled as a file on a GVFS mount.
  ASSERT_TRUE(QDir(temp_dir.path()).mkdir(u"gvfs"_s));
  const QString filename = temp_dir.filePath(u"gvfs/strawberry.mp3"_s);
  ASSERT_TRUE(QFile::copy(u":/audio/strawberry.mp3"_s, filename));
  ASSERT_TRUE(QFile::setPermissions(filename, QFileDevice::ReadOwner | QFileDevice::WriteOwner));

  const auto file_data = [&filename]() {
    QFile file(filename);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
  };

  // A writable file is written.
  Song song;
  song.set_title(u"Written on GVFS"_s);
  ASSERT_TRUE(WriteSongToFile(song, filename).success());
  EXPECT_EQ(u"Written on GVFS"_s, ReadSongFromFile(filename).title());

  // A read-only file is not written.
  ASSERT_TRUE(QFile::setPermissions(filename, QFileDevice::ReadOwner));
  const auto restore_permissions = qScopeGuard([&filename]() { QFile::setPermissions(filename, QFileDevice::ReadOwner | QFileDevice::WriteOwner); });
  if (QFileInfo(filename).isWritable()) {
    GTEST_SKIP() << "The file is still writable, like when running as root.";
  }
  const QByteArray data = file_data();
  ASSERT_FALSE(data.isEmpty());
  song.set_title(u"Not written"_s);
  EXPECT_FALSE(WriteSongToFile(song, filename).success());
  EXPECT_EQ(data, file_data());
  EXPECT_EQ(QFileDevice::ReadOwner, QFile::permissions(filename) & (QFileDevice::ReadOwner | QFileDevice::WriteOwner));

}
#endif

}  // namespace
