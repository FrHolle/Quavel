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

#include <memory>

#include <QByteArray>
#include <QString>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QPushButton>
#include <QComboBox>
#include <QTreeWidget>
#include <QLineEdit>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QCheckBox>
#include <QFocusEvent>
#include <QLabel>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QMap>
#include <QUrl>
#include <algorithm>
#include <cstring>
#include <functional>

#include "includes/scoped_ptr.h"
#include "core/settings.h"
#include "credentialsmanager/credentialsmanager.h"
#include "credentialsmanager/credentialsbackendinterface.h"

#include "tagtable/tagsourcesearch.h"
#include "tagtable/tagsourcedialog.h"
#include "tagtable/tagtablemodel.h"

using namespace Qt::Literals::StringLiterals;

// clazy:excludeall=returning-void-expression

namespace {

// Shortened replies in the format of the MusicBrainz web service.
const QByteArray kMusicBrainzSearch = R"json({"created":"2026-12-04T06:58:25.965Z","count":30,"offset":0,"releases":[
  {"id":"c6102664-c9e6-438e-aff7-936a1f82d16e","score":100,"title":"Moon Safari","status":"Official",
   "artist-credit":[{"name":"Air","artist":{"id":"cb67438a-7f50-4f2b-a6f1-2bb2729fd538","name":"Air"}}],
   "date":"1998-01-19","country":"GB","track-count":10,
   "label-info":[{"label":{"id":"43367ec8-5213-4d87-b8b6-758412a81cc2","name":"Source"}}],
   "media":[{"format":"CD","disc-count":16,"track-count":10}]},
  {"id":"00000000-0000-4000-8000-000000000002","title":"Moon Safari","artist-credit":[{"name":"Air","joinphrase":" & "},{"name":"Guest"}],
   "date":"","track-count":20,"media":[{"format":"CD"},{"format":"CD"}]}
]})json";

const QByteArray kMusicBrainzRelease = R"json({"id":"c6102664-c9e6-438e-aff7-936a1f82d16e","title":"Moon Safari","date":"1998-01-19",
  "artist-credit":[{"name":"Air","joinphrase":""}],
  "cover-art-archive":{"artwork":true,"front":true,"back":true,"count":17,"darkened":false},
  "genres":[],
  "release-group":{"genres":[{"name":"ambient","count":1},{"name":"downtempo","count":19}]},
  "media":[{"position":1,"format":"CD","tracks":[
    {"position":1,"number":"1","title":"La Femme d’argent","length":431293,"artist-credit":[{"name":"Air"}]},
    {"position":2,"number":"2","title":"Sexy Boy","length":298000,"artist-credit":[{"name":"Air"}]}
  ]}]})json";

const QByteArray kDiscogsSearch = R"json({"pagination":{"page":1,"pages":1,"per_page":25,"items":1},"results":[
  {"id":2004,"type":"release","title":"Air (2) - Moon Safari","year":"1998","country":"France",
   "format":["CD","Album"],"label":["Source","Virgin"],"genre":["Electronic"],"style":["Downtempo"],
   "cover_image":"https://i.discogs.com/cover.jpg"}
]})json";

const QByteArray kDiscogsRelease = R"json({"id":2004,"title":"Moon Safari","year":1998,
  "artists":[{"name":"Air (2)","anv":"","join":""}],
  "genres":["Electronic"],"labels":[{"name":"Source","catno":"7243 8 44978 2 0"}],
  "images":[{"type":"secondary","uri":"https://i.discogs.com/back.jpg"},{"type":"primary","uri":"https://i.discogs.com/front.jpg"}],
  "tracklist":[
    {"position":"","type_":"heading","title":"CD 1","duration":""},
    {"position":"1-1","type_":"track","title":"La Femme D'Argent","duration":"7:11"},
    {"position":"1-2","type_":"track","title":"Sexy Boy","duration":"4:58","artists":[{"name":"Air (2)","anv":"","join":"Feat."},{"name":"Guest","anv":"","join":""}]},
    {"position":"2-1","type_":"track","title":"Bonus","duration":"1:02:03"}
  ]})json";

}  // namespace

TEST(TagSourceSearchTest, ParseMusicBrainzSearch) {

  QString error;
  const TagSourceSearch::ReleaseList releases = TagSourceSearch::ParseMusicBrainzSearch(kMusicBrainzSearch, &error);
  ASSERT_EQ(releases.count(), 2);
  const TagSourceSearch::Release &release = releases.first();
  EXPECT_EQ(release.id, u"c6102664-c9e6-438e-aff7-936a1f82d16e"_s);
  EXPECT_EQ(release.title, u"Moon Safari"_s);
  EXPECT_EQ(release.artist, u"Air"_s);
  EXPECT_EQ(release.year, 1998);
  EXPECT_EQ(release.country, u"GB"_s);
  EXPECT_EQ(release.format, u"CD"_s);
  EXPECT_EQ(release.label, u"Source"_s);
  EXPECT_EQ(release.track_count, 10);
  EXPECT_EQ(release.cover_url.toString(), u"https://coverartarchive.org/release/c6102664-c9e6-438e-aff7-936a1f82d16e/front-500"_s);
  EXPECT_EQ(releases.at(1).artist, u"Air & Guest"_s);
  EXPECT_EQ(releases.at(1).year, -1);
  EXPECT_EQ(releases.at(1).disc_count, 2);

}

TEST(TagSourceSearchTest, ParseMusicBrainzRelease) {

  TagSourceSearch::Release release;
  release.source = TagSourceSearch::Source::MusicBrainz;
  release.cover_url = QUrl(u"https://coverartarchive.org/release/x/front-500"_s);
  QString error;
  ASSERT_TRUE(TagSourceSearch::ParseMusicBrainzRelease(kMusicBrainzRelease, &release, &error));
  EXPECT_EQ(release.title, u"Moon Safari"_s);
  EXPECT_EQ(release.year, 1998);
  EXPECT_EQ(release.genre, u"Downtempo"_s);
  EXPECT_EQ(release.disc_count, 1);
  ASSERT_EQ(release.tracks.count(), 2);
  EXPECT_EQ(release.tracks.at(0).title, u"La Femme d’argent"_s);
  EXPECT_EQ(release.tracks.at(0).track, 1);
  EXPECT_EQ(release.tracks.at(0).disc, 1);
  EXPECT_EQ(release.tracks.at(0).length_msec, 431293);
  EXPECT_EQ(release.tracks.at(1).artist, u"Air"_s);
  EXPECT_TRUE(release.cover_url.isValid());

}

TEST(TagSourceSearchTest, ParseInvalidJson) {

  QString error;
  EXPECT_TRUE(TagSourceSearch::ParseMusicBrainzSearch("not json", &error).isEmpty());
  EXPECT_FALSE(error.isEmpty());
  TagSourceSearch::Release release;
  EXPECT_FALSE(TagSourceSearch::ParseDiscogsRelease("{}", &release, &error));

}

TEST(TagSourceSearchTest, ParseDiscogsSearch) {

  const TagSourceSearch::ReleaseList releases = TagSourceSearch::ParseDiscogsSearch(kDiscogsSearch);
  ASSERT_EQ(releases.count(), 1);
  const TagSourceSearch::Release &release = releases.first();
  EXPECT_EQ(release.source, TagSourceSearch::Source::Discogs);
  EXPECT_EQ(release.id, u"2004"_s);
  EXPECT_EQ(release.artist, u"Air"_s);
  EXPECT_EQ(release.title, u"Moon Safari"_s);
  EXPECT_EQ(release.year, 1998);
  EXPECT_EQ(release.format, u"CD, Album"_s);
  EXPECT_EQ(release.label, u"Source"_s);
  EXPECT_EQ(release.genre, u"Electronic"_s);

}

TEST(TagSourceSearchTest, ParseDiscogsRelease) {

  TagSourceSearch::Release release;
  release.source = TagSourceSearch::Source::Discogs;
  ASSERT_TRUE(TagSourceSearch::ParseDiscogsRelease(kDiscogsRelease, &release));
  EXPECT_EQ(release.artist, u"Air"_s);
  EXPECT_EQ(release.cover_url.toString(), u"https://i.discogs.com/front.jpg"_s);
  EXPECT_EQ(release.disc_count, 2);
  ASSERT_EQ(release.tracks.count(), 3);
  EXPECT_EQ(release.tracks.at(0).disc, 1);
  EXPECT_EQ(release.tracks.at(0).track, 1);
  EXPECT_EQ(release.tracks.at(0).length_msec, 431000);
  EXPECT_EQ(release.tracks.at(1).artist, u"Air Feat. Guest"_s);
  EXPECT_EQ(release.tracks.at(2).disc, 2);
  EXPECT_EQ(release.tracks.at(2).track, 1);
  EXPECT_EQ(release.tracks.at(2).length_msec, 3723000);

}

// The movements of a work are the tracks, they are below an index track without position. An index track with a position is one track.
TEST(TagSourceSearchTest, ParseDiscogsSubTracks) {

  TagSourceSearch::Release release;
  release.source = TagSourceSearch::Source::Discogs;
  ASSERT_TRUE(TagSourceSearch::ParseDiscogsRelease(R"({"title":"Works","artists":[{"name":"Orchestra"}],"tracklist":[
    {"position":"","type_":"heading","title":"Disc"},
    {"position":"","type_":"index","title":"Symphony","sub_tracks":[{"position":"1","type_":"track","title":"Allegro","duration":"5:00"},{"position":"2","type_":"track","title":"Adagio","duration":"6:00"}]},
    {"position":"3","type_":"index","title":"Medley","duration":"4:00","sub_tracks":[{"position":"3a","type_":"track","title":"Part A"},{"position":"3b","type_":"track","title":"Part B"}]},
    {"position":"4","type_":"track","title":"Encore","duration":"2:00"}]})", &release));
  ASSERT_EQ(release.tracks.count(), 4);
  const QStringList titles = {u"Allegro"_s, u"Adagio"_s, u"Medley"_s, u"Encore"_s};
  for (int i = 0; i < 4; ++i) {
    EXPECT_EQ(release.tracks.at(i).title, titles.at(i));
    EXPECT_EQ(release.tracks.at(i).track, i + 1);
  }

}

TEST(TagSourceSearchTest, CleanDiscogsArtistAndDuration) {

  EXPECT_EQ(TagSourceSearch::CleanDiscogsArtist(u"Air (2)"_s), u"Air"_s);
  EXPECT_EQ(TagSourceSearch::CleanDiscogsArtist(u"Mike + The Mechanics"_s), u"Mike + The Mechanics"_s);
  EXPECT_EQ(TagSourceSearch::ParseDuration(u"3:45"_s), 225000);
  EXPECT_EQ(TagSourceSearch::ParseDuration(u""_s), 0);
  EXPECT_EQ(TagSourceSearch::ParseDuration(u"x:10"_s), 0);

}

TEST(TagSourceSearchTest, ChangesForRelease) {

  TagTableModel model;
  SongList songs;
  for (int i = 0; i < 3; ++i) {
    Song song;
    song.set_url(QUrl::fromLocalFile(u"/music/%1.mp3"_s.arg(i)));
    song.set_track(3 - i);
    song.set_length_nanosec((i == 0 ? 298 : i == 1 ? 431 : 100) * 1000000000LL);
    song.set_valid(true);
    songs << song;
  }
  model.SetSongs(songs);

  // The files have unique track numbers, they are sorted by them.
  const QList<int> rows = {0, 1, 2};
  EXPECT_EQ(TagSourceDialog::DefaultOrder(&model, rows), QList<int>({2, 1, 0}));

  TagSourceSearch::Release release;
  ASSERT_TRUE(TagSourceSearch::ParseMusicBrainzRelease(kMusicBrainzRelease, &release));

  // By length, file 1 (431 s) is the first track, file 0 (298 s) the second, file 2 has no track.
  const TagSourceDialog::Assignment by_length = TagSourceDialog::AssignByDuration(&model, rows, release, 0);
  EXPECT_EQ(by_length.track_rows, QList<int>({1, 0}));
  EXPECT_EQ(by_length.unassigned, QList<int>({2}));
  EXPECT_EQ(by_length.assigned_count(), 2);

  const QList<TagTableModel::Change> changes = TagSourceDialog::ChangesForRelease(release, by_length.track_rows, QStringList() << u"title"_s << u"track"_s << u"disc"_s << u"year"_s);
  // Title, track and year for two files, no disc for a release with one disc.
  ASSERT_EQ(changes.count(), 6);
  EXPECT_EQ(changes.at(0).row, 1);
  EXPECT_EQ(changes.at(0).field, u"title"_s);
  EXPECT_EQ(changes.at(0).value, u"La Femme d’argent"_s);
  EXPECT_EQ(changes.at(1).value, u"1"_s);
  EXPECT_EQ(changes.at(2).value, u"1998"_s);
  EXPECT_EQ(changes.at(3).row, 0);
  EXPECT_EQ(changes.at(3).value, u"Sexy Boy"_s);

}

namespace {

// A release with two discs of four tracks, the tracks of disc 2 are 2:00, 3:00, 4:00 and 5:00 long.
TagSourceSearch::Release TwoDiscRelease() {

  TagSourceSearch::Release release;
  release.title = u"Future Sounds"_s;
  release.disc_count = 2;
  for (int disc = 1; disc <= 2; ++disc) {
    for (int track = 1; track <= 4; ++track) {
      TagSourceSearch::Track t;
      t.disc = disc;
      t.track = track;
      t.title = u"Title %1-%2"_s.arg(disc).arg(track);
      t.length_msec = (disc == 1 ? 60 : 60 + track * 60) * 1000LL;
      release.tracks << t;
    }
  }
  return release;

}

// The four files of disc 2, in the order 3, 1, 4, 2, with or without disc tag.
void SetDisc2Files(TagTableModel *model, const bool disc_tag) {

  SongList songs;
  for (const int track : {3, 1, 4, 2}) {
    Song song;
    song.set_url(QUrl::fromLocalFile(u"/music/Future Sounds/Artist - Future Sounds CD 2 - %1 - Title.mp3"_s.arg(track, 2, 10, QLatin1Char('0'))));
    song.set_track(track);
    if (disc_tag) song.set_disc(2);
    song.set_length_nanosec((60 + track * 60) * 1000000000LL);
    song.set_valid(true);
    songs << song;
  }
  model->SetSongs(songs);

}

}  // namespace

TEST(TagSourceSearchTest, DiscFromPath) {

  EXPECT_EQ(TagSourceDialog::DiscFromPath(u"/music/Future Trance Vol. 59 CD 2 - 16 - Title.mp3"_s), 2);
  EXPECT_EQ(TagSourceDialog::DiscFromPath(u"/music/Album CD2/01 - Title.mp3"_s), 2);
  EXPECT_EQ(TagSourceDialog::DiscFromPath(u"/music/Album/Disc 3/01 - Title.mp3"_s), 3);
  EXPECT_EQ(TagSourceDialog::DiscFromPath(u"/music/Album/cd-02/01.flac"_s), 2);
  EXPECT_EQ(TagSourceDialog::DiscFromPath(u"/music/Disco 2000/01 - Title.mp3"_s), 0);
  EXPECT_EQ(TagSourceDialog::DiscFromPath(u"/music/Album/01 - Title.mp3"_s), 0);

}

TEST(TagSourceSearchTest, TwoDiscsOnlySecondDiscWithDiscTag) {

  TagTableModel model;
  SetDisc2Files(&model, true);
  const QList<int> rows = {0, 1, 2, 3};
  const TagSourceSearch::Release release = TwoDiscRelease();

  EXPECT_EQ(TagSourceDialog::TrackIndices(release, 2), QList<int>({4, 5, 6, 7}));
  EXPECT_EQ(TagSourceDialog::TrackIndices(release, 0).count(), 8);
  EXPECT_EQ(TagSourceDialog::DetectDisc(&model, rows, release), 2);

  // With all discs, the disc tags put the files on disc 2: track 2-1 is file 1, 2-2 file 3, 2-3 file 0, 2-4 file 2.
  const TagSourceDialog::Assignment all = TagSourceDialog::AssignByTrackNumber(&model, rows, release, 0);
  EXPECT_EQ(all.track_rows, QList<int>({-1, -1, -1, -1, 1, 3, 0, 2}));
  EXPECT_TRUE(all.unassigned.isEmpty());

  const TagSourceDialog::Assignment disc2 = TagSourceDialog::AssignByTrackNumber(&model, rows, release, 2);
  EXPECT_EQ(disc2.track_rows, all.track_rows);

  // Only the tracks of disc 2 get tags, with disc number 2.
  const QList<TagTableModel::Change> changes = TagSourceDialog::ChangesForRelease(release, disc2.track_rows, QStringList() << u"title"_s << u"disc"_s);
  ASSERT_EQ(changes.count(), 8);
  EXPECT_EQ(changes.at(0).row, 1);
  EXPECT_EQ(changes.at(0).value, u"Title 2-1"_s);
  EXPECT_EQ(changes.at(1).field, u"disc"_s);
  EXPECT_EQ(changes.at(1).value, u"2"_s);

}

TEST(TagSourceSearchTest, TwoDiscsOnlySecondDiscWithoutDiscTag) {

  TagTableModel model;
  SetDisc2Files(&model, false);
  const QList<int> rows = {0, 1, 2, 3};
  const TagSourceSearch::Release release = TwoDiscRelease();

  // Without disc tags the disc is taken from "CD 2" in the file names.
  EXPECT_EQ(TagSourceDialog::DetectDisc(&model, rows, release), 2);

  // With all discs, files without disc tag are on disc 1.
  const TagSourceDialog::Assignment all = TagSourceDialog::AssignByTrackNumber(&model, rows, release, 0);
  EXPECT_EQ(all.track_rows, QList<int>({1, 3, 0, 2, -1, -1, -1, -1}));

  // With disc 2, the files get the tracks of disc 2.
  const TagSourceDialog::Assignment by_track = TagSourceDialog::AssignByTrackNumber(&model, rows, release, 2);
  EXPECT_EQ(by_track.track_rows, QList<int>({-1, -1, -1, -1, 1, 3, 0, 2}));
  EXPECT_EQ(by_track.assigned_count(), 4);

  // In order of the file names, which have the track numbers.
  const TagSourceDialog::Assignment in_order = TagSourceDialog::AssignInOrder(&model, rows, release, 2);
  EXPECT_EQ(in_order.track_rows, by_track.track_rows);

  // By length, globally: the lengths of the files match the tracks of disc 2 exactly.
  const TagSourceDialog::Assignment by_length = TagSourceDialog::AssignByDuration(&model, rows, release, 2);
  EXPECT_EQ(by_length.track_rows, by_track.track_rows);

  // By length over all discs, the tracks of disc 1 (1:00) are worse than those of disc 2.
  const TagSourceDialog::Assignment by_length_all = TagSourceDialog::AssignByDuration(&model, rows, release, 0);
  EXPECT_EQ(by_length_all.track_rows, by_track.track_rows);

}

TEST(TagSourceSearchTest, DetectDiscUnclear) {

  TagTableModel model;
  SongList songs;
  for (int i = 0; i < 6; ++i) {
    Song song;
    song.set_url(QUrl::fromLocalFile(u"/music/Album/%1.mp3"_s.arg(i)));
    song.set_track(i + 1);
    song.set_disc(1);
    song.set_valid(true);
    songs << song;
  }
  model.SetSongs(songs);
  const TagSourceSearch::Release release = TwoDiscRelease();

  // Disc 1 has only four tracks for six files.
  EXPECT_EQ(TagSourceDialog::DetectDisc(&model, {0, 1, 2, 3, 4, 5}, release), 0);
  // Four files with disc tag 1 fit on disc 1.
  EXPECT_EQ(TagSourceDialog::DetectDisc(&model, {0, 1, 2, 3}, release), 1);

  // Files without a matching track get the free tracks of the disc in order, the rest gets no track.
  const TagSourceDialog::Assignment assignment = TagSourceDialog::AssignByTrackNumber(&model, {0, 1, 2, 3, 4, 5}, release, 2);
  EXPECT_EQ(assignment.track_rows, QList<int>({-1, -1, -1, -1, 0, 1, 2, 3}));
  EXPECT_EQ(assignment.unassigned, QList<int>({4, 5}));

}

TEST(TagSourceSearchTest, DialogAssignsSecondDisc) {

  TagTableModel model;
  SetDisc2Files(&model, false);
  QNetworkAccessManager network;
  TagSourceDialog dialog(&network, nullptr, &model, {0, 1, 2, 3});

  TagSourceSearch::Release release = TwoDiscRelease();
  ASSERT_TRUE(QMetaObject::invokeMethod(&dialog, "ReleaseLoaded", Qt::DirectConnection, Q_ARG(TagSourceSearch::Release, release), Q_ARG(QString, QString())));

  // Disc 2 is chosen from the file names, only its four tracks are shown, the files are matched by length as default.
  QComboBox *combobox_disc = nullptr;
  for (QComboBox *combobox : dialog.findChildren<QComboBox*>()) {
    if (combobox->findData(2) >= 0) combobox_disc = combobox;
  }
  ASSERT_NE(combobox_disc, nullptr);
  EXPECT_EQ(combobox_disc->currentData().toInt(), 2);
  QTreeWidget *tree = nullptr;
  for (QTreeWidget *t : dialog.findChildren<QTreeWidget*>()) {
    if (t->dragEnabled()) tree = t;
  }
  ASSERT_NE(tree, nullptr);
  ASSERT_EQ(tree->topLevelItemCount(), 4);
  EXPECT_EQ(tree->topLevelItem(0)->text(1), u"2-1"_s);

  QList<TagTableModel::Change> changes = dialog.Changes();
  const auto title_of = [&changes](const int row) {
    for (const TagTableModel::Change &change : std::as_const(changes)) {
      if (change.row == row && change.field == u"title"_s) return change.value;
    }
    return QString();
  };
  EXPECT_EQ(title_of(1), u"Title 2-1"_s);
  EXPECT_EQ(title_of(0), u"Title 2-3"_s);

  // Moving the last file down is not possible, moving the first file down swaps it with the second.
  tree->setCurrentItem(tree->topLevelItem(0));
  ASSERT_TRUE(QMetaObject::invokeMethod(&dialog, "MoveDown", Qt::DirectConnection));
  changes = dialog.Changes();
  EXPECT_EQ(title_of(1), u"Title 2-2"_s);
  EXPECT_EQ(title_of(3), u"Title 2-1"_s);

  // With all discs, a file can be moved into an empty track.
  ASSERT_TRUE(QMetaObject::invokeMethod(&dialog, "MatchByTrackNumber", Qt::DirectConnection));
  combobox_disc->setCurrentIndex(combobox_disc->findData(0));
  ASSERT_EQ(tree->topLevelItemCount(), 8);
  // Without disc tags the files get the tracks of disc 1 by track number.
  changes = dialog.Changes();
  EXPECT_EQ(title_of(1), u"Title 1-1"_s);
  tree->setCurrentItem(tree->topLevelItem(3));
  ASSERT_TRUE(QMetaObject::invokeMethod(&dialog, "MoveDown", Qt::DirectConnection));
  changes = dialog.Changes();
  EXPECT_EQ(title_of(2), u"Title 2-1"_s);
  EXPECT_TRUE(dialog.Changes().count() > 0);

  // Matching by length puts all files on disc 2.
  ASSERT_TRUE(QMetaObject::invokeMethod(&dialog, "MatchByDuration", Qt::DirectConnection));
  changes = dialog.Changes();
  EXPECT_EQ(title_of(1), u"Title 2-1"_s);
  EXPECT_EQ(title_of(2), u"Title 2-4"_s);

}

TEST(TagSourceSearchTest, DialogMatchesByLengthAsDefault) {

  // The files of disc 2, their track numbers are wrong, their lengths are right.
  TagTableModel model;
  SongList songs;
  for (const int track : {3, 1, 4, 2}) {
    Song song;
    song.set_url(QUrl::fromLocalFile(u"/music/%1.mp3"_s.arg(track)));
    song.set_track(5 - track);
    song.set_disc(2);
    song.set_length_nanosec((60 + track * 60) * 1000000000LL);
    song.set_valid(true);
    songs << song;
  }
  model.SetSongs(songs);
  const QList<int> rows = {0, 1, 2, 3};
  const TagSourceSearch::Release release = TwoDiscRelease();
  EXPECT_TRUE(TagSourceDialog::LengthsKnown(&model, rows, release, 2));
  // Disc 1 has a track for each file too, but all tracks of all discs need a length.
  TagSourceSearch::Release release_partly = release;
  release_partly.tracks[0].length_msec = 0;
  EXPECT_TRUE(TagSourceDialog::LengthsKnown(&model, rows, release_partly, 2));
  EXPECT_FALSE(TagSourceDialog::LengthsKnown(&model, rows, release_partly, 0));
  EXPECT_FALSE(TagSourceDialog::LengthsKnown(&model, {}, release, 2));

  QNetworkAccessManager network;
  TagSourceDialog dialog(&network, nullptr, &model, rows);
  ASSERT_TRUE(QMetaObject::invokeMethod(&dialog, "ReleaseLoaded", Qt::DirectConnection, Q_ARG(TagSourceSearch::Release, release), Q_ARG(QString, QString())));
  const QList<TagTableModel::Change> changes = dialog.Changes();
  const auto title_of = [&changes](const int row) {
    for (const TagTableModel::Change &change : changes) {
      if (change.row == row && change.field == u"title"_s) return change.value;
    }
    return QString();
  };
  // Each file gets the track with its length, not the one with its wrong track number.
  EXPECT_EQ(title_of(0), u"Title 2-3"_s);
  EXPECT_EQ(title_of(1), u"Title 2-1"_s);
  EXPECT_EQ(title_of(2), u"Title 2-4"_s);
  EXPECT_EQ(title_of(3), u"Title 2-2"_s);
  bool status_found = false;
  for (QLabel *label : dialog.findChildren<QLabel*>()) {
    if (label->text().contains(u"Matched by length:"_s)) status_found = true;
  }
  EXPECT_TRUE(status_found);

  // Without the lengths of the tracks, the files are matched by track number.
  TagSourceSearch::Release release_no_lengths = release;
  for (TagSourceSearch::Track &track : release_no_lengths.tracks) track.length_msec = 0;
  TagSourceDialog dialog2(&network, nullptr, &model, rows);
  ASSERT_TRUE(QMetaObject::invokeMethod(&dialog2, "ReleaseLoaded", Qt::DirectConnection, Q_ARG(TagSourceSearch::Release, release_no_lengths), Q_ARG(QString, QString())));
  bool track_number_found = false;
  for (QLabel *label : dialog2.findChildren<QLabel*>()) {
    if (label->text().contains(u"Matched by track number:"_s)) track_number_found = true;
  }
  EXPECT_TRUE(track_number_found);

}

TEST(TagSourceSearchTest, ParseMusicBrainzRecordingSearch) {

  // Two recordings, the second release is found by both and is listed once.
  const QByteArray data = R"json({"recordings":[
    {"id":"r1","title":"The Wrong Door","artist-credit":[{"name":"C. S. Lewis"}],"releases":[
      {"id":"a1","title":"The Magician's Nephew","date":"2005-03-01","country":"US","track-count":20,
       "media":[{"position":2,"format":"CD","track":[{"id":"t1","number":"3","title":"The Wrong Door","length":302000}],"track-count":10,"track-offset":2}]},
      {"id":"a2","title":"The Chronicles","artist-credit":[{"name":"Various"}],"track-count":7,
       "media":[{"position":1,"format":"Cassette","track":[{"id":"t2","number":"A3","title":"The Wrong Door"}]}]}
    ]},
    {"id":"r2","title":"The Wrong Door (Live)","artist-credit":[{"name":"C. S. Lewis"}],"releases":[{"id":"a2","title":"The Chronicles"}]}
  ]})json";

  QString error;
  const TagSourceSearch::ReleaseList releases = TagSourceSearch::ParseMusicBrainzRecordingSearch(data, &error);
  ASSERT_EQ(releases.count(), 2);
  EXPECT_EQ(releases.at(0).id, u"a1"_s);
  EXPECT_EQ(releases.at(0).artist, u"C. S. Lewis"_s);
  EXPECT_EQ(releases.at(0).year, 2005);
  EXPECT_EQ(releases.at(0).format, u"CD"_s);
  EXPECT_EQ(releases.at(0).track_count, 20);
  EXPECT_EQ(releases.at(0).found_track, u"2-3 The Wrong Door"_s);
  EXPECT_EQ(releases.at(1).artist, u"Various"_s);
  EXPECT_EQ(releases.at(1).found_track, u"A3 The Wrong Door"_s);
  EXPECT_TRUE(releases.at(1).cover_url.isValid());

}

TEST(TagSourceSearchTest, FindTrackByTitle) {

  TagSourceSearch::Release release;
  for (const QString &title : {u"Prologue"_s, u"The Wrong Door (Part 1)"_s, u"The Wrong Door"_s, u"Magic Rings"_s}) {
    TagSourceSearch::Track track;
    track.title = title;
    release.tracks << track;
  }
  // An equal title is preferred, case and punctuation are ignored.
  EXPECT_EQ(TagSourceSearch::FindTrackByTitle(release, u"the wrong door!"_s), 2);
  // Otherwise a title containing the other one.
  EXPECT_EQ(TagSourceSearch::FindTrackByTitle(release, u"Rings"_s), 3);
  EXPECT_EQ(TagSourceSearch::FindTrackByTitle(release, u"Chapter 4: Magic Rings"_s), 3);
  EXPECT_EQ(TagSourceSearch::FindTrackByTitle(release, u"Charn"_s), -1);
  EXPECT_EQ(TagSourceSearch::FindTrackByTitle(release, u" "_s), -1);

}

TEST(TagSourceSearchTest, DialogAssignsSingleFileToFoundTrack) {

  TagTableModel model;
  Song song;
  song.set_url(QUrl::fromLocalFile(u"/music/C S Lewis - Chapter 1 The Wrong Door.mp3"_s));
  song.set_track(1);
  song.set_valid(true);
  model.SetSongs(SongList() << song);
  QNetworkAccessManager network;
  // The search is not sent anywhere, the proxy refuses the connection.
  network.setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, u"127.0.0.1"_s, 9));
  TagSourceDialog dialog(&network, nullptr, &model, {0});

  // The title of a search, the release is loaded with that title searched.
  QLineEdit *lineedit_title = nullptr;
  for (QLineEdit *lineedit : dialog.findChildren<QLineEdit*>()) {
    if (lineedit->placeholderText() == u"optional"_s) lineedit_title = lineedit;
  }
  ASSERT_NE(lineedit_title, nullptr);
  lineedit_title->setText(u"Magic Rings"_s);
  // A search needs only the title, the reply is not waited for.
  ASSERT_TRUE(QMetaObject::invokeMethod(&dialog, "Search", Qt::DirectConnection));

  TagSourceSearch::Release release = TwoDiscRelease();
  release.tracks[6].title = u"Magic Rings"_s;
  ASSERT_TRUE(QMetaObject::invokeMethod(&dialog, "ReleaseLoaded", Qt::DirectConnection, Q_ARG(TagSourceSearch::Release, release), Q_ARG(QString, QString())));

  const QList<TagTableModel::Change> changes = dialog.Changes();
  ASSERT_FALSE(changes.isEmpty());
  EXPECT_EQ(changes.first().row, 0);
  EXPECT_EQ(changes.first().value, u"Magic Rings"_s);

  // The found title from the online source is shown as plain text, never as rich text which could load local files as images.
  bool status_found = false;
  for (QLabel *label : dialog.findChildren<QLabel*>()) {
    if (!label->text().contains(u"Magic Rings"_s)) continue;
    status_found = true;
    EXPECT_EQ(label->textFormat(), Qt::PlainText);
  }
  EXPECT_TRUE(status_found);

}

TEST(TagSourceSearchTest, AssignByTitle) {

  // An audiobook with a different split: two of three files are found by the title tag or the file name.
  TagTableModel model;
  SongList songs;
  const QStringList filenames = {u"/music/A - Chapter 1 The Wrong Door.mp3"_s, u"/music/B.mp3"_s, u"/music/C - Unknown.mp3"_s};
  for (const QString &filename : filenames) {
    Song song;
    song.set_url(QUrl::fromLocalFile(filename));
    song.set_valid(true);
    songs << song;
  }
  songs[1].set_title(u"Magic Rings"_s);
  model.SetSongs(songs);

  TagSourceSearch::Release release;
  for (const QString &title : {u"Prologue"_s, u"Rings"_s, u"The Wrong Door"_s, u"Magic Rings"_s}) {
    TagSourceSearch::Track track;
    track.disc = 1;
    track.title = title;
    release.tracks << track;
  }

  const TagSourceDialog::Assignment assignment = TagSourceDialog::AssignByTitle(&model, {0, 1, 2}, release, 0);
  EXPECT_EQ(assignment.track_rows, QList<int>({-1, -1, 0, 1}));
  EXPECT_EQ(assignment.unassigned, QList<int>({2}));

}

TEST(TagSourceSearchTest, AssignFileToTrack) {

  TagSourceDialog::Assignment assignment;
  assignment.track_rows = {0, -1, 1};
  assignment.unassigned = {2};

  // File 2 gets track 0, file 0 had it and gets no track.
  TagSourceDialog::AssignFileToTrack(&assignment, 2, 0);
  EXPECT_EQ(assignment.track_rows, QList<int>({2, -1, 1}));
  EXPECT_EQ(assignment.unassigned, QList<int>({0}));

  // File 1 moves to the empty track 1.
  TagSourceDialog::AssignFileToTrack(&assignment, 1, 1);
  EXPECT_EQ(assignment.track_rows, QList<int>({2, 1, -1}));
  EXPECT_EQ(assignment.unassigned, QList<int>({0}));

  // File 1 gets no track, then track 0 gets no file.
  TagSourceDialog::AssignFileToTrack(&assignment, 1, -1);
  TagSourceDialog::AssignFileToTrack(&assignment, -1, 0);
  EXPECT_EQ(assignment.track_rows, QList<int>({-1, -1, -1}));
  EXPECT_EQ(assignment.unassigned, QList<int>({0, 1, 2}));

}

TEST(TagSourceSearchTest, DiscogsTokenOnlySentToApiOverHttps) {

  EXPECT_TRUE(TagSourceSearch::SendsDiscogsToken(QUrl(u"https://api.discogs.com/database/search?q=x"_s)));
  EXPECT_FALSE(TagSourceSearch::SendsDiscogsToken(QUrl(u"http://api.discogs.com/database/search"_s)));
  EXPECT_FALSE(TagSourceSearch::SendsDiscogsToken(QUrl(u"https://i.discogs.com/cover.jpg"_s)));
  EXPECT_FALSE(TagSourceSearch::SendsDiscogsToken(QUrl(u"https://api.discogs.com.example.org/x"_s)));
  EXPECT_FALSE(TagSourceSearch::SendsDiscogsToken(QUrl(u"https://evil-api.discogs.com/x"_s)));
  EXPECT_FALSE(TagSourceSearch::SendsDiscogsToken(QUrl()));

}

TEST(TagSourceSearchTest, DiscogsTokenCleanedAndChecked) {

  // What is often copied with the token is removed: spaces, line breaks, invisible characters, quotes and the header prefix.
  EXPECT_EQ(TagSourceSearch::CleanDiscogsToken(u" AbCd1234 \n"_s), u"AbCd1234"_s);
  EXPECT_EQ(TagSourceSearch::CleanDiscogsToken(u"AbCd\u200B1234\uFEFF"_s), u"AbCd1234"_s);
  EXPECT_EQ(TagSourceSearch::CleanDiscogsToken(u"\"AbCd1234\""_s), u"AbCd1234"_s);
  EXPECT_EQ(TagSourceSearch::CleanDiscogsToken(u"\u201CAbCd1234\u201D"_s), u"AbCd1234"_s);
  EXPECT_EQ(TagSourceSearch::CleanDiscogsToken(u"Discogs token=AbCd1234"_s), u"AbCd1234"_s);
  EXPECT_EQ(TagSourceSearch::CleanDiscogsToken(u"Authorization: Discogs token=\"AbCd1234\""_s), u"AbCd1234"_s);
  EXPECT_EQ(TagSourceSearch::CleanDiscogsToken(u"token=AbCd1234"_s), u"AbCd1234"_s);
  EXPECT_EQ(TagSourceSearch::CleanDiscogsToken(u"AbCd1234"_s), u"AbCd1234"_s);
  EXPECT_TRUE(TagSourceSearch::CleanDiscogsToken(u" \" \" "_s).isEmpty());

  EXPECT_TRUE(TagSourceSearch::ValidDiscogsToken(u"AbCd1234"_s));
  EXPECT_FALSE(TagSourceSearch::ValidDiscogsToken(QString()));
  EXPECT_FALSE(TagSourceSearch::ValidDiscogsToken(u"AbCd,1234"_s));
  EXPECT_FALSE(TagSourceSearch::ValidDiscogsToken(u"AbCd\u00E41234"_s));

  // The replies of Discogs for a missing and an unknown token.
  EXPECT_EQ(TagSourceSearch::DiscogsTokenError(401, R"({"message":"You must authenticate to access this resource."})"), TagSourceSearch::TokenError::Missing);
  EXPECT_EQ(TagSourceSearch::DiscogsTokenError(401, R"({"message":"Invalid consumer token. Please register an app before making requests."})"), TagSourceSearch::TokenError::Rejected);
  EXPECT_EQ(TagSourceSearch::DiscogsTokenError(401, "<html>"), TagSourceSearch::TokenError::Rejected);
  EXPECT_EQ(TagSourceSearch::DiscogsTokenError(404, R"({"message":"Release not found."})"), TagSourceSearch::TokenError::None);
  EXPECT_EQ(TagSourceSearch::DiscogsTokenError(500, QByteArray()), TagSourceSearch::TokenError::None);

  // Only the start of the SHA-256 hash is logged, like "printf %s abc | sha256sum" shows it.
  EXPECT_EQ(TagSourceSearch::TokenFingerprint(u"abc"_s), u"ba7816bf"_s);

}

TEST(TagSourceSearchTest, BusyMusicBrainzRequestsRetried) {

  // MusicBrainz replies 503 for a moment when it's busy, the request is sent again a few times.
  EXPECT_TRUE(TagSourceSearch::RetryRequest(TagSourceSearch::Source::MusicBrainz, 503, 0));
  EXPECT_TRUE(TagSourceSearch::RetryRequest(TagSourceSearch::Source::MusicBrainz, 429, 0));
  EXPECT_TRUE(TagSourceSearch::RetryRequest(TagSourceSearch::Source::MusicBrainz, 503, TagSourceSearch::kMaxRetries - 1));
  EXPECT_FALSE(TagSourceSearch::RetryRequest(TagSourceSearch::Source::MusicBrainz, 503, TagSourceSearch::kMaxRetries));
  EXPECT_FALSE(TagSourceSearch::RetryRequest(TagSourceSearch::Source::MusicBrainz, 200, 0));
  EXPECT_FALSE(TagSourceSearch::RetryRequest(TagSourceSearch::Source::MusicBrainz, 404, 0));
  EXPECT_FALSE(TagSourceSearch::RetryRequest(TagSourceSearch::Source::MusicBrainz, 0, 0));
  EXPECT_FALSE(TagSourceSearch::RetryRequest(TagSourceSearch::Source::Discogs, 503, 0));

  // The wait respects the one request per second of MusicBrainz and Retry-After, and is at most 30 seconds.
  EXPECT_EQ(TagSourceSearch::RetryDelayMsec(QByteArray()), 1100);
  EXPECT_EQ(TagSourceSearch::RetryDelayMsec("1"), 1100);
  EXPECT_EQ(TagSourceSearch::RetryDelayMsec(" 5 "), 5000);
  EXPECT_EQ(TagSourceSearch::RetryDelayMsec("Wed, 21 Oct 2026 07:28:00 GMT"), 1100);
  EXPECT_EQ(TagSourceSearch::RetryDelayMsec("-3"), 1100);
  EXPECT_EQ(TagSourceSearch::RetryDelayMsec("3600"), 30000);

}

// Regression test: when the server replies with an error to a request for a cached URL, Qt gives the status from the cache with the error, so repeating a search failed with "HTTP status 200".
TEST(TagSourceSearchTest, HttpStatusOfErrorWithCachedReply) {

  class StatusReply : public QNetworkReply {
   public:
    StatusReply(const int http_status, const NetworkError network_error) {
      if (http_status > 0) setAttribute(QNetworkRequest::HttpStatusCodeAttribute, http_status);
      setError(network_error, u"Error"_s);
    }
    void abort() override {}

   protected:
    qint64 readData(char *data, const qint64 max_size) override {
      Q_UNUSED(data)
      Q_UNUSED(max_size)
      return -1;
    }
  };

  EXPECT_EQ(503, TagSourceSearch::HttpStatus(std::make_unique<StatusReply>(200, QNetworkReply::ServiceUnavailableError).get()));
  EXPECT_EQ(500, TagSourceSearch::HttpStatus(std::make_unique<StatusReply>(200, QNetworkReply::InternalServerError).get()));
  EXPECT_EQ(503, TagSourceSearch::HttpStatus(std::make_unique<StatusReply>(503, QNetworkReply::ServiceUnavailableError).get()));
  EXPECT_EQ(429, TagSourceSearch::HttpStatus(std::make_unique<StatusReply>(429, QNetworkReply::UnknownContentError).get()));
  EXPECT_EQ(200, TagSourceSearch::HttpStatus(std::make_unique<StatusReply>(200, QNetworkReply::NoError).get()));
  EXPECT_EQ(0, TagSourceSearch::HttpStatus(std::make_unique<StatusReply>(0, QNetworkReply::HostNotFoundError).get()));

}

TEST(TagSourceSearchTest, DialogLoadsReleaseAgainAfterError) {

  TagTableModel model;
  SetDisc2Files(&model, false);
  QNetworkAccessManager network;
  // Nothing is sent anywhere, the proxy refuses the connection.
  network.setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, u"127.0.0.1"_s, 9));
  TagSourceDialog dialog(&network, nullptr, &model, {0, 1, 2, 3});

  TagSourceSearch::Release release = TwoDiscRelease();
  release.tracks.clear();
  ASSERT_TRUE(QMetaObject::invokeMethod(&dialog, "ReleasesFound", Qt::DirectConnection, Q_ARG(TagSourceSearch::ReleaseList, TagSourceSearch::ReleaseList() << release), Q_ARG(QString, QString())));

  QLabel *status = nullptr;
  for (QLabel *label : dialog.findChildren<QLabel*>()) {
    if (label->text() == u"Loading the tracks..."_s) status = label;
  }
  ASSERT_NE(status, nullptr);

  // Loading the tracks failed, which is not shown as a failed search.
  ASSERT_TRUE(QMetaObject::invokeMethod(&dialog, "ReleaseLoaded", Qt::DirectConnection, Q_ARG(TagSourceSearch::Release, release), Q_ARG(QString, u"Busy"_s)));
  EXPECT_EQ(status->text(), u"Loading the tracks failed: Busy. Click the release to try again."_s);

  // Clicking the release loads it again.
  QTreeWidget *tree_releases = nullptr;
  for (QTreeWidget *tree : dialog.findChildren<QTreeWidget*>()) {
    if (tree->topLevelItemCount() == 1 && tree->topLevelItem(0)->text(0) == release.title) tree_releases = tree;
  }
  ASSERT_NE(tree_releases, nullptr);
  Q_EMIT tree_releases->itemClicked(tree_releases->currentItem(), 0);
  EXPECT_EQ(status->text(), u"Loading the tracks..."_s);

  // While the tracks are loading, a click doesn't start again.
  status->setText(QString());
  Q_EMIT tree_releases->itemClicked(tree_releases->currentItem(), 0);
  EXPECT_TRUE(status->text().isEmpty());

}

namespace {

// A keyring in memory, saves can be held until the test runs them, like a keyring which shows a password prompt.
class MemoryCredentialsBackend : public CredentialsBackendInterface {
 public:
  MemoryCredentialsBackend(QMap<QString, QString> *passwords, const bool writes_fail, QList<std::function<void()>> *pending_writes) : passwords_(passwords), writes_fail_(writes_fail), pending_writes_(pending_writes) {}
  QString name() const override { return u"Memory"_s; }
  void CheckAvailable(const AvailableCallback &available_callback) override { available_callback(true); }
  void ReadPassword(const QString &service, const ResultCallback &callback) override {
    callback(passwords_->contains(service) ? CredentialsResult::Success(passwords_->value(service)) : CredentialsResult::NotFound());
  }
  void SavePassword(const QString &service, const QString &password, const ResultCallback &callback) override {
    if (writes_fail_) {
      callback(CredentialsResult::Error(u"Save failed."_s));
      return;
    }
    const auto save = [this, service, password, callback]() {
      passwords_->insert(service, password);
      callback(CredentialsResult::Success());
    };
    if (pending_writes_) pending_writes_->append(save);
    else save();
  }
  void DeletePassword(const QString &service, const ResultCallback &callback) override {
    passwords_->remove(service);
    callback(CredentialsResult::Success());
  }

 private:
  QMap<QString, QString> *passwords_;
  const bool writes_fail_;
  QList<std::function<void()>> *pending_writes_;
};

// Uses the keyring in memory as the secure backend, or only the settings file, like a system without a keyring.
class MemoryCredentialsManager : public CredentialsManager {
 public:
  MemoryCredentialsManager(QMap<QString, QString> *passwords, const bool secure, const bool writes_fail = false, QList<std::function<void()>> *pending_writes = nullptr) : passwords_(passwords), secure_(secure), writes_fail_(writes_fail), pending_writes_(pending_writes) {}

 protected:
  QList<BackendType> AutoBackendTypes() const override {
    return secure_ ? QList<BackendType>() << BackendType::KWallet << BackendType::Settings : QList<BackendType>() << BackendType::Settings;
  }
  ScopedPtr<CredentialsBackendInterface> CreateBackend(const BackendType backend_type) override {
    if (backend_type == BackendType::Settings) return CredentialsManager::CreateBackend(backend_type);
    return ScopedPtr<CredentialsBackendInterface>(new MemoryCredentialsBackend(passwords_, writes_fail_, pending_writes_));
  }

 private:
  QMap<QString, QString> *passwords_;
  const bool secure_;
  const bool writes_fail_;
  QList<std::function<void()>> *pending_writes_;
};

// A reply with the given HTTP status and data, without network.
class FakeReply : public QNetworkReply {
 public:
  FakeReply(const QNetworkRequest &request, const int http_status, const QByteArray &data, QObject *parent) : QNetworkReply(parent), data_(data), position_(0) {
    setRequest(request);
    setUrl(request.url());
    setOperation(QNetworkAccessManager::GetOperation);
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute, http_status);
    if (http_status >= 400) setError(http_status == 401 ? QNetworkReply::AuthenticationRequiredError : QNetworkReply::ContentNotFoundError, u"Error"_s);
    open(QIODevice::ReadOnly);
    QTimer::singleShot(0, this, [this]() {
      setFinished(true);
      Q_EMIT finished();
    });
  }
  void abort() override {}
  qint64 bytesAvailable() const override { return data_.size() - position_ + QIODevice::bytesAvailable(); }

 protected:
  qint64 readData(char *data, const qint64 max_size) override {
    const qint64 size = std::min(max_size, static_cast<qint64>(data_.size()) - position_);
    if (size <= 0) return -1;
    memcpy(data, data_.constData() + position_, static_cast<size_t>(size));
    position_ += size;
    return size;
  }

 private:
  const QByteArray data_;
  qint64 position_;
};

// Answers every request with the same reply and keeps the requests, so the headers sent can be checked.
class FakeNetworkAccessManager : public QNetworkAccessManager {
 public:
  FakeNetworkAccessManager(const int http_status, const QByteArray &data) : http_status_(http_status), data_(data) {}
  QList<QNetworkRequest> requests_;

 protected:
  QNetworkReply *createRequest(const Operation op, const QNetworkRequest &request, QIODevice *outgoing_data) override {
    Q_UNUSED(op)
    Q_UNUSED(outgoing_data)
    requests_ << request;
    return new FakeReply(request, http_status_, data_, this);
  }

 private:
  const int http_status_;
  const QByteArray data_;
};

class TagSourceDialogTokenTest : public ::testing::Test {
 protected:
  void SetUp() override {
    // Settings without an organization name always have an access error, which makes the credentials manager fail to remember the backend.
    organization_name_ = QCoreApplication::organizationName();
    QCoreApplication::setOrganizationName(u"Strawberry"_s);
    Settings s;
    s.remove(u"TagTableSources"_s);
    s.remove(QLatin1String(CredentialsManager::kSettingsGroup));
    s.remove(u"Credentials"_s);
    Song song;
    song.set_url(QUrl::fromLocalFile(u"/music/01 - Title.mp3"_s));
    song.set_valid(true);
    model_.SetSongs(SongList() << song);
  }

  void TearDown() override {
    QCoreApplication::setOrganizationName(organization_name_);
  }

  static void SetLegacyToken(const QString &token) {
    Settings s;
    s.beginGroup(u"TagTableSources"_s);
    s.setValue(u"discogs_token"_s, token);
    s.endGroup();
  }

  static bool HasLegacyToken() {
    Settings s;
    s.beginGroup(u"TagTableSources"_s);
    const bool contains = s.contains(u"discogs_token"_s);
    s.endGroup();
    return contains;
  }

  static bool WaitFor(const std::function<bool()> &condition) {
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < 5000) {
      QCoreApplication::processEvents();
    }
    return condition();
  }

  static void ProcessEvents() {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 200) QCoreApplication::processEvents();
  }

  static QString StatusText(const QWidget *dialog) {
    QString text;
    for (const QLabel *label : dialog->findChildren<QLabel*>()) text += label->text() + u'\n';
    return text;
  }

  QNetworkAccessManager network_;
  TagTableModel model_;
  QMap<QString, QString> passwords_;
  QString organization_name_;
};

}  // namespace

TEST_F(TagSourceDialogTokenTest, LegacyTokenMovedToKeyring) {

  SetLegacyToken(u"legacy-token"_s);
  MemoryCredentialsManager credentials_manager(&passwords_, true);
  TagSourceDialog dialog(&network_, &credentials_manager, &model_, {0});

  ASSERT_TRUE(WaitFor([this]() { return passwords_.value(u"discogs_token"_s) == u"legacy-token"_s; }));
  EXPECT_TRUE(WaitFor([]() { return !HasLegacyToken(); }));
  EXPECT_FALSE(StatusText(&dialog).contains(u"keyring"_s));

  // The token is read from the keyring by the next dialog.
  TagSourceDialog dialog2(&network_, &credentials_manager, &model_, {0});
  QLineEdit *lineedit_token = nullptr;
  for (QLineEdit *lineedit : dialog2.findChildren<QLineEdit*>()) {
    if (lineedit->echoMode() == QLineEdit::Password) lineedit_token = lineedit;
  }
  ASSERT_NE(lineedit_token, nullptr);
  EXPECT_TRUE(WaitFor([lineedit_token]() { return lineedit_token->text() == u"legacy-token"_s; }));

}

TEST_F(TagSourceDialogTokenTest, LegacyTokenKeptWhenSavingFails) {

  SetLegacyToken(u"legacy-token"_s);
  MemoryCredentialsManager credentials_manager(&passwords_, true, true);
  TagSourceDialog dialog(&network_, &credentials_manager, &model_, {0});

  ASSERT_TRUE(WaitFor([&dialog]() { return StatusText(&dialog).contains(u"could not be saved"_s); }));
  ProcessEvents();
  EXPECT_TRUE(HasLegacyToken());
  EXPECT_TRUE(passwords_.isEmpty());

}

TEST_F(TagSourceDialogTokenTest, LegacyTokenRemovedWhenDialogClosedBeforeSaved) {

  SetLegacyToken(u"legacy-token"_s);
  QList<std::function<void()>> pending_writes;
  MemoryCredentialsManager credentials_manager(&passwords_, true, false, &pending_writes);
  {
    TagSourceDialog dialog(&network_, &credentials_manager, &model_, {0});
    ASSERT_TRUE(WaitFor([&pending_writes]() { return !pending_writes.isEmpty(); }));
  }
  EXPECT_TRUE(HasLegacyToken());

  // The keyring saves the token after the dialog was closed, the plain text copy is removed then.
  for (const std::function<void()> &write : std::as_const(pending_writes)) write();
  EXPECT_TRUE(WaitFor([]() { return !HasLegacyToken(); }));
  EXPECT_EQ(passwords_.value(u"discogs_token"_s), u"legacy-token"_s);

}

TEST_F(TagSourceDialogTokenTest, InsecureStorageShown) {

  SetLegacyToken(u"legacy-token"_s);
  MemoryCredentialsManager credentials_manager(&passwords_, false);
  TagSourceDialog dialog(&network_, &credentials_manager, &model_, {0});

  // Without a keyring the token is moved to the obfuscated storage in the settings file, which is shown.
  ASSERT_TRUE(WaitFor([&dialog]() { return StatusText(&dialog).contains(u"No system keyring is available"_s); }));
  EXPECT_TRUE(WaitFor([]() { return !HasLegacyToken(); }));
  EXPECT_TRUE(passwords_.isEmpty());

}

TEST_F(TagSourceDialogTokenTest, RejectedDiscogsTokenExplained) {

  // The reply of Discogs to a token it doesn't know.
  FakeNetworkAccessManager network(401, R"({"message":"Invalid consumer token. Please register an app before making requests."})");
  MemoryCredentialsManager credentials_manager(&passwords_, true);
  TagSourceDialog dialog(&network, &credentials_manager, &model_, {0});

  QComboBox *combobox_source = nullptr;
  for (QComboBox *combobox : dialog.findChildren<QComboBox*>()) {
    if (combobox->findData(static_cast<int>(TagSourceSearch::Source::Discogs)) >= 0) combobox_source = combobox;
  }
  ASSERT_NE(combobox_source, nullptr);
  combobox_source->setCurrentIndex(combobox_source->findData(static_cast<int>(TagSourceSearch::Source::Discogs)));

  QLineEdit *lineedit_artist = nullptr;
  QLineEdit *lineedit_token = nullptr;
  for (QLineEdit *lineedit : dialog.findChildren<QLineEdit*>()) {
    if (lineedit->echoMode() == QLineEdit::Password) lineedit_token = lineedit;
    else if (!lineedit_artist) lineedit_artist = lineedit;
  }
  ASSERT_NE(lineedit_artist, nullptr);
  ASSERT_NE(lineedit_token, nullptr);
  lineedit_artist->setText(u"Air"_s);

  QPushButton *button_search = nullptr;
  for (QPushButton *button : dialog.findChildren<QPushButton*>()) {
    if (button->text() == u"Search"_s) button_search = button;
  }
  ASSERT_NE(button_search, nullptr);

  // A token with characters a token can't have is not sent.
  lineedit_token->setText(u"AbCd;1234"_s);
  button_search->click();
  EXPECT_TRUE(StatusText(&dialog).contains(u"characters a token can't have"_s));
  EXPECT_TRUE(network.requests_.isEmpty());

  // The token is copied with quotes, the header prefix and a line break, it's sent and saved without them.
  lineedit_token->setText(u"Discogs token=\"AbCd1234\"\n"_s);
  button_search->click();
  ASSERT_TRUE(WaitFor([&dialog]() { return StatusText(&dialog).contains(u"Discogs did not accept the token"_s); }));
  ASSERT_EQ(network.requests_.count(), 1);
  EXPECT_EQ(network.requests_.first().url().host(), u"api.discogs.com"_s);
  EXPECT_EQ(network.requests_.first().rawHeader("Authorization"), "Discogs token=AbCd1234");
  EXPECT_EQ(lineedit_token->text(), u"AbCd1234"_s);
  EXPECT_TRUE(WaitFor([this]() { return passwords_.value(u"discogs_token"_s) == u"AbCd1234"_s; }));

  // The misleading reply of Discogs to register an app is not shown, the message says which token is needed.
  EXPECT_FALSE(StatusText(&dialog).contains(u"register an app"_s));
  EXPECT_TRUE(StatusText(&dialog).contains(u"not the consumer key"_s));
  // The length shows a token which was pasted after the saved one.
  EXPECT_TRUE(StatusText(&dialog).contains(u"The entered token has 8 characters."_s));

}

TEST_F(TagSourceDialogTokenTest, SavedTokenReplacedByPasting) {

  // The token read from the keyring is hidden in the field, pasting a token must replace it, not be added after it.
  passwords_.insert(u"discogs_token"_s, u"OldToken1234"_s);
  MemoryCredentialsManager credentials_manager(&passwords_, true);
  TagSourceDialog dialog(&network_, &credentials_manager, &model_, {0});

  QLineEdit *lineedit_token = nullptr;
  for (QLineEdit *lineedit : dialog.findChildren<QLineEdit*>()) {
    if (lineedit->echoMode() == QLineEdit::Password) lineedit_token = lineedit;
  }
  ASSERT_NE(lineedit_token, nullptr);
  ASSERT_TRUE(WaitFor([lineedit_token]() { return lineedit_token->text() == u"OldToken1234"_s; }));
  EXPECT_TRUE(lineedit_token->isClearButtonEnabled());

  lineedit_token->setCursorPosition(lineedit_token->text().size());
  QFocusEvent focus_event(QEvent::FocusIn, Qt::MouseFocusReason);
  QCoreApplication::sendEvent(lineedit_token, &focus_event);
  ASSERT_TRUE(WaitFor([lineedit_token]() { return lineedit_token->hasSelectedText(); }));
  lineedit_token->insert(u"NewToken5678"_s);
  EXPECT_EQ(lineedit_token->text(), u"NewToken5678"_s);

  // The token can be shown to check it.
  QCheckBox *checkbox_show = nullptr;
  for (QCheckBox *checkbox : dialog.findChildren<QCheckBox*>()) {
    if (checkbox->text() == u"Show token"_s) checkbox_show = checkbox;
  }
  ASSERT_NE(checkbox_show, nullptr);
  checkbox_show->setChecked(true);
  EXPECT_EQ(lineedit_token->echoMode(), QLineEdit::Normal);
  checkbox_show->setChecked(false);
  EXPECT_EQ(lineedit_token->echoMode(), QLineEdit::Password);

  // It's hidden again and the checkbox is reset when the field is left.
  checkbox_show->setChecked(true);
  Q_EMIT lineedit_token->editingFinished();
  EXPECT_FALSE(checkbox_show->isChecked());
  EXPECT_EQ(lineedit_token->echoMode(), QLineEdit::Password);

}
