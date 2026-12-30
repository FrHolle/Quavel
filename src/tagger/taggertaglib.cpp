/*
 * Strawberry Music Player
 * Copyright 2013, David Sansome <me@davidsansome.com>
 * Copyright 2018-2026, Jonas Kvinge <jonas@jkvinge.net>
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

#include "taggertaglib.h"
#include "taglibfilereffactory.h"
#include "taggerfilestream.h"

#ifdef HAVE_STREAMTAGREADER
#  include "streamtagreader.h"
#endif

#include <cmath>
#include <memory>
#include <optional>
#include <algorithm>
#include <utility>
#include <vector>
#include <sys/stat.h>

#include <taglib/taglib.h>
#include <taglib/fileref.h>
#include <taglib/tbytevector.h>
#include <taglib/tfile.h>
#include <taglib/tlist.h>
#include <taglib/tstring.h>
#include <taglib/tstringlist.h>
#include <taglib/tpropertymap.h>
#include <taglib/audioproperties.h>
#include <taglib/xiphcomment.h>
#include <taglib/tag.h>
#include <taglib/apetag.h>
#include <taglib/apeitem.h>
#include <taglib/apeproperties.h>
#include <taglib/id3v1tag.h>
#include <taglib/id3v2tag.h>
#include <taglib/id3v2frame.h>
#include <taglib/id3v2framefactory.h>
#include <taglib/id3v2header.h>
#include <taglib/attachedpictureframe.h>
#include <taglib/textidentificationframe.h>
#include <taglib/unsynchronizedlyricsframe.h>
#include <taglib/synchronizedlyricsframe.h>
#include <taglib/popularimeterframe.h>
#include <taglib/uniquefileidentifierframe.h>
#include <taglib/commentsframe.h>
#include <taglib/flacfile.h>
#include <taglib/oggflacfile.h>
#include <taglib/flacproperties.h>
#include <taglib/flacpicture.h>
#include <taglib/vorbisfile.h>
#include <taglib/speexfile.h>
#include <taglib/wavfile.h>
#include <taglib/infotag.h>
#include <taglib/wavpackfile.h>
#include <taglib/wavpackproperties.h>
#include <taglib/aifffile.h>
#include <taglib/asffile.h>
#include <taglib/asftag.h>
#include <taglib/asfattribute.h>
#include <taglib/asfproperties.h>
#include <taglib/mp4file.h>
#include <taglib/mp4tag.h>
#include <taglib/mp4item.h>
#include <taglib/mp4coverart.h>
#include <taglib/mp4properties.h>
#include <taglib/mpcfile.h>
#include <taglib/mpegfile.h>
#include <taglib/opusfile.h>
#include <taglib/trueaudiofile.h>
#include <taglib/apefile.h>
#include <taglib/modfile.h>
#include <taglib/s3mfile.h>
#include <taglib/xmfile.h>
#include <taglib/itfile.h>
#ifdef HAVE_TAGLIB_DSFFILE
#  include <taglib/dsffile.h>
#endif
#ifdef HAVE_TAGLIB_DSDIFFFILE
#  include <taglib/dsdifffile.h>
#endif

#include <QtGlobal>
#include <QList>
#include <QByteArray>
#include <QImage>
#include <QString>
#include <QStringList>
#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QStringDecoder>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QDateTime>
#include <QtDebug>

#include "includes/scoped_ptr.h"
#include "core/logging.h"
#include "core/song.h"
#include "core/filewriteguard.h"
#include "utilities/lrcutils.h"
#include "utilities/imageutils.h"
#include "utilities/mimeutils.h"
#include "utilities/replaygainutils.h"
#include "constants/timeconstants.h"

#include "albumcovertagdata.h"
#include "tagid3v2version.h"

using std::make_unique;
using namespace Qt::Literals::StringLiterals;

#undef TStringToQString
#undef QStringToTString

namespace {

constexpr char kID3v2_AlbumArtist[] = "TPE2";
constexpr char kID3v2_AlbumArtistSort[] = "TSO2";
constexpr char kID3v2_AlbumSort[] = "TSOA";
constexpr char kID3v2_ArtistSort[] = "TSOP";
constexpr char kID3v2_TitleSort[] = "TSOT";
constexpr char kID3v2_Track[] = "TRCK";
constexpr char kID3v2_Disc[] = "TPOS";
constexpr char kID3v2_Composer[] = "TCOM";
constexpr char kID3v2_ComposerSort[] = "TSOC";
constexpr char kID3v2_Performer[] = "TOPE";
constexpr char kID3v2_Grouping[] = "TIT1";
constexpr char kID3v2_Compilation[] = "TCMP";
constexpr char kID3v2_OriginalReleaseTime[] = "TDOR";
constexpr char kID3v2_OriginalReleaseYear[] = "TORY";
constexpr char kID3v2_UnsychronizedLyrics[] = "USLT";
constexpr char kID3v2_SynchronizedLyrics[] = "SYLT";
constexpr char kID3v2_CoverArt[] = "APIC";
constexpr char kID3v2_FMPS_Playcount[] = "FMPS_Playcount";
constexpr char kID3v2_FMPS_Rating[] = "FMPS_Rating";
constexpr char kID3v2_Unique_File_Identifier[] = "UFID";
constexpr char kID3v2_MusicBrainz_UFID_Owner[] = "http://musicbrainz.org";
constexpr char kID3v2_UserDefinedTextInformationFrame[] = "TXXX";
constexpr char kID3v2_Popularimeter[] = "POPM";
constexpr char kID3v2_BPM[] = "TBPM";
constexpr char kID3v2_Mood[] = "TMOO";
constexpr char kID3v2_Initial_Key[] = "TKEY";
constexpr char kID3v2_AcoustId[] = "Acoustid Id";
constexpr char kID3v2_AcoustId_Fingerprint[] = "Acoustid Fingerprint";
constexpr char kID3v2_MusicBrainz_AlbumArtistId[] = "MusicBrainz Album Artist Id";
constexpr char kID3v2_MusicBrainz_ArtistId[] = "MusicBrainz Artist Id";
constexpr char kID3v2_MusicBrainz_OriginalArtistId[] = "MusicBrainz Original Artist Id";
constexpr char kID3v2_MusicBrainz_AlbumId[] = "MusicBrainz Album Id";
constexpr char kID3v2_MusicBrainz_OriginalAlbumId[] = "MusicBrainz Original Album Id";
constexpr char kID3v2_MusicBrainz_RecordingId[] = "MUSICBRAINZ_TRACKID";
constexpr char kID3v2_MusicBrainz_TrackId[] = "MusicBrainz Release Track Id";
constexpr char kID3v2_MusicBrainz_DiscId[] = "MusicBrainz Disc Id";
constexpr char kID3v2_MusicBrainz_ReleaseGroupId[] = "MusicBrainz Release Group Id";
constexpr char kID3v2_MusicBrainz_WorkId[] = "MusicBrainz Work Id";

constexpr char kVorbisComment_AlbumArtist1[] = "ALBUMARTIST";
constexpr char kVorbisComment_AlbumArtist2[] = "ALBUM ARTIST";
constexpr char kVorbisComment_AlbumArtistSort[] = "ALBUMARTISTSORT";
constexpr char kVorbisComment_AlbumSort[] = "ALBUMSORT";
constexpr char kVorbisComment_ArtistSort[] = "ARTISTSORT";
constexpr char kVorbisComment_TitleSort[] = "TITLESORT";
constexpr char kVorbisComment_Composer[] = "COMPOSER";
constexpr char kVorbisComment_ComposerSort[] = "COMPOSERSORT";
constexpr char kVorbisComment_Performer[] = "PERFORMER";
constexpr char kVorbisComment_PerformerSort[] = "PERFORMERSORT";
constexpr char kVorbisComment_Grouping1[] = "GROUPING";
constexpr char kVorbisComment_Grouping2[] = "CONTENT GROUP";
constexpr char kVorbisComment_OriginalYear1[] = "ORIGINALDATE";
constexpr char kVorbisComment_OriginalYear2[] = "ORIGINALYEAR";
constexpr char kVorbisComment_Track[] = "TRACKNUMBER";
constexpr char kVorbisComment_Disc[] = "DISCNUMBER";
constexpr char kVorbisComment_Compilation[] = "COMPILATION";
constexpr char kVorbisComment_CoverArt[] = "COVERART";
constexpr char kVorbisComment_CoverArtMime[] = "COVERARTMIME";
constexpr char kVorbisComment_FMPS_Playcount[] = "FMPS_PLAYCOUNT";
constexpr char kVorbisComment_FMPS_Rating[] = "FMPS_RATING";
constexpr char kVorbisComment_Lyrics[] = "LYRICS";
constexpr char kVorbisComment_UnsyncedLyrics[] = "UNSYNCEDLYRICS";
constexpr char kVorbisComment_SyncedLyrics[] = "SYNCEDLYRICS";
constexpr char kVorbisComment_BPM[] = "BPM";
constexpr char kVorbisComment_Mood[] = "MOOD";
constexpr char kVorbisComment_Initial_Key[] = "INITIALKEY";
constexpr char kVorbisComment_AcoustId[] = "ACOUSTID_ID";
constexpr char kVorbisComment_AcoustId_Fingerprint[] = "ACOUSTID_FINGERPRINT";
constexpr char kVorbisComment_MusicBrainz_AlbumArtistId[] = "MUSICBRAINZ_ALBUMARTISTID";
constexpr char kVorbisComment_MusicBrainz_ArtistId[] = "MUSICBRAINZ_ARTISTID";
constexpr char kVorbisComment_MusicBrainz_OriginalArtistId[] = "MUSICBRAINZ_ORIGINALARTISTID";
constexpr char kVorbisComment_MusicBrainz_AlbumId[] = "MUSICBRAINZ_ALBUMID";
constexpr char kVorbisComment_MusicBrainz_OriginalAlbumId[] = "MUSICBRAINZ_ORIGINALALBUMID";
constexpr char kVorbisComment_MusicBrainz_TackId[] = "MUSICBRAINZ_TRACKID";
constexpr char kVorbisComment_MusicBrainz_ReleaseTrackId[] = "MUSICBRAINZ_RELEASETRACKID";
constexpr char kVorbisComment_MusicBrainz_DiscId[] = "MUSICBRAINZ_DISCID";
constexpr char kVorbisComment_MusicBrainz_ReleaseGroupId[] = "MUSICBRAINZ_RELEASEGROUPID";
constexpr char kVorbisComment_MusicBrainz_WorkId[] = "MUSICBRAINZ_WORKID";
constexpr char kVorbisComment_R128_Track_Gain[] = "R128_TRACK_GAIN";
constexpr char kVorbisComment_R128_Album_Gain[] = "R128_ALBUM_GAIN";

constexpr char kMP4_AlbumArtist[] = "aART";
constexpr char kMP4_Composer[] = "\251wrt";
constexpr char kMP4_Grouping[] = "\251grp";
constexpr char kMP4_Lyrics[] = "\251lyr";
constexpr char kMP4_Track[] = "trkn";
constexpr char kMP4_Disc[] = "disk";
constexpr char kMP4_Compilation[] = "cpil";
constexpr char kMP4_CoverArt[] = "covr";
constexpr char kMP4_OriginalYear[] = "----:com.apple.iTunes:ORIGINAL YEAR";
constexpr char kMP4_FMPS_Playcount[] = "----:com.apple.iTunes:FMPS_Playcount";
constexpr char kMP4_FMPS_Rating[] = "----:com.apple.iTunes:FMPS_Rating";
constexpr char kMP4_BPM[] = "tmpo";
constexpr char kMP4_AcoustId[] = "----:com.apple.iTunes:Acoustid Id";
constexpr char kMP4_AcoustId_Fingerprint[] = "----:com.apple.iTunes:Acoustid Fingerprint";
constexpr char kMP4_MusicBrainz_AlbumArtistId[] = "----:com.apple.iTunes:MusicBrainz Album Artist Id";
constexpr char kMP4_MusicBrainz_ArtistId[] = "----:com.apple.iTunes:MusicBrainz Artist Id";
constexpr char kMP4_MusicBrainz_OriginalArtistId[] = "----:com.apple.iTunes:MusicBrainz Original Artist Id";
constexpr char kMP4_MusicBrainz_AlbumId[] = "----:com.apple.iTunes:MusicBrainz Album Id";
constexpr char kMP4_MusicBrainz_OriginalAlbumId[] = "----:com.apple.iTunes:MusicBrainz Original Album Id";
constexpr char kMP4_MusicBrainz_RecordingId[] = "----:com.apple.iTunes:MusicBrainz Track Id";
constexpr char kMP4_MusicBrainz_TrackId[] = "----:com.apple.iTunes:MusicBrainz Release Track Id";
constexpr char kMP4_MusicBrainz_DiscId[] = "----:com.apple.iTunes:MusicBrainz Disc Id";
constexpr char kMP4_MusicBrainz_ReleaseGroupId[] = "----:com.apple.iTunes:MusicBrainz Release Group Id";
constexpr char kMP4_MusicBrainz_WorkId[] = "----:com.apple.iTunes:MusicBrainz Work Id";

constexpr char kAPE_AlbumArtist[] = "ALBUM ARTIST";
constexpr char kAPE_Composer[] = "COMPOSER";
constexpr char kAPE_Performer[] = "PERFORMER";
constexpr char kAPE_Grouping[] = "GROUPING";
constexpr char kAPE_Track[] = "TRACK";
constexpr char kAPE_Disc[] = "DISC";
constexpr char kAPE_Compilation[] = "COMPILATION";
constexpr char kAPE_CoverArt[] = "COVER ART (FRONT)";
constexpr char kAPE_FMPS_Playcount[] = "FMPS_PLAYCOUNT";
constexpr char kAPE_FMPS_Rating[] = "FMPS_RATING";
constexpr char kAPE_Lyrics[] = "LYRICS";
constexpr char kAPE_SyncedLyrics[] = "SYNCEDLYRICS";
constexpr char kAPE_BPM[] = "BPM";
constexpr char kAPE_AcoustId[] = "ACOUSTID_ID";
constexpr char kAPE_AcoustId_Fingerprint[] = "ACOUSTID_FINGERPRINT";
constexpr char kAPE_MusicBrainz_AlbumArtistId[] = "MUSICBRAINZ_ALBUMARTISTID";
constexpr char kAPE_MusicBrainz_ArtistId[] = "MUSICBRAINZ_ARTISTID";
constexpr char kAPE_MusicBrainz_OriginalArtistId[] = "MUSICBRAINZ_ORIGINALARTISTID";
constexpr char kAPE_MusicBrainz_AlbumId[] = "MUSICBRAINZ_ALBUMID";
constexpr char kAPE_MusicBrainz_OriginalAlbumId[] = "MUSICBRAINZ_ORIGINALALBUMID";
constexpr char kAPE_MusicBrainz_TackId[] = "MUSICBRAINZ_TRACKID";
constexpr char kAPE_MusicBrainz_ReleaseTrackId[] = "MUSICBRAINZ_RELEASETRACKID";
constexpr char kAPE_MusicBrainz_DiscId[] = "MUSICBRAINZ_DISCID";
constexpr char kAPE_MusicBrainz_ReleaseGroupId[] = "MUSICBRAINZ_RELEASEGROUPID";
constexpr char kAPE_MusicBrainz_WorkId[] = "MUSICBRAINZ_WORKID";

constexpr char kASF_AlbumArtist[] = "WM/AlbumArtist";
constexpr char kASF_Composer[] = "WM/Composer";
constexpr char kASF_Lyrics[] = "WM/Lyrics";
constexpr char kASF_Disc[] = "WM/PartOfSet";
constexpr char kASF_OriginalDate[] = "WM/OriginalReleaseTime";
constexpr char kASF_OriginalYear[] = "WM/OriginalReleaseYear";
constexpr char kASF_FMPS_Playcount[] = "FMPS/Playcount";
constexpr char kASF_FMPS_Rating[] = "FMPS/Rating";
constexpr char kASF_AcoustId[] = "Acoustid/Id";
constexpr char kASF_AcoustId_Fingerprint[] = "Acoustid/Fingerprint";
constexpr char kASF_MusicBrainz_AlbumArtistId[] = "MusicBrainz/Album Artist Id";
constexpr char kASF_MusicBrainz_ArtistId[] = "MusicBrainz/Artist Id";
constexpr char kASF_MusicBrainz_OriginalArtistId[] = "MusicBrainz/Original Artist Id";
constexpr char kASF_MusicBrainz_AlbumId[] = "MusicBrainz/Album Id";
constexpr char kASF_MusicBrainz_OriginalAlbumId[] = "MusicBrainz/Original Album Id";
constexpr char kASF_MusicBrainz_RecordingId[] = "MusicBrainz/Track Id";
constexpr char kASF_MusicBrainz_TrackId[] = "MusicBrainz/Release Track Id";
constexpr char kASF_MusicBrainz_DiscId[] = "MusicBrainz/Disc Id";
constexpr char kASF_MusicBrainz_ReleaseGroupId[] = "MusicBrainz/Release Group Id";
constexpr char kASF_MusicBrainz_WorkId[] = "MusicBrainz/Work Id";

}  // namespace

void TaggerTagLib::ClearTags(Song &song) {

  song.set_title(QString());
  song.set_titlesort(QString());
  song.set_artist(QString());
  song.set_artistsort(QString());
  song.set_album(QString());
  song.set_albumsort(QString());
  song.set_albumartist(QString());
  song.set_albumartistsort(QString());
  song.set_composer(QString());
  song.set_composersort(QString());
  song.set_performer(QString());
  song.set_performersort(QString());
  song.set_grouping(QString());
  song.set_genre(QString());
  song.set_comment(QString());
  song.set_track(-1);
  song.set_disc(-1);
  song.set_year(-1);
  song.set_originalyear(-1);
  song.set_compilation(false);
  song.set_bpm(-1);
  song.set_mood(QString());
  song.set_initial_key(QString());
  song.set_art_embedded(false);
  song.set_id3v2_version(0);

  song.set_acoustid_id(QString());
  song.set_acoustid_fingerprint(QString());
  song.set_musicbrainz_album_artist_id(QString());
  song.set_musicbrainz_artist_id(QString());
  song.set_musicbrainz_original_artist_id(QString());
  song.set_musicbrainz_album_id(QString());
  song.set_musicbrainz_original_album_id(QString());
  song.set_musicbrainz_recording_id(QString());
  song.set_musicbrainz_track_id(QString());
  song.set_musicbrainz_disc_id(QString());
  song.set_musicbrainz_release_group_id(QString());
  song.set_musicbrainz_work_id(QString());

  if (song.lyrics_storage_type() == Song::StorageType::Tag) {
    song.set_lyrics(QString());
    song.set_lyrics_storage_type(Song::StorageType::None);
  }
  if (song.synced_lyrics_storage_type() == Song::StorageType::Tag) {
    song.set_synced_lyrics(QString());
    song.set_synced_lyrics_storage_type(Song::StorageType::None);
  }

}

// A song without a compilation tag is a compilation when the artist or album artist is various artists.
bool TaggerTagLib::IsVariousArtists(const Song &song) {

  return song.artist().compare("various artists"_L1, Qt::CaseInsensitive) == 0 || song.albumartist().compare("various artists"_L1, Qt::CaseInsensitive) == 0;

}

// Returns the compilation value to write, or an empty string to remove it.
// A song which is not a compilation gets "0" when the file already has a compilation value, or when the song would be read as a compilation without it because of the artist.
QString TaggerTagLib::CompilationValue(const Song &song, const bool has_compilation) {

  if (song.compilation()) return u"1"_s;
  if (has_compilation || IsVariousArtists(song)) return u"0"_s;
  return QString();

}

// Returns the total of a track or disc number with a total, like "12" for "3/12", or an empty string when there's no total.
QString TaggerTagLib::NumberTotal(const QString &value) {

  const qsizetype separator = value.indexOf(u'/');
  if (separator == -1) return QString();

  return value.mid(separator + 1).trimmed();

}

// Returns the track or disc number with the total of the previous value, since the total is not stored in the song, so saving the tags doesn't remove it.
QString TaggerTagLib::NumberWithTotal(const int number, const QString &previous_value) {

  if (number <= 0) return QString();

  const QString total = NumberTotal(previous_value);
  if (total.isEmpty()) return QString::number(number);

  return QString::number(number) + u'/' + total;

}

// Returns whether the ratings are the same, a rating of 0 or less is no rating.
bool TaggerTagLib::IsSameRating(const float rating1, const float rating2) {
  return (rating1 <= 0.0F && rating2 <= 0.0F) || std::abs(rating1 - rating2) < 0.001F;
}

// Returns whether the FMPS rating read from a file is used, FMPS ratings are between 0 and 1, where 0 is not rated.
// Ratings out of range, like from another scale, or not a number, are ignored.
bool TaggerTagLib::IsValidFMPSRating(const float rating) {
  return rating > 0.0F && rating <= 1.0F;
}

// Returns whether the comments frame has a description, which is not the comment, like the gapless and normalization info of iTunes, and the custom fields of other taggers.
bool TaggerTagLib::IsOtherCommentsFrame(const TagLib::ID3v2::Frame *frame) {

  const TagLib::ID3v2::CommentsFrame *comments_frame = dynamic_cast<const TagLib::ID3v2::CommentsFrame*>(frame);
  return comments_frame && !comments_frame->description().isEmpty();

}

// Returns the comment of the ID3v2 tag, which is the text of the first comments frame without a description.
// Unlike ID3v2::Tag::comment(), the comment is not read from the first comments frame when none is without a description, which has another description, like the frames of iTunes.
TagLib::String TaggerTagLib::ID3v2Comment(const TagLib::ID3v2::Tag *tag) {

  const TagLib::ID3v2::FrameList comments_frames = tag->frameList("COMM");
  for (const TagLib::ID3v2::Frame *frame : comments_frames) {
    const TagLib::ID3v2::CommentsFrame *comments_frame = dynamic_cast<const TagLib::ID3v2::CommentsFrame*>(frame);
    if (comments_frame && comments_frame->description().isEmpty()) return frame->toString();
  }

  return TagLib::String();

}

// Takes the comments frames with a description out of the ID3v2 tag, without deleting them, so they are not removed or changed when the comment is set, TagLib removes all comments frames for an empty comment, and sets the text of the first one when none is without a description.
TagLib::ID3v2::FrameList TaggerTagLib::TakeOtherCommentsFrames(TagLib::ID3v2::Tag *tag) {

  TagLib::ID3v2::FrameList other_comments_frames;
  const TagLib::ID3v2::FrameList comments_frames = tag->frameList("COMM");
  for (TagLib::ID3v2::Frame *frame : comments_frames) {
    if (!IsOtherCommentsFrame(frame)) continue;
    tag->removeFrame(frame, false);
    other_comments_frames.append(frame);
  }

  return other_comments_frames;

}

// Takes all the comments frames out of the ID3v2 tag, without deleting them, so they are not removed or changed when the tags are copied, TagLib removes all comments frames for an empty comment.
TagLib::ID3v2::FrameList TaggerTagLib::TakeCommentsFrames(TagLib::ID3v2::Tag *tag) {

  const TagLib::ID3v2::FrameList comments_frames = tag->frameList("COMM");
  for (TagLib::ID3v2::Frame *frame : comments_frames) {
    tag->removeFrame(frame, false);
  }

  return comments_frames;

}

// Adds the comments frames taken out with TakeOtherCommentsFrames() or TakeCommentsFrames() back to the ID3v2 tag.
void TaggerTagLib::RestoreCommentsFrames(TagLib::ID3v2::Tag *tag, const TagLib::ID3v2::FrameList &comments_frames) {

  for (TagLib::ID3v2::Frame *frame : comments_frames) {
    tag->addFrame(frame);
  }

}

// Returns whether the ID3v1 comment is the data of a comments frame with a description, like the frames of iTunes, TagLib copies the text of the first comments frame to an empty ID3v1 comment when saving.
// TagLib writes the first 28 characters of the text, other taggers can write 30, and the ID3v1 comment is read without the spaces around it, and can have null characters after it, so it's compared with the first 28 and 30 characters without the spaces, not with any start of the text, which would also match a short comment.
bool TaggerTagLib::IsOtherCommentsData(const TagLib::ID3v2::FrameList &comments_frames, const TagLib::String &comment) {

  QString id3v1_comment = TaggerTagLib::TagLibStringToQString(comment);
  const qsizetype null_index = id3v1_comment.indexOf(QChar(u'\0'));
  if (null_index != -1) id3v1_comment.truncate(null_index);
  id3v1_comment = id3v1_comment.trimmed();
  if (id3v1_comment.isEmpty()) return false;

  return std::any_of(comments_frames.begin(), comments_frames.end(), [&id3v1_comment](const TagLib::ID3v2::Frame *frame) {
    if (!IsOtherCommentsFrame(frame)) return false;
    const QString text = TaggerTagLib::TagLibStringToQString(frame->toString());
    return text.left(28).trimmed() == id3v1_comment || text.left(30).trimmed() == id3v1_comment;
  });

}

// Returns the ID3v2 tag of the file, when it has one.
TagLib::ID3v2::Tag *TaggerTagLib::ExistingID3v2Tag(TagLib::File *file) {

  if (TagLib::MPEG::File *file_mpeg = dynamic_cast<TagLib::MPEG::File*>(file)) {
    return file_mpeg->hasID3v2Tag() ? file_mpeg->ID3v2Tag() : nullptr;
  }
  if (TagLib::RIFF::WAV::File *file_wav = dynamic_cast<TagLib::RIFF::WAV::File*>(file)) {
    return file_wav->hasID3v2Tag() ? file_wav->ID3v2Tag() : nullptr;
  }
  if (TagLib::RIFF::AIFF::File *file_aiff = dynamic_cast<TagLib::RIFF::AIFF::File*>(file)) {
    return file_aiff->hasID3v2Tag() ? file_aiff->tag() : nullptr;
  }

  return ID3v2FileTag(file, false);

}

// Returns the ID3v2 tag of DSF, DSDIFF and TrueAudio files, which store the tags in an ID3v2 tag, or nullptr for other files.
// When create is false, nullptr is also returned when the file doesn't have an ID3v2 tag, the tag of a DSF file always exists.
TagLib::ID3v2::Tag *TaggerTagLib::ID3v2FileTag(TagLib::File *file, const bool create) {

#ifdef HAVE_TAGLIB_DSFFILE
  if (TagLib::DSF::File *file_dsf = dynamic_cast<TagLib::DSF::File*>(file)) {
    return file_dsf->tag();
  }
#endif

#ifdef HAVE_TAGLIB_DSDIFFFILE
  if (TagLib::DSDIFF::File *file_dsdiff = dynamic_cast<TagLib::DSDIFF::File*>(file)) {
    return create || file_dsdiff->hasID3v2Tag() ? file_dsdiff->ID3v2Tag(true) : nullptr;
  }
#endif

  if (TagLib::TrueAudio::File *file_trueaudio = dynamic_cast<TagLib::TrueAudio::File*>(file)) {
    return create || file_trueaudio->hasID3v2Tag() ? file_trueaudio->ID3v2Tag(true) : nullptr;
  }

  return nullptr;

}

// Removes all the TXXX frames with the description, like UserTextIdentificationFrame::find() the description is compared case sensitive.
// Only removing the first frame would leave a duplicate frame from another tagger, which is then the first frame and is read instead of the new frame.
void TaggerTagLib::RemoveUserTextFrames(TagLib::ID3v2::Tag *tag, const TagLib::String &description) {

  // The frame list is copied, removeFrame() removes the frame from the list of the tag and deletes it.
  const TagLib::ID3v2::FrameList frames = tag->frameList(kID3v2_UserDefinedTextInformationFrame);
  for (TagLib::ID3v2::Frame *frame : frames) {
    const TagLib::ID3v2::UserTextIdentificationFrame *user_text_frame = dynamic_cast<const TagLib::ID3v2::UserTextIdentificationFrame*>(frame);
    if (user_text_frame && user_text_frame->description() == description) {
      tag->removeFrame(frame);
    }
  }

}

// Sets the MusicBrainz recording ID in the UFID frame, where MusicBrainz Picard and TagLib store it, and where other tools read it.
void TaggerTagLib::SetMusicBrainzRecordingIdUFIDFrame(const QString &recording_id, TagLib::ID3v2::Tag *tag) {

  const TagLib::String owner(kID3v2_MusicBrainz_UFID_Owner);
  const QByteArray identifier = recording_id.toUtf8();
  const TagLib::ByteVector t_identifier(identifier.constData(), static_cast<uint>(identifier.size()));
  if (TagLib::ID3v2::UniqueFileIdentifierFrame *frame = TagLib::ID3v2::UniqueFileIdentifierFrame::findByOwner(tag, owner)) {
    frame->setIdentifier(t_identifier);
  }
  else {
    tag->addFrame(new TagLib::ID3v2::UniqueFileIdentifierFrame(owner, t_identifier));
  }

}

bool TaggerTagLib::IsCoverPicture(const TagLib::ID3v2::AttachedPictureFrame::Type type) {
  return type == TagLib::ID3v2::AttachedPictureFrame::FrontCover || type == TagLib::ID3v2::AttachedPictureFrame::Other;
}

// The pictures which are used as the cover, the other pictures, like the back cover, are kept when the cover is changed or removed.
bool TaggerTagLib::IsCoverPicture(const TagLib::FLAC::Picture::Type type) {
  return type == TagLib::FLAC::Picture::FrontCover || type == TagLib::FLAC::Picture::Other;
}

// Returns copies of the pictures which are not the cover, to add them again after all pictures are removed.
// Single pictures are not removed with XiphComment::removePicture(), its picture list already deletes the picture, so it's deleted twice.
TagLib::List<TagLib::FLAC::Picture*> TaggerTagLib::CopyOtherPictures(const TagLib::List<TagLib::FLAC::Picture*> &pictures) {

  TagLib::List<TagLib::FLAC::Picture*> other_pictures;
  for (const TagLib::FLAC::Picture *picture : pictures) {
    if (!IsCoverPicture(picture->type())) {
      other_pictures.append(new TagLib::FLAC::Picture(picture->render()));
    }
  }

  return other_pictures;

}

// Returns the front cover, or the first picture of type other when there is no front cover, pictures without data are skipped.
const TagLib::FLAC::Picture *TaggerTagLib::CoverPicture(const TagLib::List<TagLib::FLAC::Picture*> &pictures) {

  const TagLib::FLAC::Picture *other_picture = nullptr;
  for (const TagLib::FLAC::Picture *picture : pictures) {
    if (picture->data().isEmpty()) {
      continue;
    }
    if (picture->type() == TagLib::FLAC::Picture::FrontCover) {
      return picture;
    }
    if (picture->type() == TagLib::FLAC::Picture::Other && !other_picture) {
      other_picture = picture;
    }
  }

  return other_picture;

}

namespace {

using PictureList = std::vector<std::unique_ptr<TagLib::FLAC::Picture>>;

// The picture type is a byte in the files, values after the last type of ID3v2 and FLAC are saved as other picture.
TagLib::FLAC::Picture::Type PictureType(const int type) {

  if (type < static_cast<int>(TagLib::FLAC::Picture::Other) || type > static_cast<int>(TagLib::FLAC::Picture::PublisherLogo)) return TagLib::FLAC::Picture::Other;
  return static_cast<TagLib::FLAC::Picture::Type>(type);

}

void AddPicture(PictureList &pictures, const int type, const TagLib::String &mimetype, const TagLib::String &description, const TagLib::ByteVector &data) {

  if (data.isEmpty()) return;

  std::unique_ptr<TagLib::FLAC::Picture> picture = make_unique<TagLib::FLAC::Picture>();
  picture->setType(PictureType(type));
  picture->setDescription(description);
  picture->setData(data);
  // The MIME type "-->" is a link to the picture instead of the picture.
  // Other MIME types are detected, since some formats don't have one, and taggers write wrong ones like "image/jpg" or "PNG".
  TagLib::String picture_mimetype = mimetype;
  if (mimetype != "-->") {
    const QString detected_mimetype = Utilities::MimeTypeFromData(QByteArray(data.data(), static_cast<qsizetype>(data.size())));
    if (detected_mimetype.startsWith("image/"_L1)) {
      picture_mimetype = TaggerTagLib::QStringToTagLibString(detected_mimetype);
    }
  }
  picture->setMimeType(picture_mimetype);
  pictures.push_back(std::move(picture));

}

void AddPictures(PictureList &pictures, const TagLib::List<TagLib::FLAC::Picture*> &flac_pictures) {

  // FLAC files can have the same picture both as a picture block and in the Vorbis comment.
  // The pictures are rendered once, a file with many pictures would be slow to compare otherwise.
  std::vector<TagLib::ByteVector> rendered;
  rendered.reserve(pictures.size() + flac_pictures.size());
  for (const std::unique_ptr<TagLib::FLAC::Picture> &picture : pictures) {
    rendered.push_back(picture->render());
  }
  for (const TagLib::FLAC::Picture *flac_picture : flac_pictures) {
    TagLib::ByteVector data = flac_picture->render();
    if (std::find(rendered.begin(), rendered.end(), data) != rendered.end()) continue;
    pictures.push_back(make_unique<TagLib::FLAC::Picture>(data));
    rendered.push_back(std::move(data));
  }

}

void AddPictures(PictureList &pictures, const TagLib::ID3v2::Tag *tag) {

  if (!tag) return;

  const TagLib::ID3v2::FrameList frames = tag->frameList(kID3v2_CoverArt);
  for (const TagLib::ID3v2::Frame *frame : frames) {
    if (const TagLib::ID3v2::AttachedPictureFrame *picture = dynamic_cast<const TagLib::ID3v2::AttachedPictureFrame*>(frame)) {
      // The picture types of FLAC are those of ID3v2.
      AddPicture(pictures, static_cast<int>(picture->type()), picture->mimeType(), picture->description(), picture->picture());
    }
  }

}

void AddPictures(PictureList &pictures, const TagLib::APE::Tag *tag) {

  if (!tag) return;

  // The names of the picture items, in the order of the FLAC picture types.
  static const QStringList kPictureItems = {
    u"OTHER"_s, u"PNG ICON"_s, u"ICON"_s, u"FRONT"_s, u"BACK"_s, u"LEAFLET"_s, u"MEDIA"_s, u"LEAD ARTIST"_s, u"ARTIST"_s, u"CONDUCTOR"_s, u"BAND"_s,
    u"COMPOSER"_s, u"LYRICIST"_s, u"RECORDING LOCATION"_s, u"DURING RECORDING"_s, u"DURING PERFORMANCE"_s, u"VIDEO CAPTURE"_s, u"FISH"_s, u"ILLUSTRATION"_s, u"BAND LOGOTYPE"_s, u"PUBLISHER LOGOTYPE"_s
  };

  const TagLib::APE::ItemListMap &items = tag->itemListMap();
  for (TagLib::APE::ItemListMap::ConstIterator it = items.begin(); it != items.end(); ++it) {
    const QString key = TaggerTagLib::TagLibStringToQString(it->first).toUpper();
    if (!key.startsWith("COVER ART ("_L1) || !key.endsWith(u')') || it->second.type() != TagLib::APE::Item::Binary) continue;
    const qsizetype type = std::max(static_cast<qsizetype>(0), kPictureItems.indexOf(key.mid(11).chopped(1)));
    // The data is the filename or description, followed by a null character and the picture.
    const TagLib::ByteVector data = it->second.binaryData();
    const int separator = data.find('\0');
    if (separator == -1) continue;
    AddPicture(pictures, static_cast<int>(type), TagLib::String(), TagLib::String(data.mid(0, static_cast<uint>(separator)), TagLib::String::UTF8), data.mid(static_cast<uint>(separator) + 1));
  }

}

// Returns copies of all embedded pictures of the file as FLAC pictures, with their types and descriptions.
PictureList ReadPictures(TagLib::File *file) {

  PictureList pictures;

  if (TagLib::FLAC::File *file_flac = dynamic_cast<TagLib::FLAC::File*>(file)) {
    AddPictures(pictures, file_flac->pictureList());
    if (file_flac->hasXiphComment()) AddPictures(pictures, file_flac->xiphComment()->pictureList());
    if (pictures.empty() && file_flac->hasID3v2Tag()) AddPictures(pictures, file_flac->ID3v2Tag());
  }
  else if (TagLib::Ogg::XiphComment *vorbis_comment = dynamic_cast<TagLib::Ogg::XiphComment*>(file->tag())) {
    AddPictures(pictures, vorbis_comment->pictureList());
  }
  else if (TagLib::MPEG::File *file_mpeg = dynamic_cast<TagLib::MPEG::File*>(file)) {
    if (file_mpeg->hasID3v2Tag()) AddPictures(pictures, file_mpeg->ID3v2Tag());
    if (pictures.empty() && file_mpeg->hasAPETag()) AddPictures(pictures, file_mpeg->APETag());
  }
  else if (TagLib::RIFF::WAV::File *file_wav = dynamic_cast<TagLib::RIFF::WAV::File*>(file)) {
    if (file_wav->hasID3v2Tag()) AddPictures(pictures, file_wav->ID3v2Tag());
  }
  else if (TagLib::RIFF::AIFF::File *file_aiff = dynamic_cast<TagLib::RIFF::AIFF::File*>(file)) {
    if (file_aiff->hasID3v2Tag()) AddPictures(pictures, file_aiff->tag());
  }
  else if (TagLib::WavPack::File *file_wavpack = dynamic_cast<TagLib::WavPack::File*>(file)) {
    if (file_wavpack->hasAPETag()) AddPictures(pictures, file_wavpack->APETag());
  }
  else if (TagLib::APE::File *file_ape = dynamic_cast<TagLib::APE::File*>(file)) {
    if (file_ape->hasAPETag()) AddPictures(pictures, file_ape->APETag());
  }
  else if (TagLib::MPC::File *file_mpc = dynamic_cast<TagLib::MPC::File*>(file)) {
    if (file_mpc->hasAPETag()) AddPictures(pictures, file_mpc->APETag());
  }
  else if (TagLib::MP4::File *file_mp4 = dynamic_cast<TagLib::MP4::File*>(file)) {
    if (file_mp4->tag() && file_mp4->tag()->contains(kMP4_CoverArt)) {
      // MP4 doesn't have picture types, the first picture is the cover.
      const TagLib::MP4::CoverArtList covers = file_mp4->tag()->item(kMP4_CoverArt).toCoverArtList();
      for (const TagLib::MP4::CoverArt &cover : covers) {
        AddPicture(pictures, pictures.empty() ? TagLib::FLAC::Picture::FrontCover : TagLib::FLAC::Picture::Other, TagLib::String(), TagLib::String(), cover.data());
      }
    }
  }
  else if (TagLib::ASF::File *file_asf = dynamic_cast<TagLib::ASF::File*>(file)) {
    if (file_asf->tag() && file_asf->tag()->attributeListMap().contains("WM/Picture")) {
      const TagLib::ASF::AttributeList attributes = file_asf->tag()->attributeListMap()["WM/Picture"];
      for (const TagLib::ASF::Attribute &attribute : attributes) {
        const TagLib::ASF::Picture picture = attribute.toPicture();
        if (!picture.isValid()) continue;
        AddPicture(pictures, static_cast<int>(picture.type()), picture.mimeType(), picture.description(), picture.picture());
      }
    }
  }

  return pictures;

}

// Splits a number with a total, like "3/12", into the two fields which are used in Vorbis comments.
void SplitNumberTotal(QMap<QString, QStringList> &properties, const QString &number_key, const QString &total_key) {

  const QString value = properties.value(number_key).value(0);
  const QString total = TaggerTagLib::NumberTotal(value);
  if (total.isEmpty()) return;

  properties[number_key] = QStringList() << value.left(value.indexOf(u'/')).trimmed();
  if (!properties.contains(total_key)) properties.insert(total_key, QStringList() << total);

}

// Joins a number and a total of Vorbis comments, like TRACKNUMBER and TRACKTOTAL, to "3/12", which MP4 uses.
void JoinNumberTotal(QMap<QString, QStringList> &properties, const QString &number_key, const QStringList &total_keys) {

  QString total;
  for (const QString &total_key : total_keys) {
    const QString value = properties.take(total_key).value(0).trimmed();
    if (total.isEmpty()) total = value;
  }
  const QString number = properties.value(number_key).value(0).trimmed();
  if (number.isEmpty() || total.isEmpty() || number.contains(u'/')) return;

  properties[number_key] = QStringList() << u"%1/%2"_s.arg(number, total);

}

// The frames which WriteFile() restores when the song didn't change them.
const QList<QByteArray> &ID3v2FrameIDsToRestore() {

  static const QList<QByteArray> kFrameIDs = { "TIT2", "TPE1", "TALB", "TCON", "TDRC", "COMM", kID3v2_Composer, kID3v2_ComposerSort, kID3v2_Grouping, kID3v2_Performer, kID3v2_AlbumArtist, kID3v2_AlbumArtistSort, kID3v2_AlbumSort, kID3v2_ArtistSort, kID3v2_TitleSort, kID3v2_UnsychronizedLyrics, kID3v2_SynchronizedLyrics };
  return kFrameIDs;

}

// Returns the ID3v2 tag of a file which WriteFile() saves as ID3v2 tag, or nullptr.
TagLib::ID3v2::Tag *ID3v2TagOfFile(TagLib::File *file) {

  if (TagLib::MPEG::File *file_mpeg = dynamic_cast<TagLib::MPEG::File*>(file)) return file_mpeg->ID3v2Tag();
  if (TagLib::RIFF::WAV::File *file_wav = dynamic_cast<TagLib::RIFF::WAV::File*>(file)) return file_wav->ID3v2Tag();
  if (TagLib::RIFF::AIFF::File *file_aiff = dynamic_cast<TagLib::RIFF::AIFF::File*>(file)) return file_aiff->tag();
  return nullptr;

}

// Returns copies of the frames to restore, as their rendered data, the frames themselves are deleted when they are replaced.
ID3v2FrameData ID3v2FramesToRestore(const TagLib::ID3v2::Tag *tag) {

  // ID3v2::Tag::frameList() would add an empty list for a frame ID which the tag doesn't have, which code reading the frames doesn't expect.
  ID3v2FrameData frames;
  const TagLib::ID3v2::FrameListMap &map = tag->frameListMap();
  for (const QByteArray &id : ID3v2FrameIDsToRestore()) {
    const TagLib::ID3v2::FrameListMap::ConstIterator it = map.find(TagLib::ByteVector(id.constData(), static_cast<uint>(id.size())));
    if (it == map.end()) continue;
    for (const TagLib::ID3v2::Frame *frame : it->second) {
      frames[id] << frame->render();
    }
  }
  return frames;

}

constexpr char kMP4_FreeformPrefix[] = "----:com.apple.iTunes:";

// The names of the freeform items which Strawberry and other taggers use for properties TagLib 1 doesn't know, other properties are saved with their key as name.
// ReplayGain items have lower case names.
const QMap<QString, QString> &MP4FreeformNames() {

  static const QMap<QString, QString> kNames = {
    { u"ACOUSTID_ID"_s, u"Acoustid Id"_s },
    { u"ACOUSTID_FINGERPRINT"_s, u"Acoustid Fingerprint"_s },
    { u"FMPS_PLAYCOUNT"_s, u"FMPS_Playcount"_s },
    { u"FMPS_RATING"_s, u"FMPS_Rating"_s },
    { u"INITIALKEY"_s, u"initialkey"_s },
    { u"MUSICBRAINZ_DISCID"_s, u"MusicBrainz Disc Id"_s },
    { u"MUSICBRAINZ_ORIGINALALBUMID"_s, u"MusicBrainz Original Album Id"_s },
    { u"MUSICBRAINZ_ORIGINALARTISTID"_s, u"MusicBrainz Original Artist Id"_s },
    { u"ORIGINALYEAR"_s, u"ORIGINAL YEAR"_s },
  };
  return kNames;

}

// Returns the property key of a freeform item name without the prefix, or an empty string when it's not a name of a property.
QString MP4FreeformKey(const QString &name) {

  if (name.isEmpty() || name.contains(u':')) return QString();

  const QMap<QString, QString> &names = MP4FreeformNames();
  for (QMap<QString, QString>::const_iterator it = names.constBegin(); it != names.constEnd(); ++it) {
    if (it.value().compare(name, Qt::CaseInsensitive) == 0) return it.key();
  }
  return name.toUpper();

}

QString MP4FreeformName(const QString &key) {

  if (key.startsWith("REPLAYGAIN_"_L1)) return key.toLower();
  return MP4FreeformNames().value(key, key);

}

// Fields whose freeform items have their own names, which TagLib doesn't write itself: TagLib 1 rejects them, TagLib 2 writes them with the upper case key as name.
bool IsNamedMP4FreeformKey(const QString &key) {

  return key.startsWith("REPLAYGAIN_"_L1) || MP4FreeformNames().contains(key);

}

// Saves the properties of an MP4 file, the fields with own freeform item names as items of these names, the others with MP4::File::setProperties().
// Items of these fields which are not in the map are removed, the items are found by name in any case, the name of an existing item is kept.
TagLib::PropertyMap SetMP4Properties(TagLib::MP4::File *file_mp4, TagLib::PropertyMap map) {

  TagLib::MP4::Tag *tag = file_mp4->tag();

  QMap<QString, TagLib::StringList> fields;
  for (TagLib::PropertyMap::ConstIterator it = map.begin(); it != map.end(); ++it) {
    const QString key = TaggerTagLib::TagLibStringToQString(it->first).toUpper();
    if (IsNamedMP4FreeformKey(key)) fields.insert(key, it->second);
  }
  for (const QString &key : fields.keys()) {
    map.erase(TaggerTagLib::QStringToTagLibString(key));
  }

  QMap<QString, TagLib::String> names;
  TagLib::StringList removed_items;
  const TagLib::MP4::ItemMap items = tag->itemMap();
  for (TagLib::MP4::ItemMap::ConstIterator it = items.begin(); it != items.end(); ++it) {
    const QString name = TaggerTagLib::TagLibStringToQString(it->first);
    if (!name.startsWith(QLatin1String(kMP4_FreeformPrefix))) continue;
    const QString key = MP4FreeformKey(name.mid(static_cast<qsizetype>(qstrlen(kMP4_FreeformPrefix))));
    if (!IsNamedMP4FreeformKey(key)) continue;
    if (names.contains(key) || !fields.contains(key)) removed_items.append(it->first);
    else names.insert(key, it->first);
  }
  for (const TagLib::String &name : removed_items) {
    tag->removeItem(name);
  }

  // TagLib 2 removes all properties which are not in the map, also the items of these fields, so they are saved afterwards.
  const TagLib::PropertyMap rejected = file_mp4->setProperties(map);

  for (QMap<QString, TagLib::StringList>::const_iterator it = fields.constBegin(); it != fields.constEnd(); ++it) {
    const TagLib::String name = names.contains(it.key()) ? names.value(it.key()) : TaggerTagLib::QStringToTagLibString(QLatin1String(kMP4_FreeformPrefix) + MP4FreeformName(it.key()));
    tag->setItem(name, TagLib::MP4::Item(it.value()));
  }

  return rejected;

}

// Returns the freeform items which TagLib 1 doesn't read as properties, by their property key.
// TagLib 2 reads all freeform items as properties, then there are none.
QMap<QString, TagLib::String> MP4UnsupportedFreeformItems(TagLib::MP4::File *file_mp4) {

  QMap<QString, TagLib::String> items;
  if (!file_mp4->tag()) return items;

  const TagLib::PropertyMap properties = file_mp4->properties();
  const TagLib::StringList unsupported = properties.unsupportedData();
  for (const TagLib::String &item_name : unsupported) {
    const QString name = TaggerTagLib::TagLibStringToQString(item_name);
    if (!name.startsWith(QLatin1String(kMP4_FreeformPrefix))) continue;
    const QString key = MP4FreeformKey(name.mid(static_cast<qsizetype>(qstrlen(kMP4_FreeformPrefix))));
    if (key.isEmpty() || properties.contains(TaggerTagLib::QStringToTagLibString(key))) continue;
    items.insert(key, item_name);
  }

  return items;

}

// Saves the properties which TagLib 1 rejects for MP4 as freeform items, like other taggers do, and returns the properties which still can't be saved.
// Freeform items of previous_items which are not in the properties are removed.
TagLib::PropertyMap SetMP4FreeformItems(TagLib::MP4::Tag *tag, const TagLib::PropertyMap &rejected, const QMap<QString, TagLib::String> &previous_items) {

  TagLib::PropertyMap still_rejected;
  QMap<QString, TagLib::String> items = previous_items;
  for (TagLib::PropertyMap::ConstIterator it = rejected.begin(); it != rejected.end(); ++it) {
    const QString key = TaggerTagLib::TagLibStringToQString(it->first).toUpper();
    // Keys with a colon, like "LYRICS:ENG" or "PERFORMER:VIOLIN" of ID3v2, would not be read back with the same key.
    if (key.isEmpty() || key.contains(u':')) {
      still_rejected.insert(it->first, it->second);
      continue;
    }
    // An item is saved again with its name, which can have another case than the key.
    const TagLib::String item_name = items.contains(key) ? items.take(key) : TaggerTagLib::QStringToTagLibString(QLatin1String(kMP4_FreeformPrefix) + MP4FreeformName(key));
    tag->setItem(item_name, TagLib::MP4::Item(it->second));
  }

  for (QMap<QString, TagLib::String>::const_iterator it = items.constBegin(); it != items.constEnd(); ++it) {
    if (!IsNamedMP4FreeformKey(it.key())) tag->removeItem(it.value());
  }

  return still_rejected;

}

// Returns the properties of the output with the copied properties, the properties of the output which the input doesn't have are kept, except ReplayGain, R128 gain and lyrics.
TagLib::PropertyMap PropertiesForCopy(const TagLib::PropertyMap &output_properties, const QMap<QString, QStringList> &properties) {

  TagLib::PropertyMap map = output_properties;
  TagLib::StringList removed_keys;
  for (TagLib::PropertyMap::ConstIterator it = map.begin(); it != map.end(); ++it) {
    const QString key = TaggerTagLib::TagLibStringToQString(it->first).toUpper();
    if (key.startsWith("REPLAYGAIN_"_L1) || key.startsWith("R128_"_L1) || key == QLatin1String(kVorbisComment_Lyrics) || key == QLatin1String(kVorbisComment_UnsyncedLyrics) || key == QLatin1String(kVorbisComment_SyncedLyrics)) {
      removed_keys.append(it->first);
    }
  }
  for (const TagLib::String &key : removed_keys) {
    map.erase(key);
  }

  for (QMap<QString, QStringList>::const_iterator it = properties.constBegin(); it != properties.constEnd(); ++it) {
    TagLib::StringList values;
    for (const QString &value : it.value()) {
      if (!value.isEmpty()) values.append(TaggerTagLib::QStringToTagLibString(value));
    }
    if (values.isEmpty()) continue;
    map.replace(TaggerTagLib::QStringToTagLibString(it.key()), values);
  }

  return map;

}

// RFC 7845 has its own gain tags for Opus, with another reference loudness, and Opus files should not have ReplayGain tags.
// There are no tags for the peaks, since peaks are different for each decoder of a lossy codec.
void ConvertReplayGainToR128Gain(QMap<QString, QStringList> &properties, const bool r128_input) {

  const QString reference_loudness = properties.value(u"REPLAYGAIN_REFERENCE_LOUDNESS"_s).value(0);
  const auto convert_gain = [&properties, &reference_loudness, r128_input](const char *r128_key, const QString &replaygain_key) {
    const std::optional<int> r128_gain = Utilities::ParseR128Gain(properties.value(QLatin1String(r128_key)).value(0));
    const std::optional<int> replaygain = Utilities::ReplayGainToR128Gain(properties.value(replaygain_key).value(0), reference_loudness);
    const std::optional<int> gain = r128_input || !replaygain ? (r128_gain ? r128_gain : replaygain) : replaygain;
    properties.remove(QLatin1String(r128_key));
    if (gain) properties.insert(QLatin1String(r128_key), QStringList() << QString::number(*gain));
  };
  convert_gain(kVorbisComment_R128_Track_Gain, u"REPLAYGAIN_TRACK_GAIN"_s);
  convert_gain(kVorbisComment_R128_Album_Gain, u"REPLAYGAIN_ALBUM_GAIN"_s);
  properties.removeIf([](const QMap<QString, QStringList>::iterator it) { return it.key().startsWith("REPLAYGAIN_"_L1); });

}

// The R128 gain tags of Opus are converted to ReplayGain for other formats, which don't have R128 gain tags.
void ConvertR128GainToReplayGain(QMap<QString, QStringList> &properties, const bool r128_input) {

  bool converted = false;
  const auto convert_gain = [&properties, &converted, r128_input](const char *r128_key, const QString &replaygain_key) {
    const std::optional<int> r128_gain = Utilities::ParseR128Gain(properties.take(QLatin1String(r128_key)).value(0));
    if (!r128_gain) return;
    // The R128 gain of an Opus input wins, other formats have the ReplayGain tags, the R128 gain is used only when they are missing.
    if (!r128_input && Utilities::ParseReplayGainValue(properties.value(replaygain_key).value(0))) return;
    properties.insert(replaygain_key, QStringList() << QString::asprintf("%+.2f dB", Utilities::R128GainToReplayGain(*r128_gain)));
    converted = true;
  };
  convert_gain(kVorbisComment_R128_Track_Gain, u"REPLAYGAIN_TRACK_GAIN"_s);
  convert_gain(kVorbisComment_R128_Album_Gain, u"REPLAYGAIN_ALBUM_GAIN"_s);
  // The converted gains are relative to the reference of ReplayGain 2.0.
  if (converted) properties.remove(u"REPLAYGAIN_REFERENCE_LOUDNESS"_s);

}

TagLib::MP4::CoverArt::Format MP4CoverArtFormat(const TagLib::String &mimetype) {

  if (mimetype == "image/jpeg") return TagLib::MP4::CoverArt::JPEG;
  if (mimetype == "image/png") return TagLib::MP4::CoverArt::PNG;
  if (mimetype == "image/bmp") return TagLib::MP4::CoverArt::BMP;
  if (mimetype == "image/gif") return TagLib::MP4::CoverArt::GIF;
  return TagLib::MP4::CoverArt::Unknown;

}

}  // namespace

// Sets the text of an MP4 item, or removes the item when the text is empty, since an empty item is written as an empty atom.
void TaggerTagLib::SetMP4TextItem(TagLib::MP4::Tag *tag, const char *key, const QString &text) {

  if (text.isEmpty()) {
    tag->removeItem(key);
  }
  else {
    tag->setItem(key, TagLib::StringList(TaggerTagLib::QStringToTagLibString(text)));
  }

}

// Returns the text of the ASF disc, which can include the number of discs, like "1/2".
// It's normally text, but some taggers write it as a number.
// Returns the first value of the attribute as a string, or nothing when the file doesn't have the attribute.
std::optional<TagLib::String> TaggerTagLib::ASFAttribute(const TagLib::ASF::AttributeListMap &attributes_map, const char *attribute) {

  if (!attributes_map.contains(attribute)) return std::nullopt;

  const TagLib::ASF::AttributeList &attributes = attributes_map[attribute];
  if (attributes.isEmpty()) return std::nullopt;

  return attributes.front().toString();

}

QString TaggerTagLib::ASFDiscText(const TagLib::ASF::AttributeListMap &attributes_map) {

  if (!attributes_map.contains(kASF_Disc)) return QString();

  const TagLib::ASF::AttributeList &attributes = attributes_map[kASF_Disc];
  if (attributes.isEmpty()) return QString();

  const TagLib::ASF::Attribute &attribute = attributes.front();
  if (attribute.type() == TagLib::ASF::Attribute::UnicodeType) {
    return TaggerTagLib::TagLibStringToQString(attribute.toString()).trimmed();
  }
  if (attribute.type() == TagLib::ASF::Attribute::DWordType) {
    return QString::number(attribute.toUInt());
  }

  return QString();

}

// Returns the ASF original year, from the original release time, which can be a date, or the original release year, or no value when neither is set.
std::optional<int> TaggerTagLib::ASFOriginalYear(const TagLib::ASF::AttributeListMap &attributes_map) {

  const char *attribute_name = attributes_map.contains(kASF_OriginalDate) ? kASF_OriginalDate : kASF_OriginalYear;
  if (!attributes_map.contains(attribute_name)) return std::nullopt;

  const TagLib::ASF::AttributeList &attributes = attributes_map[attribute_name];
  if (attributes.isEmpty()) return std::nullopt;

  return TaggerTagLib::TagLibStringToQString(attributes.front().toString()).left(4).toInt();

}

namespace {

// The text of an INFO tag of a WAV file has no defined encoding. TagLib only reads UTF-8, other text would be lost.
// Text which is not valid UTF-8 is read as Windows-1252, which most programs on Windows write, the text is always written as UTF-8.
class InfoStringHandler : public TagLib::RIFF::Info::StringHandler {
 public:
  TagLib::String parse(const TagLib::ByteVector &data) const override {
    QByteArray text(data.data(), static_cast<qsizetype>(data.size()));
    const qsizetype null_index = text.indexOf('\0');
    if (null_index != -1) text.truncate(null_index);
    QStringDecoder decoder(QStringDecoder::Utf8);
    QString result = decoder(text);
    if (decoder.hasError()) {
      // The characters 0x80 to 0x9F, which are different from Latin-1, the five undefined ones are kept.
      static constexpr char16_t kWindows1252[] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
        0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178
      };
      result = QString::fromLatin1(text);
      for (QChar &c : result) {
        if (c.unicode() >= 0x80 && c.unicode() <= 0x9F) c = QChar(kWindows1252[c.unicode() - 0x80]);
      }
    }
    return TaggerTagLib::QStringToTagLibString(result);
  }
};

}  // namespace

TaggerTagLib::TaggerTagLib() : factory_(new TagLibFileRefFactory) {

  // TagLib keeps the pointer, and has one handler for all files, so it's set once and never deleted.
  static const InfoStringHandler *info_string_handler = []() {
    const InfoStringHandler *handler = new InfoStringHandler;
    TagLib::RIFF::Info::Tag::setStringHandler(handler);
    return handler;
  }();
  Q_UNUSED(info_string_handler)

}

TaggerTagLib::~TaggerTagLib() {
  delete factory_;
}

TaggerResult TaggerTagLib::IsMediaFile(const QString &filename) const {

  qLog(Debug) << "Checking for valid file" << filename;

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadOnlyStream(filename));
  ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  return fileref &&
         !fileref->isNull() &&
         fileref->file() &&
         fileref->tag() ? TaggerResult::ErrorCode::Success : TaggerResult::ErrorCode::Unsupported;

}

Song::FileType TaggerTagLib::GuessFileType(TagLib::FileRef *fileref) {

  if (dynamic_cast<TagLib::RIFF::WAV::File*>(fileref->file())) return Song::FileType::WAV;
  if (dynamic_cast<TagLib::FLAC::File*>(fileref->file())) return Song::FileType::FLAC;
  if (dynamic_cast<TagLib::WavPack::File*>(fileref->file())) return Song::FileType::WavPack;
  if (dynamic_cast<TagLib::Ogg::FLAC::File*>(fileref->file())) return Song::FileType::OggFlac;
  if (dynamic_cast<TagLib::Ogg::Vorbis::File*>(fileref->file())) return Song::FileType::OggVorbis;
  if (dynamic_cast<TagLib::Ogg::Opus::File*>(fileref->file())) return Song::FileType::OggOpus;
  if (dynamic_cast<TagLib::Ogg::Speex::File*>(fileref->file())) return Song::FileType::OggSpeex;
  if (dynamic_cast<TagLib::MPEG::File*>(fileref->file())) return Song::FileType::MPEG;
  if (dynamic_cast<TagLib::MP4::File*>(fileref->file())) return Song::FileType::MP4;
  if (dynamic_cast<TagLib::ASF::File*>(fileref->file())) return Song::FileType::ASF;
  if (dynamic_cast<TagLib::RIFF::AIFF::File*>(fileref->file())) return Song::FileType::AIFF;
  if (dynamic_cast<TagLib::MPC::File*>(fileref->file())) return Song::FileType::MPC;
  if (dynamic_cast<TagLib::TrueAudio::File*>(fileref->file())) return Song::FileType::TrueAudio;
  if (dynamic_cast<TagLib::APE::File*>(fileref->file())) return Song::FileType::APE;
  if (dynamic_cast<TagLib::Mod::File*>(fileref->file())) return Song::FileType::MOD;
  if (dynamic_cast<TagLib::S3M::File*>(fileref->file())) return Song::FileType::S3M;
  if (dynamic_cast<TagLib::XM::File*>(fileref->file())) return Song::FileType::XM;
  if (dynamic_cast<TagLib::IT::File*>(fileref->file())) return Song::FileType::IT;
#ifdef HAVE_TAGLIB_DSFFILE
  if (dynamic_cast<TagLib::DSF::File*>(fileref->file())) return Song::FileType::DSF;
#endif
#ifdef HAVE_TAGLIB_DSDIFFFILE
  if (dynamic_cast<TagLib::DSDIFF::File*>(fileref->file())) return Song::FileType::DSDIFF;
#endif

  return Song::FileType::Unknown;

}

// Returns the ID3v2 version to save, by default the version of the existing tag, so saving a tag doesn't convert ID3v2.3 tags to ID3v2.4, which older players can't read.
TagLib::ID3v2::Version TaggerTagLib::ID3v2VersionToSave(const TagLib::ID3v2::Tag *tag, const TagID3v2Version tag_id3v2_version) {

  switch (tag_id3v2_version) {
    case TagID3v2Version::V3:
      return TagLib::ID3v2::v3;
    case TagID3v2Version::V4:
      return TagLib::ID3v2::v4;
    case TagID3v2Version::Default:
      break;
  }

  // TagLib can't write ID3v2.2, so those are saved as ID3v2.4.
  if (tag && tag->header() && tag->header()->majorVersion() == 3) {
    return TagLib::ID3v2::v3;
  }

  return TagLib::ID3v2::v4;

}

// Saves the file, with the given ID3v2 version for files with ID3v2 tags.
// TagLib writes the first value of an attribute to the extended content description and the others to the metadata library, which is in the header extension, and reads them in the order of these objects in the file.
// When the header extension is first, the first value would be the last one after saving, so the values are set in the order which is read as the current order.
void TaggerTagLib::KeepASFValueOrder(TagLib::ASF::File *file) {

  if (!file->tag()) return;

  const TagLib::ByteVector header_extension_guid("\xB5\x03\xBF\x5F\x2E\xA9\xCF\x11\x8E\xE3\x00\xC0\x0C\x20\x53\x65", 16);
  const TagLib::ByteVector extended_content_description_guid("\x40\xA4\xD0\xD2\x07\xE3\xD2\x11\x97\xF0\x00\xA0\xC9\x5E\xA8\x50", 16);

  // The header has its GUID and size, the number of objects and two reserved bytes, the objects start with their GUID and size.
  file->seek(24);
  const TagLib::ByteVector count_data = file->readBlock(4);
  if (count_data.size() != 4) return;
  const uint count = count_data.toUInt(false);
  bool header_extension_first = false;
  qint64 position = 30;
  for (uint i = 0; i < count; ++i) {
    file->seek(static_cast<TagLibOffsetType>(position));
    const TagLib::ByteVector object = file->readBlock(24);
    if (object.size() != 24) break;
    const TagLib::ByteVector guid = object.mid(0, 16);
    if (guid == extended_content_description_guid) break;
    if (guid == header_extension_guid) {
      // A missing extended content description is added at the end.
      header_extension_first = true;
      break;
    }
    const qint64 size = object.mid(16, 8).toLongLong(false);
    if (size < 24 || size > file->length() - position) break;
    position += size;
  }
  if (!header_extension_first) return;

  TagLib::ASF::AttributeListMap &attributes_map = file->tag()->attributeListMap();
  for (TagLib::ASF::AttributeListMap::Iterator it = attributes_map.begin(); it != attributes_map.end(); ++it) {
    TagLib::ASF::AttributeList &attributes = it->second;
    if (attributes.size() < 2) continue;
    // Only plain values are written to the extended content description.
    const bool plain = std::all_of(attributes.begin(), attributes.end(), [](const TagLib::ASF::Attribute &attribute) {
      return attribute.type() != TagLib::ASF::Attribute::GuidType && attribute.dataSize() <= 65535 && attribute.language() == 0 && attribute.stream() == 0;
    });
    if (!plain) continue;
    const TagLib::ASF::Attribute last = attributes.back();
    TagLib::ASF::AttributeList::Iterator last_it = attributes.end();
    --last_it;
    attributes.erase(last_it);
    attributes.prepend(last);
  }

}

namespace {

// Whether the tag which was read from the saved file is the tag which was written.
bool IsSavedID3v2Tag(const TagLib::ID3v2::Tag *tag, const TagLib::ID3v2::Tag *saved_tag) {

  if (!tag || tag->isEmpty()) return true;
  if (!saved_tag) return false;
  return tag->title().stripWhiteSpace() == saved_tag->title().stripWhiteSpace() &&
         tag->artist().stripWhiteSpace() == saved_tag->artist().stripWhiteSpace() &&
         tag->album().stripWhiteSpace() == saved_tag->album().stripWhiteSpace();

}

// TagLib returns success when saving WAV and AIFF files without any valid chunk, but writes nothing to them, so the tags are read from the file again.
bool IsSaved(TagLib::IOStream *stream, TagLib::RIFF::WAV::File *file) {

  stream->seek(0);
  TagLib::RIFF::WAV::File saved_file(stream, false);
  if (!saved_file.isValid() || !IsSavedID3v2Tag(file->ID3v2Tag(), saved_file.hasID3v2Tag() ? saved_file.ID3v2Tag() : nullptr)) return false;

  return !file->InfoTag() || file->InfoTag()->isEmpty() || saved_file.hasInfoTag();

}

bool IsSaved(TagLib::IOStream *stream, TagLib::RIFF::AIFF::File *file) {

  stream->seek(0);
  TagLib::RIFF::AIFF::File saved_file(stream, false);
  return saved_file.isValid() && IsSavedID3v2Tag(file->tag(), saved_file.hasID3v2Tag() ? saved_file.tag() : nullptr);

}

}  // namespace

bool TaggerTagLib::SaveFile(TagLib::IOStream *stream, TagLib::FileRef *fileref, const TagID3v2Version tag_id3v2_version) {

  if (TagLib::ASF::File *file_asf = dynamic_cast<TagLib::ASF::File*>(fileref->file())) {
    KeepASFValueOrder(file_asf);
    return file_asf->save();
  }

  if (TagLib::MPEG::File *file_mpeg = dynamic_cast<TagLib::MPEG::File*>(fileref->file())) {
    // The tags are duplicated here like TagLib does when saving, except for the comment, which TagLib reads from the comments frames with a description, like the frames of iTunes, when the ID3v2 tag has no comment.
    // The comments frames are taken out while the ID3v1 tag is copied, TagLib would remove all of them for an empty comment, and the comment it copies is not kept.
    if (TagLib::ID3v1::Tag *id3v1_tag = file_mpeg->ID3v1Tag()) {
      TagLib::ID3v2::Tag *id3v2_tag = file_mpeg->ID3v2Tag(true);
      const TagLib::ID3v2::FrameList comments_frames = TakeCommentsFrames(id3v2_tag);
      TagLib::Tag::duplicate(id3v1_tag, id3v2_tag, false);
      id3v2_tag->removeFrames("COMM");
      RestoreCommentsFrames(id3v2_tag, comments_frames);
      // The ID3v1 comment is copied when the ID3v2 tag has no comment other than the frames with a description, and the APE tag has no comment, which is read before the ID3v1 comment.
      // The ID3v1 comment is not copied when it's the data of a frame with a description, which TagLib copied to it when saving.
      const bool ape_comment = file_mpeg->hasAPETag() && !file_mpeg->APETag()->comment().isEmpty();
      if (ID3v2Comment(id3v2_tag).isEmpty() && !ape_comment && !id3v1_tag->comment().isEmpty() && !IsOtherCommentsData(comments_frames, id3v1_tag->comment())) {
        const TagLib::ID3v2::FrameList other_comments_frames = TakeOtherCommentsFrames(id3v2_tag);
        id3v2_tag->setComment(id3v1_tag->comment());
        RestoreCommentsFrames(id3v2_tag, other_comments_frames);
      }
    }
    if (TagLib::ID3v2::Tag *id3v2_tag = file_mpeg->ID3v2Tag()) {
      TagLib::ID3v1::Tag *id3v1_tag = file_mpeg->ID3v1Tag(true);
      const bool id3v1_comment_empty = id3v1_tag->comment().isEmpty();
      TagLib::Tag::duplicate(id3v2_tag, id3v1_tag, false);
      if (id3v1_comment_empty) {
        id3v1_tag->setComment(ID3v2Comment(id3v2_tag));
      }
    }
    return file_mpeg->save(TagLib::MPEG::File::AllTags, TagLib::File::StripOthers, ID3v2VersionToSave(file_mpeg->hasID3v2Tag() ? file_mpeg->ID3v2Tag() : nullptr, tag_id3v2_version), TagLib::File::DoNotDuplicate);
  }

  if (TagLib::RIFF::WAV::File *file_wav = dynamic_cast<TagLib::RIFF::WAV::File*>(fileref->file())) {
    return file_wav->save(TagLib::RIFF::WAV::File::AllTags, TagLib::File::StripOthers, ID3v2VersionToSave(file_wav->hasID3v2Tag() ? file_wav->ID3v2Tag() : nullptr, tag_id3v2_version)) && IsSaved(stream, file_wav);
  }

  if (TagLib::RIFF::AIFF::File *file_aiff = dynamic_cast<TagLib::RIFF::AIFF::File*>(fileref->file())) {
    return file_aiff->save(ID3v2VersionToSave(file_aiff->hasID3v2Tag() ? file_aiff->tag() : nullptr, tag_id3v2_version)) && IsSaved(stream, file_aiff);
  }

#ifdef HAVE_TAGLIB_DSFFILE
  if (TagLib::DSF::File *file_dsf = dynamic_cast<TagLib::DSF::File*>(fileref->file())) {
    // The tag of a DSF file is always an ID3v2 tag, a new tag has the header of an ID3v2.4 tag.
    return file_dsf->save(ID3v2VersionToSave(file_dsf->tag(), tag_id3v2_version));
  }
#endif

#ifdef HAVE_TAGLIB_DSDIFFFILE
  if (TagLib::DSDIFF::File *file_dsdiff = dynamic_cast<TagLib::DSDIFF::File*>(fileref->file())) {
    return file_dsdiff->save(TagLib::DSDIFF::File::AllTags, TagLib::File::StripOthers, ID3v2VersionToSave(file_dsdiff->hasID3v2Tag() ? file_dsdiff->ID3v2Tag() : nullptr, tag_id3v2_version));
  }
#endif

  // TagLib can't save TrueAudio files with ID3v2.3 tags, they are saved with ID3v2.4.
  return fileref->save();

}

bool TaggerTagLib::PlainLyricsInLyricsField(TagLib::File *file) {

  return dynamic_cast<TagLib::Ogg::Opus::File*>(file) || dynamic_cast<TagLib::FLAC::File*>(file) || dynamic_cast<TagLib::Ogg::Vorbis::File*>(file);

}

// Closes the stream after the file is saved, returns false when writing the file failed, TagLib returns success when saving even when the writes failed.
bool TaggerTagLib::CloseWriteStream(TagLib::IOStream *stream) {

  if (TaggerFileStream *file_stream = dynamic_cast<TaggerFileStream*>(stream)) {
    return file_stream->Close();
  }

  return true;

}

TaggerResult TaggerTagLib::Read(const SharedPtr<TagLib::FileRef> &fileref, Song &song) const {

  song.set_filetype(GuessFileType(&*fileref));

  if (fileref->audioProperties()) {
    song.set_bitrate(fileref->audioProperties()->bitrate());
    song.set_samplerate(fileref->audioProperties()->sampleRate());
    song.set_length_nanosec(fileref->audioProperties()->lengthInMilliseconds() * kNsecPerMsec);
  }

  TagLib::Tag *tag = fileref->tag();
  if (tag) {
    song.set_title(tag->title());
    song.set_artist(tag->artist());  // TPE1
    song.set_album(tag->album());
    song.set_genre(tag->genre());
    song.set_year(static_cast<int>(tag->year()));
    song.set_track(static_cast<int>(tag->track()));
    song.set_comment(tag->comment());
    song.set_valid(true);
  }

  QString disc;
  QString compilation;

  // Handle all the files which have VorbisComments (Ogg, OPUS, ...) in the same way;
  // apart, so we keep specific behavior for some formats by adding another "else if" block below.
  if (TagLib::Ogg::XiphComment *vorbis_comment = dynamic_cast<TagLib::Ogg::XiphComment*>(fileref->file()->tag())) {
    ParseVorbisComments(vorbis_comment->fieldListMap(), disc, compilation, song);
    if (song.url().isLocalFile() && CoverPicture(vorbis_comment->pictureList())) {
      song.set_art_embedded(true);
    }
  }

  if (TagLib::FLAC::File *file_flac = dynamic_cast<TagLib::FLAC::File*>(fileref->file())) {
    song.set_bitdepth(file_flac->audioProperties()->bitsPerSample());
    if (file_flac->xiphComment()) {
      ParseVorbisComments(file_flac->xiphComment()->fieldListMap(), disc, compilation, song);
    }
    // The cover can be a picture of the FLAC file, or a picture in the Vorbis comment, which TagLib reads from METADATA_BLOCK_PICTURE and COVERART fields.
    if (song.url().isLocalFile() && (CoverPicture(file_flac->pictureList()) || (file_flac->xiphComment() && CoverPicture(file_flac->xiphComment()->pictureList())))) {
      song.set_art_embedded(true);
    }
    if (tag) {
      song.set_comment(tag->comment());
    }
  }

  else if (TagLib::WavPack::File *file_wavpack = dynamic_cast<TagLib::WavPack::File*>(fileref->file())) {
    song.set_bitdepth(file_wavpack->audioProperties()->bitsPerSample());
    if (file_wavpack->APETag()) {
      ParseAPETags(file_wavpack->APETag()->itemListMap(), disc, compilation, song);
    }
    if (tag) {
      song.set_comment(tag->comment());
    }
  }

  else if (TagLib::APE::File *file_ape = dynamic_cast<TagLib::APE::File*>(fileref->file())) {
    song.set_bitdepth(file_ape->audioProperties()->bitsPerSample());
    if (file_ape->APETag()) {
      ParseAPETags(file_ape->APETag()->itemListMap(), disc, compilation, song);
    }
    if (tag) {
      song.set_comment(tag->comment());
    }
  }

  else if (TagLib::MPEG::File *file_mpeg = dynamic_cast<TagLib::MPEG::File*>(fileref->file())) {
    if (file_mpeg->hasID3v2Tag()) {
      ParseID3v2Tags(file_mpeg->ID3v2Tag(), disc, compilation, song);
    }
    // The comment is read from the APE tag and then the ID3v1 tag when the ID3v2 tag only has comments frames with a description, like TagLib does when the ID3v2 tag has no comment.
    if (song.comment().isEmpty() && file_mpeg->hasAPETag()) {
      song.set_comment(file_mpeg->APETag()->comment());
    }
    // An ID3v1 comment which is the data of a frame with a description, copied by TagLib when saving, is not used, TagLib already read it as the comment when the first frame with a description is empty.
    if (TagLib::ID3v1::Tag *id3v1_tag = file_mpeg->ID3v1Tag()) {
      const QString id3v1_comment = TagLibStringToQString(id3v1_tag->comment());
      if (file_mpeg->hasID3v2Tag() && IsOtherCommentsData(file_mpeg->ID3v2Tag()->frameList("COMM"), id3v1_tag->comment())) {
        if (song.comment() == id3v1_comment && ID3v2Comment(file_mpeg->ID3v2Tag()).isEmpty()) {
          song.set_comment(QString());
        }
      }
      else if (song.comment().isEmpty()) {
        song.set_comment(id3v1_comment);
      }
    }
  }

  else if (TagLib::MP4::File *file_mp4 = dynamic_cast<TagLib::MP4::File*>(fileref->file())) {
    song.set_bitdepth(file_mp4->audioProperties()->bitsPerSample());
    if (file_mp4->tag()) {
      ParseMP4Tags(file_mp4->tag(), disc, compilation, song);
    }
  }

  else if (TagLib::ASF::File *file_asf = dynamic_cast<TagLib::ASF::File*>(fileref->file())) {
    song.set_bitdepth(file_asf->audioProperties()->bitsPerSample());
    if (file_asf->tag()) {
      song.set_comment(file_asf->tag()->comment());
      ParseASFTags(file_asf->tag(), disc, compilation, song);
    }
  }

  else if (TagLib::MPC::File *file_mpc = dynamic_cast<TagLib::MPC::File*>(fileref->file())) {
    if (file_mpc->APETag()) {
      ParseAPETags(file_mpc->APETag()->itemListMap(), disc, compilation, song);
    }
    if (tag) {
      song.set_comment(tag->comment());
    }
  }

  else if (TagLib::RIFF::WAV::File *file_wav = dynamic_cast<TagLib::RIFF::WAV::File*>(fileref->file())) {
    if (file_wav->hasID3v2Tag()) {
      ParseID3v2Tags(file_wav->ID3v2Tag(), disc, compilation, song);
    }
    // The values which the ID3v2 tag doesn't have are read from the INFO tag, the tag of a WAV file is only its ID3v2 tag with TagLib 1.
    // The comment is also read from the INFO tag when the ID3v2 tag only has comments frames with a description, like TagLib does when the ID3v2 tag has no comment.
    if (file_wav->hasInfoTag()) {
      const TagLib::RIFF::Info::Tag *info_tag = file_wav->InfoTag();
      if (song.title().isEmpty()) song.set_title(info_tag->title());
      if (song.artist().isEmpty()) song.set_artist(info_tag->artist());
      if (song.album().isEmpty()) song.set_album(info_tag->album());
      if (song.genre().isEmpty()) song.set_genre(info_tag->genre());
      if (song.comment().isEmpty()) song.set_comment(info_tag->comment());
      if (song.year() <= 0) song.set_year(static_cast<int>(info_tag->year()));
      if (song.track() <= 0) song.set_track(static_cast<int>(info_tag->track()));
    }
  }

  else if (TagLib::RIFF::AIFF::File *file_aiff = dynamic_cast<TagLib::RIFF::AIFF::File*>(fileref->file())) {
    if (file_aiff->hasID3v2Tag()) {
      ParseID3v2Tags(file_aiff->tag(), disc, compilation, song);
    }
  }

  else if (TagLib::ID3v2::Tag *file_id3v2_tag = ID3v2FileTag(fileref->file(), false)) {
    ParseID3v2Tags(file_id3v2_tag, disc, compilation, song);
  }

  else if (tag) {
    song.set_comment(tag->comment());
  }

  if (!disc.isEmpty()) {
    const qint64 i = disc.indexOf(u'/');
    if (i != -1) {
      // disc.right( i ).toInt() is total number of discs, we don't use this at the moment
      song.set_disc(disc.left(i).toInt());
    }
    else {
      song.set_disc(disc.toInt());
    }
  }

  if (compilation.isEmpty()) {
    // Compilation wasn't set, but if the artist is VA assume it's a compilation
    if (IsVariousArtists(song)) {
      song.set_compilation(true);
    }
  }
  else {
    song.set_compilation(compilation.toInt() == 1);
  }


  // Set integer fields to -1 if they're not valid

  if (song.track() <= 0) { song.set_track(-1); }
  if (song.disc() <= 0) { song.set_disc(-1); }
  if (song.year() <= 0) { song.set_year(-1); }
  if (song.originalyear() <= 0) { song.set_originalyear(-1); }
  if (song.samplerate() <= 0) { song.set_samplerate(-1); }
  if (song.bitdepth() <= 0) { song.set_bitdepth(-1); }
  if (song.bitrate() <= 0) { song.set_bitrate(-1); }
  if (song.lastplayed() <= 0) { song.set_lastplayed(-1); }

  if (song.filetype() == Song::FileType::Unknown) {
    return TaggerResult::ErrorCode::Unsupported;
  }

  return TaggerResult::ErrorCode::Success;

}

TaggerResult TaggerTagLib::ReadFile(const QString &filename, Song &song) const {

  return ReadFile(filename, song, nullptr);

}

TaggerResult TaggerTagLib::ReadFile(const QString &filename, Song &song, QMap<QString, QStringList> *properties) const {

  if (properties) properties->clear();

  if (filename.isEmpty()) {
    return TaggerResult::ErrorCode::FilenameMissing;
  }

  qLog(Debug) << "Reading tags from file" << filename;

  const QFileInfo fileinfo(filename);
  if (!fileinfo.exists()) {
    qLog(Error) << "File" << filename << "does not exist";
    return TaggerResult::ErrorCode::FileDoesNotExist;
  }

  if (song.source() == Song::Source::Unknown) song.set_source(Song::Source::LocalFile);

  ClearTags(song);

  const QUrl url = QUrl::fromLocalFile(filename);
  song.set_basefilename(fileinfo.fileName());
  song.set_url(url);
  song.set_filesize(fileinfo.size());
  song.set_mtime(fileinfo.lastModified().isValid() ? std::max(fileinfo.lastModified().toSecsSinceEpoch(), 0LL) : 0LL);
  song.set_ctime(fileinfo.birthTime().isValid() ? std::max(fileinfo.birthTime().toSecsSinceEpoch(), 0LL) : fileinfo.lastModified().isValid() ? std::max(fileinfo.lastModified().toSecsSinceEpoch(), 0LL) : 0LL);
  if (song.ctime() <= 0) {
    song.set_ctime(song.mtime());
  }
  song.set_lastseen(QDateTime::currentSecsSinceEpoch());
  song.set_init_from_file(true);

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadOnlyStream(filename));
  SharedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull()) {
    qLog(Error) << "TagLib could not open file" << filename;
    return TaggerResult::ErrorCode::FileOpenError;
  }

  // Before reading the song, with TagLib 1 MP4::Tag::item() adds an empty item for a name which the tag doesn't have.
  if (properties && fileref->file()) {
    ReadProperties(fileref->file(), properties);
  }

  const TaggerResult result = Read(fileref, song);
  if (result.error_code == TaggerResult::ErrorCode::Unsupported) {
    qLog(Error) << "Unknown audio filetype reading file" << filename;
    if (properties) properties->clear();
    return TaggerResult::ErrorCode::Unsupported;
  }
  if (properties && !result.success()) properties->clear();

  qLog(Debug) << "Got tags for" << filename;

  return result;

}

#ifdef HAVE_STREAMTAGREADER

TaggerResult TaggerTagLib::ReadStream(const QUrl &url,
                                            const QString &filename,
                                            const quint64 size,
                                            const quint64 mtime,
                                            const QString &token_type,
                                            const QString &access_token,
                                            Song &song) const {

  qLog(Debug) << "Loading tags from stream" << url << filename;

  song.set_url(url);
  song.set_basefilename(QFileInfo(filename).baseName());
  song.set_filesize(static_cast<qint64>(size));
  song.set_ctime(static_cast<qint64>(mtime));
  song.set_mtime(static_cast<qint64>(mtime));

  ScopedPtr<StreamTagReader> stream = make_unique<StreamTagReader>(url, filename, size, token_type, access_token);
  stream->PreCache();

  if (stream->num_requests() > 2) {
    qLog(Warning) << "Total requests for file" << filename << stream->num_requests() << stream->cached_bytes();
  }

  SharedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull()) {
    qLog(Error) << "TagLib could not open stream" << filename << url;
    return TaggerResult(TaggerResult::ErrorCode::FileOpenError, stream->error_string());
  }

  const TaggerResult result = Read(fileref, song);
  if (result.error_code == TaggerResult::ErrorCode::Unsupported) {
    qLog(Error) << "Unknown audio filetype reading stream" << filename << url;
    return result;
  }

  if (stream->has_error()) {
    return TaggerResult(TaggerResult::ErrorCode::FileOpenError, stream->error_string());
  }

  qLog(Debug) << "Got tags for stream" << filename << url;

  return result;

}

#endif  // HAVE_STREAMTAGREADER

void TaggerTagLib::ParseID3v2Tags(TagLib::ID3v2::Tag *tag, QString &disc, QString &compilation, Song &song) const {

  if (!tag) return;

  TagLib::ID3v2::FrameListMap map = tag->frameListMap();

  if (tag->header()) {
    song.set_id3v2_version(static_cast<int>(tag->header()->majorVersion()));
  }

  // TagLib reads the comment from the first comments frame when none is without a description, which can be the gapless or normalization info of iTunes, or a custom field of another tagger.
  // The map can have an empty list for a frame ID when the frames were removed.
  if (map.contains("COMM") && !map["COMM"].isEmpty()) {
    const TagLib::ID3v2::FrameList &comments_frames = map["COMM"];
    const bool has_comment_without_description = std::any_of(comments_frames.begin(), comments_frames.end(), [](const TagLib::ID3v2::Frame *frame) {
      const TagLib::ID3v2::CommentsFrame *comments_frame = dynamic_cast<const TagLib::ID3v2::CommentsFrame*>(frame);
      return comments_frame && comments_frame->description().isEmpty();
    });
    // The comment is only cleared when it was read from the frame with a description, not when it was read from another tag, like ID3v1, which TagLib reads when that frame is empty.
    if (!has_comment_without_description && song.comment() == TagLibStringToQString(tag->comment())) {
      song.set_comment(QString());
    }
  }

  if (map.contains(kID3v2_Disc)) disc = TagLibStringToQString(map[kID3v2_Disc].front()->toString()).trimmed();
  if (map.contains(kID3v2_Composer)) song.set_composer(map[kID3v2_Composer].front()->toString());
  if (map.contains(kID3v2_ComposerSort)) song.set_composersort(map[kID3v2_ComposerSort].front()->toString());

  // content group
  if (map.contains(kID3v2_Grouping)) song.set_grouping(map[kID3v2_Grouping].front()->toString());

  // original artist/performer
  if (map.contains(kID3v2_Performer)) song.set_performer(map[kID3v2_Performer].front()->toString());

  // Skip TPE1 (which is the artist) here because we already fetched it

  // non-standard: Apple, Microsoft
  if (map.contains(kID3v2_AlbumArtist)) song.set_albumartist(map[kID3v2_AlbumArtist].front()->toString());

  if (map.contains(kID3v2_AlbumArtistSort)) song.set_albumartistsort(map[kID3v2_AlbumArtistSort].front()->toString());
  if (map.contains(kID3v2_AlbumSort)) song.set_albumsort(map[kID3v2_AlbumSort].front()->toString());
  if (map.contains(kID3v2_ArtistSort)) song.set_artistsort(map[kID3v2_ArtistSort].front()->toString());
  if (map.contains(kID3v2_TitleSort)) song.set_titlesort(map[kID3v2_TitleSort].front()->toString());

  if (map.contains(kID3v2_Compilation)) compilation = TagLibStringToQString(map[kID3v2_Compilation].front()->toString()).trimmed();

  if (map.contains(kID3v2_OriginalReleaseTime)) {
    song.set_originalyear(map[kID3v2_OriginalReleaseTime].front()->toString().substr(0, 4).toInt());
  }
  else if (map.contains(kID3v2_OriginalReleaseYear)) {
    song.set_originalyear(map[kID3v2_OriginalReleaseYear].front()->toString().substr(0, 4).toInt());
  }

  if (map.contains(kID3v2_UnsychronizedLyrics)) {
    SetLyricsFromTag(song, TagLibStringToQString(map[kID3v2_UnsychronizedLyrics].front()->toString()));
  }

  if (map.contains(kID3v2_SynchronizedLyrics)) {
    for (TagLib::ID3v2::Frame *frame : std::as_const(map[kID3v2_SynchronizedLyrics])) {
      const TagLib::ID3v2::SynchronizedLyricsFrame *frame_sylt = dynamic_cast<const TagLib::ID3v2::SynchronizedLyricsFrame*>(frame);
      if (IsSupportedSyncLyricsFrame(frame_sylt)) {
        SetSyncedLyricsFromTag(song, SynchedTextToLRC(frame_sylt->synchedText()));
        break;
      }
    }
  }

  if (map.contains(kID3v2_CoverArt) && song.url().isLocalFile()) {
    for (TagLib::ID3v2::Frame *frame : std::as_const(map[kID3v2_CoverArt])) {
      const TagLib::ID3v2::AttachedPictureFrame *picture = dynamic_cast<const TagLib::ID3v2::AttachedPictureFrame*>(frame);
      if (picture && IsCoverPicture(picture->type()) && !picture->picture().isEmpty()) {
        song.set_art_embedded(true);
        break;
      }
    }
  }

  if (map.contains(kID3v2_BPM)) song.set_bpm(TagLibStringToQString(map[kID3v2_BPM].front()->toString()).trimmed().toFloat());
  if (map.contains(kID3v2_Mood)) song.set_mood(map[kID3v2_Mood].front()->toString());
  if (map.contains(kID3v2_Initial_Key)) song.set_initial_key(map[kID3v2_Initial_Key].front()->toString());

  if (TagLib::ID3v2::UserTextIdentificationFrame *frame_fmps_playcount = TagLib::ID3v2::UserTextIdentificationFrame::find(tag, kID3v2_FMPS_Playcount)) {
    TagLib::StringList frame_field_list = frame_fmps_playcount->fieldList();
    if (frame_field_list.size() > 1) {
      const int playcount = TagLibStringToQString(frame_field_list[1]).toInt();
      if (song.playcount() <= 0 && playcount > 0) {
        song.set_playcount(static_cast<uint>(playcount));
      }
    }
  }

  if (TagLib::ID3v2::UserTextIdentificationFrame *frame_fmps_rating = TagLib::ID3v2::UserTextIdentificationFrame::find(tag, kID3v2_FMPS_Rating)) {
    TagLib::StringList frame_field_list = frame_fmps_rating->fieldList();
    if (frame_field_list.size() > 1) {
      const float rating = TagLibStringToQString(frame_field_list[1]).toFloat();
      if (song.rating() <= 0 && IsValidFMPSRating(rating)) {
        song.set_rating(rating);
      }
    }
  }

  if (map.contains(kID3v2_Popularimeter)) {
    const TagLib::ID3v2::PopularimeterFrame *frame = dynamic_cast<const TagLib::ID3v2::PopularimeterFrame*>(map[kID3v2_Popularimeter].front());
    if (frame) {
      if (song.playcount() <= 0 && frame->counter() > 0) {
        song.set_playcount(frame->counter());
      }
      if (song.rating() <= 0 && frame->rating() > 0) {
        song.set_rating(ConvertPOPMRating(frame->rating()));
      }
    }
  }

  if (map.contains(kID3v2_Unique_File_Identifier)) {
    for (uint i = 0; i < map[kID3v2_Unique_File_Identifier].size(); ++i) {
      if (TagLib::ID3v2::UniqueFileIdentifierFrame *frame = dynamic_cast<TagLib::ID3v2::UniqueFileIdentifierFrame*>(map[kID3v2_Unique_File_Identifier][i])) {
        const TagLib::PropertyMap property_map = frame->asProperties();
        if (property_map.contains(kID3v2_MusicBrainz_RecordingId)) {
          song.set_musicbrainz_recording_id(TagLibStringToQString(property_map[kID3v2_MusicBrainz_RecordingId].toString()));
        }
      }
    }
  }

  if (map.contains(kID3v2_UserDefinedTextInformationFrame)) {
    for (uint i = 0; i < map[kID3v2_UserDefinedTextInformationFrame].size(); ++i) {
      if (TagLib::ID3v2::UserTextIdentificationFrame *frame = dynamic_cast<TagLib::ID3v2::UserTextIdentificationFrame*>(map[kID3v2_UserDefinedTextInformationFrame][i])) {
        const TagLib::StringList frame_field_list = frame->fieldList();
        if (frame_field_list.size() < 2) continue;
        if (frame->description() == kID3v2_AcoustId) {
          song.set_acoustid_id(frame_field_list.back());
        }
        if (frame->description() == kID3v2_AcoustId_Fingerprint) {
          song.set_acoustid_fingerprint(frame_field_list.back());
        }
        if (frame->description() == kID3v2_MusicBrainz_RecordingId) {
          song.set_musicbrainz_recording_id(frame_field_list.back());
        }
        if (frame->description() == kID3v2_MusicBrainz_AlbumArtistId) {
          song.set_musicbrainz_album_artist_id(TagLibStringListToSlashSeparatedString(frame_field_list, 1));
        }
        if (frame->description() == kID3v2_MusicBrainz_ArtistId) {
          song.set_musicbrainz_artist_id(TagLibStringListToSlashSeparatedString(frame_field_list, 1));
        }
        if (frame->description() == kID3v2_MusicBrainz_OriginalArtistId) {
          song.set_musicbrainz_original_artist_id(TagLibStringListToSlashSeparatedString(frame_field_list, 1));
        }
        if (frame->description() == kID3v2_MusicBrainz_AlbumId) {
          song.set_musicbrainz_album_id(frame_field_list.back());
        }
        if (frame->description() == kID3v2_MusicBrainz_OriginalAlbumId) {
          song.set_musicbrainz_original_album_id(frame_field_list.back());
        }
        if (frame->description() == kID3v2_MusicBrainz_TrackId) {
          song.set_musicbrainz_track_id(frame_field_list.back());
        }
        if (frame->description() == kID3v2_MusicBrainz_DiscId) {
          song.set_musicbrainz_disc_id(frame_field_list.back());
        }
        if (frame->description() == kID3v2_MusicBrainz_ReleaseGroupId) {
          song.set_musicbrainz_release_group_id(frame_field_list.back());
        }
        if (frame->description() == kID3v2_MusicBrainz_WorkId) {
          song.set_musicbrainz_work_id(TagLibStringListToSlashSeparatedString(frame_field_list, 1));
        }
      }
    }
  }

}

void TaggerTagLib::ParseVorbisComments(const TagLib::Ogg::FieldListMap &map, QString &disc, QString &compilation, Song &song) const {

  if (map.contains(kVorbisComment_Composer)) song.set_composer(map[kVorbisComment_Composer].front());
  if (map.contains(kVorbisComment_ComposerSort)) song.set_composersort(map[kVorbisComment_ComposerSort].front());
  if (map.contains(kVorbisComment_Performer)) song.set_performer(map[kVorbisComment_Performer].front());
  if (map.contains(kVorbisComment_PerformerSort)) song.set_performersort(map[kVorbisComment_PerformerSort].front());
  if (map.contains(kVorbisComment_Grouping2)) song.set_grouping(map[kVorbisComment_Grouping2].front());
  if (map.contains(kVorbisComment_Grouping1)) song.set_grouping(map[kVorbisComment_Grouping1].front());

  if (map.contains(kVorbisComment_AlbumArtist1)) song.set_albumartist(map[kVorbisComment_AlbumArtist1].front());
  else if (map.contains(kVorbisComment_AlbumArtist2)) song.set_albumartist(map[kVorbisComment_AlbumArtist2].front());

  if (map.contains(kVorbisComment_AlbumArtistSort)) song.set_albumartistsort(map[kVorbisComment_AlbumArtistSort].front());
  if (map.contains(kVorbisComment_AlbumSort)) song.set_albumsort(map[kVorbisComment_AlbumSort].front());
  if (map.contains(kVorbisComment_ArtistSort)) song.set_artistsort(map[kVorbisComment_ArtistSort].front());
  if (map.contains(kVorbisComment_TitleSort)) song.set_titlesort(map[kVorbisComment_TitleSort].front());

  if (map.contains(kVorbisComment_OriginalYear1)) song.set_originalyear(TagLibStringToQString(map[kVorbisComment_OriginalYear1].front()).left(4).toInt());
  else if (map.contains(kVorbisComment_OriginalYear2)) song.set_originalyear(TagLibStringToQString(map[kVorbisComment_OriginalYear2].front()).toInt());

  if (map.contains(kVorbisComment_Disc)) disc = TagLibStringToQString(map[kVorbisComment_Disc].front()).trimmed();
  if (map.contains(kVorbisComment_Compilation)) compilation = TagLibStringToQString(map[kVorbisComment_Compilation].front()).trimmed();

  if (map.contains(kVorbisComment_FMPS_Playcount) && song.playcount() <= 0) {
    const int playcount = TagLibStringToQString(map[kVorbisComment_FMPS_Playcount].front()).trimmed().toInt();
    if (playcount > 0) {
      song.set_playcount(static_cast<uint>(playcount));
    }
  }
  if (map.contains(kVorbisComment_FMPS_Rating) && song.rating() <= 0) {
    const float rating = TagLibStringToQString(map[kVorbisComment_FMPS_Rating].front()).trimmed().toFloat();
    if (IsValidFMPSRating(rating)) {
      song.set_rating(rating);
    }
  }

  // LYRICS can contain either synchronized or plain lyrics, synchronized lyrics in it take precedence over SYNCEDLYRICS and UNSYNCEDLYRICS takes precedence over plain lyrics in it.
  // SYNCEDLYRICS which is not valid LRC is read as plain lyrics, with the lowest precedence, since it can't be saved back as synchronized lyrics.
  if (map.contains(kVorbisComment_SyncedLyrics)) {
    const QString synced_lyrics = TagLibStringToQString(map[kVorbisComment_SyncedLyrics].front());
    if (IsSyncedLyrics(synced_lyrics)) {
      SetSyncedLyricsFromTag(song, synced_lyrics);
    }
    else {
      SetLyricsFromTag(song, synced_lyrics);
    }
  }
  if (map.contains(kVorbisComment_Lyrics)) {
    const QString lyrics = TagLibStringToQString(map[kVorbisComment_Lyrics].front());
    if (IsSyncedLyrics(lyrics)) {
      SetSyncedLyricsFromTag(song, lyrics);
    }
    else {
      SetLyricsFromTag(song, lyrics);
    }
  }
  if (map.contains(kVorbisComment_UnsyncedLyrics)) SetLyricsFromTag(song, TagLibStringToQString(map[kVorbisComment_UnsyncedLyrics].front()));

  if (map.contains(kVorbisComment_BPM)) song.set_bpm(TagLibStringToQString(map[kVorbisComment_BPM].front()).toFloat());
  if (map.contains(kVorbisComment_Mood)) song.set_mood(map[kVorbisComment_Mood].front());
  if (map.contains(kVorbisComment_Initial_Key)) song.set_initial_key(map[kVorbisComment_Initial_Key].front());

  if (map.contains(kVorbisComment_AcoustId)) song.set_acoustid_id(map[kVorbisComment_AcoustId].front());
  if (map.contains(kVorbisComment_AcoustId_Fingerprint)) song.set_acoustid_fingerprint(map[kVorbisComment_AcoustId_Fingerprint].front());

  if (map.contains(kVorbisComment_MusicBrainz_AlbumArtistId)) song.set_musicbrainz_album_artist_id(map[kVorbisComment_MusicBrainz_AlbumArtistId].front());
  if (map.contains(kVorbisComment_MusicBrainz_ArtistId)) song.set_musicbrainz_artist_id(map[kVorbisComment_MusicBrainz_ArtistId].front());
  if (map.contains(kVorbisComment_MusicBrainz_OriginalArtistId)) song.set_musicbrainz_original_artist_id(map[kVorbisComment_MusicBrainz_OriginalArtistId].front());
  if (map.contains(kVorbisComment_MusicBrainz_AlbumId)) song.set_musicbrainz_album_id(map[kVorbisComment_MusicBrainz_AlbumId].front());
  if (map.contains(kVorbisComment_MusicBrainz_OriginalAlbumId)) song.set_musicbrainz_original_album_id(map[kVorbisComment_MusicBrainz_OriginalAlbumId].front());
  if (map.contains(kVorbisComment_MusicBrainz_TackId)) song.set_musicbrainz_recording_id(map[kVorbisComment_MusicBrainz_TackId].front());
  if (map.contains(kVorbisComment_MusicBrainz_ReleaseTrackId)) song.set_musicbrainz_track_id(map[kVorbisComment_MusicBrainz_ReleaseTrackId].front());
  if (map.contains(kVorbisComment_MusicBrainz_DiscId)) song.set_musicbrainz_disc_id(map[kVorbisComment_MusicBrainz_DiscId].front());
  if (map.contains(kVorbisComment_MusicBrainz_ReleaseGroupId)) song.set_musicbrainz_release_group_id(map[kVorbisComment_MusicBrainz_ReleaseGroupId].front());
  if (map.contains(kVorbisComment_MusicBrainz_WorkId)) song.set_musicbrainz_work_id(map[kVorbisComment_MusicBrainz_WorkId].front());

  if (map.contains(kVorbisComment_R128_Track_Gain)) song.set_ebur128_integrated_loudness_lufs(-23.0 - (TagLibStringToQString(map[kVorbisComment_R128_Track_Gain].front()).toDouble() / 256.0));

}

void TaggerTagLib::ParseAPETags(const TagLib::APE::ItemListMap &map, QString &disc, QString &compilation, Song &song) const {

  TagLib::APE::ItemListMap::ConstIterator it = map.find(kAPE_AlbumArtist);
  if (it != map.end()) {
    TagLib::StringList album_artists = it->second.values();
    if (!album_artists.isEmpty()) {
      song.set_albumartist(album_artists.front());
    }
  }

  if (map.find(kAPE_CoverArt) != map.end() && song.url().isLocalFile()) song.set_art_embedded(true);
  if (map.contains(kAPE_Compilation)) {
    compilation = TagLibStringToQString(TagLib::String::number(map[kAPE_Compilation].toString().toInt()));
  }

  if (map.contains(kAPE_Disc)) {
    disc = TagLibStringToQString(TagLib::String::number(map[kAPE_Disc].toString().toInt()));
  }

  if (map.contains(kAPE_Performer)) {
    song.set_performer(map[kAPE_Performer].values().toString(", "));
  }

  if (map.contains(kAPE_Composer)) {
    song.set_composer(map[kAPE_Composer].values().toString(", "));
  }

  if (map.contains(kAPE_Grouping)) {
    song.set_grouping(map[kAPE_Grouping].values().toString(" "));
  }

  if (map.contains(kAPE_Lyrics)) {
    SetLyricsFromTag(song, TagLibStringToQString(map[kAPE_Lyrics].toString()));
  }

  if (map.contains(kAPE_SyncedLyrics)) {
    SetSyncedLyricsFromTag(song, TagLibStringToQString(map[kAPE_SyncedLyrics].toString()));
  }

  if (map.contains(kAPE_FMPS_Playcount)) {
    const int playcount = TagLibStringToQString(map[kAPE_FMPS_Playcount].toString()).toInt();
    if (song.playcount() <= 0 && playcount > 0) {
      song.set_playcount(static_cast<uint>(playcount));
    }
  }

  if (map.contains(kAPE_FMPS_Rating)) {
    const float rating = TagLibStringToQString(map[kAPE_FMPS_Rating].toString()).toFloat();
    if (song.rating() <= 0 && IsValidFMPSRating(rating)) {
      song.set_rating(rating);
    }
  }

  if (map.contains(kAPE_BPM)) {
    song.set_bpm(TagLibStringToQString(map[kAPE_BPM].toString()).toFloat());
  }

  if (map.contains(kAPE_AcoustId)) song.set_acoustid_id(map[kAPE_AcoustId].toString());
  if (map.contains(kAPE_AcoustId_Fingerprint)) song.set_acoustid_fingerprint(map[kAPE_AcoustId_Fingerprint].toString());

  if (map.contains(kAPE_MusicBrainz_AlbumArtistId)) song.set_musicbrainz_album_artist_id(map[kAPE_MusicBrainz_AlbumArtistId].toString());
  if (map.contains(kAPE_MusicBrainz_ArtistId)) song.set_musicbrainz_artist_id(map[kAPE_MusicBrainz_ArtistId].toString());
  if (map.contains(kAPE_MusicBrainz_OriginalArtistId)) song.set_musicbrainz_original_artist_id(map[kAPE_MusicBrainz_OriginalArtistId].toString());
  if (map.contains(kAPE_MusicBrainz_AlbumId)) song.set_musicbrainz_album_id(map[kAPE_MusicBrainz_AlbumId].toString());
  if (map.contains(kAPE_MusicBrainz_OriginalAlbumId)) song.set_musicbrainz_original_album_id(map[kAPE_MusicBrainz_OriginalAlbumId].toString());
  if (map.contains(kAPE_MusicBrainz_TackId)) song.set_musicbrainz_recording_id(map[kAPE_MusicBrainz_TackId].toString());
  if (map.contains(kAPE_MusicBrainz_ReleaseTrackId)) song.set_musicbrainz_track_id(map[kAPE_MusicBrainz_ReleaseTrackId].toString());
  if (map.contains(kAPE_MusicBrainz_DiscId)) song.set_musicbrainz_disc_id(map[kAPE_MusicBrainz_DiscId].toString());
  if (map.contains(kAPE_MusicBrainz_ReleaseGroupId)) song.set_musicbrainz_release_group_id(map[kAPE_MusicBrainz_ReleaseGroupId].toString());
  if (map.contains(kAPE_MusicBrainz_WorkId)) song.set_musicbrainz_work_id(map[kAPE_MusicBrainz_WorkId].toString());

}

void TaggerTagLib::ParseMP4Tags(TagLib::MP4::Tag *tag, QString &disc, QString &compilation, Song &song) const {

  // Find album artists
  if (tag->item(kMP4_AlbumArtist).isValid()) {
    const TagLib::StringList album_artists = tag->item(kMP4_AlbumArtist).toStringList();
    if (!album_artists.isEmpty()) {
      song.set_albumartist(album_artists.front());
    }
  }

  // Find album cover art
  if (tag->item(kMP4_CoverArt).isValid() && song.url().isLocalFile()) {
    song.set_art_embedded(true);
  }

  if (tag->item(kMP4_Disc).isValid()) {
    disc = TagLibStringToQString(TagLib::String::number(tag->item(kMP4_Disc).toIntPair().first));
  }

  if (tag->item(kMP4_Composer).isValid()) {
    song.set_composer(tag->item(kMP4_Composer).toStringList().toString(", "));
  }
  if (tag->item(kMP4_Grouping).isValid()) {
    song.set_grouping(tag->item(kMP4_Grouping).toStringList().toString(" "));
  }
  if (tag->item(kMP4_Lyrics).isValid()) {
    SetLyricsFromTag(song, TagLibStringToQString(tag->item(kMP4_Lyrics).toStringList().toString(" ")));
  }

  if (tag->item(kMP4_OriginalYear).isValid()) {
    song.set_originalyear(TagLibStringToQString(tag->item(kMP4_OriginalYear).toStringList().toString('\n')).left(4).toInt());
  }

  // The compilation is handled with the compilation of the other tag types, so a song which is explicitly not a compilation is not made a compilation because of the artist.
  if (tag->item(kMP4_Compilation).isValid()) {
    compilation = tag->item(kMP4_Compilation).toBool() ? u"1"_s : u"0"_s;
  }

  {
    const TagLib::MP4::Item item = tag->item(kMP4_FMPS_Playcount);
    if (item.isValid()) {
      const int playcount = TagLibStringToQString(item.toStringList().toString('\n')).toInt();
      if (song.playcount() <= 0 && playcount > 0) {
        song.set_playcount(static_cast<uint>(playcount));
      }
    }
  }

  {
    const TagLib::MP4::Item item = tag->item(kMP4_FMPS_Rating);
    if (item.isValid()) {
      const float rating = TagLibStringToQString(item.toStringList().toString('\n')).toFloat();
      if (song.rating() <= 0 && IsValidFMPSRating(rating)) {
        song.set_rating(rating);
      }
    }
  }

  song.set_comment(tag->comment());

  // The BPM is an integer item, TagLib always reads it as an integer, so the string list is empty.
  if (tag->item(kMP4_BPM).isValid()) {
    const int bpm = tag->item(kMP4_BPM).toInt();
    if (bpm > 0) {
      song.set_bpm(static_cast<float>(bpm));
    }
  }

  if (tag->contains(kMP4_AcoustId)) {
    song.set_acoustid_id(tag->item(kMP4_AcoustId).toStringList().toString());
  }
  if (tag->contains(kMP4_AcoustId_Fingerprint)) {
    song.set_acoustid_fingerprint(tag->item(kMP4_AcoustId_Fingerprint).toStringList().toString());
  }

  if (tag->contains(kMP4_MusicBrainz_AlbumArtistId)) {
    song.set_musicbrainz_album_artist_id(TagLibStringListToSlashSeparatedString(tag->item(kMP4_MusicBrainz_AlbumArtistId).toStringList()));
  }
  if (tag->contains(kMP4_MusicBrainz_ArtistId)) {
    song.set_musicbrainz_artist_id(TagLibStringListToSlashSeparatedString(tag->item(kMP4_MusicBrainz_ArtistId).toStringList()));
  }
  if (tag->contains(kMP4_MusicBrainz_OriginalArtistId)) {
    song.set_musicbrainz_original_artist_id(TagLibStringListToSlashSeparatedString(tag->item(kMP4_MusicBrainz_OriginalArtistId).toStringList()));
  }
  if (tag->contains(kMP4_MusicBrainz_AlbumId)) {
    song.set_musicbrainz_album_id(tag->item(kMP4_MusicBrainz_AlbumId).toStringList().toString());
  }
  if (tag->contains(kMP4_MusicBrainz_OriginalAlbumId)) {
    song.set_musicbrainz_original_album_id(tag->item(kMP4_MusicBrainz_OriginalAlbumId).toStringList().toString());
  }
  if (tag->contains(kMP4_MusicBrainz_RecordingId)) {
    song.set_musicbrainz_recording_id(tag->item(kMP4_MusicBrainz_RecordingId).toStringList().toString());
  }
  if (tag->contains(kMP4_MusicBrainz_TrackId)) {
    song.set_musicbrainz_track_id(tag->item(kMP4_MusicBrainz_TrackId).toStringList().toString());
  }
  if (tag->contains(kMP4_MusicBrainz_DiscId)) {
    song.set_musicbrainz_disc_id(tag->item(kMP4_MusicBrainz_DiscId).toStringList().toString());
  }
  if (tag->contains(kMP4_MusicBrainz_ReleaseGroupId)) {
    song.set_musicbrainz_release_group_id(tag->item(kMP4_MusicBrainz_ReleaseGroupId).toStringList().toString());
  }
  if (tag->contains(kMP4_MusicBrainz_WorkId)) {
    song.set_musicbrainz_work_id(TagLibStringListToSlashSeparatedString(tag->item(kMP4_MusicBrainz_WorkId).toStringList()));
  }

}

void TaggerTagLib::ParseASFTags(TagLib::ASF::Tag *tag, QString &disc, QString &compilation, Song &song) const {

  Q_UNUSED(compilation);

  const TagLib::ASF::AttributeListMap &attributes_map = tag->attributeListMap();
  if (attributes_map.isEmpty()) return;

  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_AlbumArtist)) song.set_albumartist(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_Composer)) song.set_composer(*value);
  if (const std::optional<TagLib::String> lyrics = ASFAttribute(attributes_map, kASF_Lyrics); lyrics && !lyrics->isEmpty()) {
    SetLyricsFromTag(song, TagLibStringToQString(*lyrics));
  }
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_AcoustId)) song.set_acoustid_id(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_AcoustId_Fingerprint)) song.set_acoustid_fingerprint(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_MusicBrainz_AlbumArtistId)) song.set_musicbrainz_album_artist_id(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_MusicBrainz_ArtistId)) song.set_musicbrainz_artist_id(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_MusicBrainz_OriginalArtistId)) song.set_musicbrainz_original_artist_id(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_MusicBrainz_AlbumId)) song.set_musicbrainz_album_id(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_MusicBrainz_OriginalAlbumId)) song.set_musicbrainz_original_album_id(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_MusicBrainz_RecordingId)) song.set_musicbrainz_recording_id(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_MusicBrainz_TrackId)) song.set_musicbrainz_track_id(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_MusicBrainz_DiscId)) song.set_musicbrainz_disc_id(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_MusicBrainz_ReleaseGroupId)) song.set_musicbrainz_release_group_id(*value);
  if (const std::optional<TagLib::String> value = ASFAttribute(attributes_map, kASF_MusicBrainz_WorkId)) song.set_musicbrainz_work_id(*value);

  // The disc can include the number of discs, like "1/2", which is handled with the disc of the other tag types, so only set the text here.
  if (attributes_map.contains(kASF_Disc)) {
    disc = ASFDiscText(attributes_map);
  }

  if (const std::optional<int> originalyear = ASFOriginalYear(attributes_map)) {
    song.set_originalyear(*originalyear);
  }

  if (attributes_map.contains(kASF_FMPS_Playcount)) {
    const TagLib::ASF::AttributeList &attributes = attributes_map[kASF_FMPS_Playcount];
    if (!attributes.isEmpty()) {
      // Older versions added a new value on every save instead of replacing it, and TagLib does not keep the order of the values, so use the highest play count, which is the most recent.
      int playcount = 0;
      for (const TagLib::ASF::Attribute &attribute : attributes) {
        playcount = std::max(playcount, TagLibStringToQString(attribute.toString()).toInt());
      }
      if (song.playcount() <= 0 && playcount > 0) {
        song.set_playcount(static_cast<uint>(playcount));
      }
    }
  }

  if (attributes_map.contains(kASF_FMPS_Rating)) {
    const TagLib::ASF::AttributeList &attributes = attributes_map[kASF_FMPS_Rating];
    if (!attributes.isEmpty()) {
      // Older versions added a new value on every save instead of replacing it, and TagLib does not keep the order of the values, so which one is the most recent is not known.
      // Saving the rating again replaces all of them.
      float rating = TagLibStringToQString(attributes.front().toString()).toFloat();
      if (song.rating() <= 0 && IsValidFMPSRating(rating)) {
        song.set_rating(rating);
      }
    }
  }

}

TaggerResult TaggerTagLib::WriteFile(const QString &filename, const Song &song, const SaveTagsOptions save_tags_options, const SaveTagCoverData &save_tag_cover_data, const TagID3v2Version tag_id3v2_version) const {

  return WriteFile(filename, song, save_tags_options, save_tag_cover_data, tag_id3v2_version, UpdateProperties());

}

TaggerResult TaggerTagLib::WriteFile(const QString &filename, const Song &song, const SaveTagsOptions save_tags_options, const SaveTagCoverData &save_tag_cover_data, const TagID3v2Version tag_id3v2_version, const UpdateProperties &update_properties) const {

  if (filename.isEmpty()) {
    return TaggerResult::ErrorCode::FilenameMissing;
  }

  if (!QFile::exists(filename)) {
    qLog(Error) << "File" << filename << "does not exist";
    return TaggerResult::ErrorCode::FileDoesNotExist;
  }

  const bool save_tags = save_tags_options.testFlag(SaveTagsOption::Tags);
  const bool save_playcount = save_tags_options.testFlag(SaveTagsOption::Playcount);
  const bool save_rating = save_tags_options.testFlag(SaveTagsOption::Rating);
  const bool save_cover = save_tags_options.testFlag(SaveTagsOption::Cover);

  QStringList save_tags_options_list;
  if (save_tags) {
    save_tags_options_list << u"tags"_s;
  }
  if (save_playcount) {
    save_tags_options_list << u"playcount"_s;
  }
  if (save_rating) {
    save_tags_options_list << u"rating"_s;
  }
  if (save_cover) {
    save_tags_options_list << u"embedded cover"_s;
  }

  qLog(Debug) << "Saving" << save_tags_options_list.join(", "_L1) << "to" << filename;

  // When only the play count and the rating are saved, like when they are saved to all the files in the collection, the file is only written when they are different, so the files are not changed when they already have them.
  // The file is read, not opened for writing, so files on GVFS mounts are not copied.
  if ((save_playcount || save_rating) && !save_tags && !save_cover && !update_properties) {
    Song file_song;
    if (ReadFile(filename, file_song).success() && (!save_playcount || file_song.playcount() == song.playcount()) && (!save_rating || IsSameRating(file_song.rating(), song.rating()))) {
      qLog(Debug) << "The file" << filename << "already has the play count and rating";
      return TaggerResult::ErrorCode::Success;
    }
  }

  AlbumCoverTagData cover;
  if (save_cover) {
    const TaggerResult cover_result = LoadAlbumCoverTagData(filename, save_tag_cover_data, cover);
    if (!cover_result.success()) {
      return cover_result;
    }
  }

  FileWriteGuard write_guard(filename);
  if (!write_guard.Init()) {
    return TaggerResult::ErrorCode::FileOpenError;
  }

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadWriteStream(write_guard.working_filename()));
  ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull()) {
    qLog(Error) << "TagLib could not open file" << write_guard.working_filename();
    return TaggerResult::ErrorCode::FileOpenError;
  }

  // The track number with the total, which Tag::setTrack() removes, the total is written again with the track number for the tags which have it.
  QString previous_track;
  TagLib::Ogg::FieldListMap previous_fields;
  TagLib::MP4::ItemMap previous_mp4_items;
  ID3v2FrameData previous_id3v2_frames;
  Song previous_song;
  if (save_tags) {
    if (TagLib::ID3v2::Tag *id3v2_tag = ID3v2TagOfFile(fileref->file())) {
      previous_id3v2_frames = ID3v2FramesToRestore(id3v2_tag);
      QString disc;
      QString compilation;
      previous_song.set_title(id3v2_tag->title());
      previous_song.set_artist(id3v2_tag->artist());
      previous_song.set_album(id3v2_tag->album());
      previous_song.set_genre(id3v2_tag->genre());
      previous_song.set_year(static_cast<int>(id3v2_tag->year()));
      previous_song.set_comment(id3v2_tag->comment());
      ParseID3v2Tags(id3v2_tag, disc, compilation, previous_song);
      // The parsers give the compilation as text, the previous song needs it to keep an unchanged compilation flag.
      if (!compilation.isEmpty()) previous_song.set_compilation(compilation.toInt() == 1);
    }
    if (TagLib::MP4::File *file_mp4 = dynamic_cast<TagLib::MP4::File*>(fileref->file()); file_mp4 && file_mp4->tag()) {
      TagLib::MP4::Tag *mp4_tag = file_mp4->tag();
      previous_mp4_items = mp4_tag->itemMap();
      QString disc;
      QString compilation;
      previous_song.set_title(mp4_tag->title());
      previous_song.set_artist(mp4_tag->artist());
      previous_song.set_album(mp4_tag->album());
      previous_song.set_genre(mp4_tag->genre());
      previous_song.set_year(static_cast<int>(mp4_tag->year()));
      previous_song.set_comment(mp4_tag->comment());
      ParseMP4Tags(mp4_tag, disc, compilation, previous_song);
      // The parsers give the compilation as text, the previous song needs it to keep an unchanged compilation flag.
      if (!compilation.isEmpty()) previous_song.set_compilation(compilation.toInt() == 1);
      // With TagLib 1, MP4::Tag::item() adds an empty item for a name which the tag doesn't have, which would be saved.
      TagLib::StringList invalid_items;
      const TagLib::MP4::ItemMap items = mp4_tag->itemMap();
      for (TagLib::MP4::ItemMap::ConstIterator it = items.begin(); it != items.end(); ++it) {
        if (!it->second.isValid()) invalid_items.append(it->first);
      }
      for (const TagLib::String &name : invalid_items) {
        mp4_tag->removeItem(name);
      }
    }
    TagLib::FLAC::File *file_flac = dynamic_cast<TagLib::FLAC::File*>(fileref->file());
    if (const TagLib::Ogg::XiphComment *vorbis_comment = file_flac ? file_flac->xiphComment() : dynamic_cast<TagLib::Ogg::XiphComment*>(fileref->file()->tag())) {
      previous_fields = vorbis_comment->fieldListMap();
      QString disc;
      QString compilation;
      previous_song.set_title(vorbis_comment->title());
      previous_song.set_artist(vorbis_comment->artist());
      previous_song.set_album(vorbis_comment->album());
      previous_song.set_genre(vorbis_comment->genre());
      previous_song.set_year(static_cast<int>(vorbis_comment->year()));
      previous_song.set_comment(vorbis_comment->comment());
      ParseVorbisComments(previous_fields, disc, compilation, previous_song);
      // The parsers give the compilation as text, the previous song needs it to keep an unchanged compilation flag.
      if (!compilation.isEmpty()) previous_song.set_compilation(compilation.toInt() == 1);
    }
    // FileRef::tag() can return nullptr for files that open but have no tag container.
    if (TagLib::Tag *tag = fileref->tag()) {
      // The properties of the file, not of the tag, which with TagLib 1 is not format aware for the tag of FileRef and only has the track number without the total.
      const TagLib::PropertyMap properties = fileref->file()->properties();
      if (properties.contains("TRACKNUMBER") && !properties["TRACKNUMBER"].isEmpty()) {
        previous_track = TagLibStringToQString(properties["TRACKNUMBER"].front());
      }
      tag->setTitle(song.title().isEmpty() ? TagLib::String() : QStringToTagLibString(song.title()));
      tag->setArtist(song.artist().isEmpty() ? TagLib::String() : QStringToTagLibString(song.artist()));
      tag->setAlbum(song.album().isEmpty() ? TagLib::String() : QStringToTagLibString(song.album()));
      tag->setGenre(song.genre().isEmpty() ? TagLib::String() : QStringToTagLibString(song.genre()));
      // The comments frames with a description, like the gapless and normalization info of iTunes, and custom fields of other taggers, are taken out while the comment is set, so only the comment is changed or removed.
      TagLib::ID3v2::Tag *id3v2_tag = ExistingID3v2Tag(fileref->file());
      const TagLib::ID3v2::FrameList other_comments_frames = id3v2_tag ? TakeOtherCommentsFrames(id3v2_tag) : TagLib::ID3v2::FrameList();
      tag->setComment(song.comment().isEmpty() ? TagLib::String() : QStringToTagLibString(song.comment()));
      if (id3v2_tag) {
        RestoreCommentsFrames(id3v2_tag, other_comments_frames);
      }
      // Only the year of the date is read, so it's only written when the year changed, otherwise the date would be replaced by the year.
      const uint year = song.year() <= 0 ? 0 : static_cast<uint>(song.year());
      if (year != tag->year()) {
        tag->setYear(year);
      }
      tag->setTrack(song.track() <= 0 ? 0 : static_cast<uint>(song.track()));
      // An existing INFO tag of a WAV file gets the same values, with TagLib 1 only the ID3v2 tag is set above, and a removed value would be read from the INFO tag again.
      if (TagLib::RIFF::WAV::File *file_wav = dynamic_cast<TagLib::RIFF::WAV::File*>(fileref->file()); file_wav && file_wav->hasInfoTag()) {
        TagLib::RIFF::Info::Tag *info_tag = file_wav->InfoTag();
        info_tag->setTitle(QStringToTagLibString(song.title()));
        info_tag->setArtist(QStringToTagLibString(song.artist()));
        info_tag->setAlbum(QStringToTagLibString(song.album()));
        info_tag->setGenre(QStringToTagLibString(song.genre()));
        info_tag->setComment(QStringToTagLibString(song.comment()));
        if (year != info_tag->year()) info_tag->setYear(year);
        if (song.track() <= 0 || static_cast<uint>(song.track()) != info_tag->track()) info_tag->setTrack(song.track() <= 0 ? 0 : static_cast<uint>(song.track()));
      }
    }
  }

  bool is_flac = false;
  if (TagLib::FLAC::File *file_flac = dynamic_cast<TagLib::FLAC::File*>(fileref->file())) {
    is_flac = true;
    TagLib::Ogg::XiphComment *vorbis_comment = file_flac->xiphComment(true);
    if (vorbis_comment) {
      if (save_tags) {
        if (!SetVorbisComments(vorbis_comment, song, previous_track, true)) {
          return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Synchronized lyrics are not valid LRC"));
        }
        RestoreUnchangedVorbisComments(vorbis_comment, previous_fields, previous_song, song);
      }
      if (save_playcount) {
        SetPlaycount(vorbis_comment, song.playcount());
      }
      if (save_rating) {
        SetRating(vorbis_comment, song.rating());
      }
      if (save_cover) {
        SetEmbeddedCover(file_flac, vorbis_comment, cover.data, cover.mimetype);
      }
    }
  }

  else if (TagLib::WavPack::File *file_wavpack = dynamic_cast<TagLib::WavPack::File*>(fileref->file())) {
    TagLib::APE::Tag *tag = file_wavpack->APETag(true);
    if (tag) {
      if (save_tags) {
        SetAPETag(tag, song, previous_track);
      }
      if (save_playcount) {
        SetPlaycount(tag, song.playcount());
      }
      if (save_rating) {
        SetRating(tag, song.rating());
      }
    }
  }

  else if (TagLib::APE::File *file_ape = dynamic_cast<TagLib::APE::File*>(fileref->file())) {
    TagLib::APE::Tag *tag = file_ape->APETag(true);
    if (tag) {
      if (save_tags) {
        SetAPETag(tag, song, previous_track);
      }
      if (save_playcount) {
        SetPlaycount(tag, song.playcount());
      }
      if (save_rating) {
        SetRating(tag, song.rating());
      }
    }
  }

  else if (TagLib::MPC::File *file_mpc = dynamic_cast<TagLib::MPC::File*>(fileref->file())) {
    TagLib::APE::Tag *tag = file_mpc->APETag(true);
    if (tag) {
      if (save_tags) {
        SetAPETag(tag, song, previous_track);
      }
      if (save_playcount) {
        SetPlaycount(tag, song.playcount());
      }
      if (save_rating) {
        SetRating(tag, song.rating());
      }
    }
  }

  else if (TagLib::MPEG::File *file_mpeg = dynamic_cast<TagLib::MPEG::File*>(fileref->file())) {
    TagLib::ID3v2::Tag *tag = file_mpeg->ID3v2Tag(true);
    if (tag) {
      if (save_tags && !SetID3v2Tag(tag, song, previous_track)) {
        return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Synchronized lyrics are not valid LRC"));
      }
      if (save_tags) {
        RestoreUnchangedID3v2Frames(tag, previous_id3v2_frames, previous_song, song);
      }
      if (save_playcount) {
        SetPlaycount(tag, song.playcount());
      }
      if (save_rating) {
        SetRating(tag, song.rating());
      }
      if (save_cover) {
        SetEmbeddedCover(tag, cover.data, cover.mimetype);
      }
    }
  }

  else if (TagLib::MP4::File *file_mp4 = dynamic_cast<TagLib::MP4::File*>(fileref->file())) {
    TagLib::MP4::Tag *tag = file_mp4->tag();
    if (tag) {
      if (save_tags) {
        if (song.track() > 0) {
          tag->setItem(kMP4_Track, TagLib::MP4::Item(song.track(), NumberTotal(previous_track).toInt()));
        }
        // Items without a value are removed, an empty item is written as an empty atom, which other players read as an empty value, and a disc of 0.
        if (song.disc() > 0) {
          tag->setItem(kMP4_Disc, TagLib::MP4::Item(song.disc(), tag->item(kMP4_Disc).isValid() ? tag->item(kMP4_Disc).toIntPair().second : 0));
        }
        else {
          tag->removeItem(kMP4_Disc);
        }
        SetMP4TextItem(tag, kMP4_Composer, song.composer());
        SetMP4TextItem(tag, kMP4_Grouping, song.grouping());
        // Lyrics stored elsewhere are not written to the tags.
        if (WriteLyricsToTags(song.lyrics_storage_type())) {
          SetLyrics(tag, song.lyrics());
        }
        SetMP4TextItem(tag, kMP4_AlbumArtist, song.albumartist());
        tag->setItem(kMP4_Compilation, TagLib::MP4::Item(song.compilation()));
        if (!song.musicbrainz_recording_id().isEmpty()) {
          tag->setItem(kMP4_MusicBrainz_RecordingId, TagLib::StringList(QStringToTagLibString(song.musicbrainz_recording_id())));
        }
        RestoreUnchangedMP4Items(tag, previous_mp4_items, previous_song, song);
      }
      if (save_playcount) {
        SetPlaycount(tag, song.playcount());
      }
      if (save_rating) {
        SetRating(tag, song.rating());
      }
      if (save_cover) {
        SetEmbeddedCover(file_mp4, tag, cover.data, cover.mimetype);
      }
    }
  }

  else if (TagLib::RIFF::WAV::File *file_wav = dynamic_cast<TagLib::RIFF::WAV::File*>(fileref->file())) {
    TagLib::ID3v2::Tag *tag = file_wav->ID3v2Tag();
    if (tag) {
      if (save_tags && !SetID3v2Tag(tag, song, previous_track)) {
        return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Synchronized lyrics are not valid LRC"));
      }
      if (save_tags) {
        RestoreUnchangedID3v2Frames(tag, previous_id3v2_frames, previous_song, song);
      }
      if (save_playcount) {
        SetPlaycount(tag, song.playcount());
      }
      if (save_rating) {
        SetRating(tag, song.rating());
      }
      if (save_cover) {
        SetEmbeddedCover(tag, cover.data, cover.mimetype);
      }
    }
  }

  else if (TagLib::RIFF::AIFF::File *file_aiff = dynamic_cast<TagLib::RIFF::AIFF::File*>(fileref->file())) {
    TagLib::ID3v2::Tag *tag = file_aiff->tag();
    if (tag) {
      if (save_tags && !SetID3v2Tag(tag, song, previous_track)) {
        return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Synchronized lyrics are not valid LRC"));
      }
      if (save_tags) {
        RestoreUnchangedID3v2Frames(tag, previous_id3v2_frames, previous_song, song);
      }
      if (save_playcount) {
        SetPlaycount(tag, song.playcount());
      }
      if (save_rating) {
        SetRating(tag, song.rating());
      }
      if (save_cover) {
        SetEmbeddedCover(tag, cover.data, cover.mimetype);
      }
    }
  }

  else if (TagLib::ID3v2::Tag *file_id3v2_tag = ID3v2FileTag(fileref->file(), true)) {
    if (save_tags && !SetID3v2Tag(file_id3v2_tag, song, previous_track)) {
      return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Synchronized lyrics are not valid LRC"));
    }
    if (save_playcount) {
      SetPlaycount(file_id3v2_tag, song.playcount());
    }
    if (save_rating) {
      SetRating(file_id3v2_tag, song.rating());
    }
    if (save_cover) {
      SetEmbeddedCover(file_id3v2_tag, cover.data, cover.mimetype);
    }
  }

  else if (TagLib::ASF::File *file_asf = dynamic_cast<TagLib::ASF::File*>(fileref->file())) {
    TagLib::ASF::Tag *tag = file_asf->tag();
    if (tag) {
      if (save_tags) {
        SetASFTag(tag, song);
      }
      if (save_playcount) {
        SetPlaycount(tag, song.playcount());
      }
      if (save_rating) {
        SetRating(tag, song.rating());
      }
    }
  }

  // Handle all the files which have VorbisComments (Ogg, OPUS, ...) in the same way;
  // apart, so we keep specific behavior for some formats by adding another "else if" block above.
  if (!is_flac) {
    if (TagLib::Ogg::XiphComment *vorbis_comment = dynamic_cast<TagLib::Ogg::XiphComment*>(fileref->file()->tag())) {
      if (vorbis_comment) {
        if (save_tags) {
          if (!SetVorbisComments(vorbis_comment, song, previous_track, PlainLyricsInLyricsField(fileref->file()))) {
            return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Synchronized lyrics are not valid LRC"));
          }
          RestoreUnchangedVorbisComments(vorbis_comment, previous_fields, previous_song, song);
        }
        if (save_playcount) {
          SetPlaycount(vorbis_comment, song.playcount());
        }
        if (save_rating) {
          SetRating(vorbis_comment, song.rating());
        }
        if (save_cover) {
          SetEmbeddedCover(vorbis_comment, cover.data, cover.mimetype);
        }
      }
    }
  }

  if (update_properties && fileref->file()) {
    QMap<QString, QStringList> properties;
    ReadProperties(fileref->file(), &properties);
    if (update_properties(&properties)) {
      SetProperties(fileref->file(), properties);
    }
  }

  const bool saved = SaveFile(&*stream, &*fileref, tag_id3v2_version);

  // Tear down the TagLib stream first so all writes are flushed and the temporary file is closed before it is copied back.
  fileref.reset();
  const bool success = CloseWriteStream(&*stream) && saved;
  stream.reset();
  if (success && !write_guard.Commit()) {
    qLog(Error) << "Failed to write edited file back to" << filename;
    return TaggerResult::ErrorCode::FileSaveError;
  }

  return success ? TaggerResult(TaggerResult::ErrorCode::Success) : TaggerResult(TaggerResult::ErrorCode::FileSaveError);

}

bool TaggerTagLib::SetID3v2Tag(TagLib::ID3v2::Tag *tag, const Song &song, const QString &previous_track) const {

  SetTextFrame(kID3v2_Track, NumberWithTotal(song.track(), previous_track), tag);
  const TagLib::ID3v2::FrameList disc_frames = tag->frameList(kID3v2_Disc);
  SetTextFrame(kID3v2_Disc, NumberWithTotal(song.disc(), disc_frames.isEmpty() ? QString() : TagLibStringToQString(disc_frames.front()->toString())), tag);
  SetTextFrame(kID3v2_Composer, song.composer().isEmpty() ? QString() : song.composer(), tag);
  SetTextFrame(kID3v2_ComposerSort, song.composersort().isEmpty() ? QString() : song.composersort(), tag);
  SetTextFrame(kID3v2_Grouping, song.grouping().isEmpty() ? QString() : song.grouping(), tag);
  SetTextFrame(kID3v2_Performer, song.performer().isEmpty() ? QString() : song.performer(), tag);
  // Skip TPE1 (which is the artist) here because we already set it
  SetTextFrame(kID3v2_AlbumArtist, song.albumartist().isEmpty() ? QString() : song.albumartist(), tag);
  SetTextFrame(kID3v2_AlbumArtistSort, song.albumartistsort().isEmpty() ? QString() : song.albumartistsort(), tag);
  SetTextFrame(kID3v2_AlbumSort, song.albumsort().isEmpty() ? QString() : song.albumsort(), tag);
  SetTextFrame(kID3v2_ArtistSort, song.artistsort().isEmpty() ? QString() : song.artistsort(), tag);
  SetTextFrame(kID3v2_TitleSort, song.titlesort().isEmpty() ? QString() : song.titlesort(), tag);
  SetTextFrame(kID3v2_Compilation, CompilationValue(song, !tag->frameList(kID3v2_Compilation).isEmpty()), tag);
  // Lyrics stored elsewhere, in the database only or in an LRC file next to the media file, are not written to the tags.
  if (WriteLyricsToTags(song.lyrics_storage_type())) {
    SetUnsyncLyricsFrame(song.lyrics().isEmpty() ? QString() : song.lyrics(), tag);
  }
  if (WriteLyricsToTags(song.synced_lyrics_storage_type()) && !SetSyncLyricsFrame(song.synced_lyrics(), tag)) {
    return false;
  }
  if (!song.musicbrainz_recording_id().isEmpty()) {
    SetUserTextFrame(QLatin1String(kID3v2_MusicBrainz_RecordingId), song.musicbrainz_recording_id(), tag);
    SetMusicBrainzRecordingIdUFIDFrame(song.musicbrainz_recording_id(), tag);
  }

  return true;

}

void TaggerTagLib::SetTextFrame(const char *id, const QString &value, TagLib::ID3v2::Tag *tag) const {

  const TagLib::ByteVector id_vector(id);

  if (value.isEmpty()) {
    tag->removeFrames(id_vector);
    return;
  }

  // The text of the first frame is replaced, and the other frames are kept as they are.
  // The frames are not rendered and parsed again, since the frames of an ID3v2.3 tag are rendered with the ID3v2.3 frame size, which is parsed as an ID3v2.4 frame size, so the text of longer frames was truncated.
  const TagLib::ID3v2::FrameList frames = tag->frameList(id_vector);
  if (!frames.isEmpty()) {
    if (TagLib::ID3v2::TextIdentificationFrame *frame = dynamic_cast<TagLib::ID3v2::TextIdentificationFrame*>(frames.front())) {
      frame->setText(QStringToTagLibString(value));
      return;
    }
    // A frame which could not be parsed as a text frame is replaced.
    tag->removeFrame(frames.front());
  }

  TagLib::ID3v2::TextIdentificationFrame *frame = new TagLib::ID3v2::TextIdentificationFrame(id_vector, TagLib::String::UTF8);
  frame->setText(QStringToTagLibString(value));
  // The tag takes ownership of the frame.
  tag->addFrame(frame);

}

void TaggerTagLib::SetUserTextFrame(const QString &description, const QString &value, TagLib::ID3v2::Tag *tag) const {

  const TagLib::String t_description = QStringToTagLibString(description);
  RemoveUserTextFrames(tag, t_description);

  // Create and add a new frame
  TagLib::ID3v2::UserTextIdentificationFrame *frame = new TagLib::ID3v2::UserTextIdentificationFrame(TagLib::String::UTF8);
  frame->setDescription(t_description);
  frame->setText(QStringToTagLibString(value));
  tag->addFrame(frame);

}

void TaggerTagLib::SetUnsyncLyricsFrame(const QString &value, TagLib::ID3v2::Tag *tag) const {

  const TagLib::ByteVector id_vector(kID3v2_UnsychronizedLyrics);

  if (value.isEmpty()) {
    tag->removeFrames(id_vector);
    return;
  }

  // The lyrics of the first frame are replaced, and the other frames are kept as they are, see SetTextFrame().
  const TagLib::ID3v2::FrameList frames = tag->frameList(id_vector);
  if (!frames.isEmpty()) {
    if (TagLib::ID3v2::UnsynchronizedLyricsFrame *frame = dynamic_cast<TagLib::ID3v2::UnsynchronizedLyricsFrame*>(frames.front())) {
      frame->setText(QStringToTagLibString(value));
      return;
    }
    // A frame which could not be parsed as a lyrics frame is replaced.
    tag->removeFrame(frames.front());
  }

  TagLib::ID3v2::UnsynchronizedLyricsFrame *frame = new TagLib::ID3v2::UnsynchronizedLyricsFrame(TagLib::String::UTF8);
  frame->setDescription("Strawberry editor");
  frame->setText(QStringToTagLibString(value));
  // The tag takes ownership of the frame.
  tag->addFrame(frame);

}

bool TaggerTagLib::SetSyncLyricsFrame(const QString &value, TagLib::ID3v2::Tag *tag) const {

  // Parse before touching the tag, so invalid LRC fails the write and leaves the existing frame alone.
  const std::optional<TagLib::ID3v2::SynchronizedLyricsFrame::SynchedTextList> synched_text = LRCToSynchedText(value);
  if (!synched_text.has_value()) {
    qLog(Error) << "Synchronized lyrics are not valid LRC, not saving tags";
    return false;
  }

  // Leave frames with MPEG frame timestamps or content types other than lyrics and unspecified ("Other") alone, since we are not able to represent them as LRC.
  QList<TagLib::ID3v2::SynchronizedLyricsFrame*> supported_frames;
  const TagLib::ID3v2::FrameList frames = tag->frameList(kID3v2_SynchronizedLyrics);
  for (TagLib::ID3v2::Frame *f : frames) {
    TagLib::ID3v2::SynchronizedLyricsFrame *frame_sylt = dynamic_cast<TagLib::ID3v2::SynchronizedLyricsFrame*>(f);
    if (IsSupportedSyncLyricsFrame(frame_sylt)) {
      supported_frames << frame_sylt;
    }
  }

  // An empty list is only returned for empty input, which means the lyrics were explicitly cleared.
  // Remove all supported frames, otherwise the next one would be read back as the synchronized lyrics.
  if (synched_text->isEmpty()) {
    for (TagLib::ID3v2::SynchronizedLyricsFrame *frame_sylt : std::as_const(supported_frames)) {
      tag->removeFrame(frame_sylt);
    }
    return true;
  }

  // Only update the first supported frame, which is the one read back, and leave frames for other languages or descriptions alone.
  TagLib::ID3v2::SynchronizedLyricsFrame *frame = supported_frames.isEmpty() ? nullptr : supported_frames.first();

  if (!frame) {
    frame = new TagLib::ID3v2::SynchronizedLyricsFrame(TagLib::String::UTF8);
    frame->setDescription("Strawberry editor");
    frame->setType(TagLib::ID3v2::SynchronizedLyricsFrame::Lyrics);
    frame->setTimestampFormat(TagLib::ID3v2::SynchronizedLyricsFrame::AbsoluteMilliseconds);
    // Add frame takes ownership and clears the memory
    tag->addFrame(frame);
  }

  frame->setSynchedText(*synched_text);

  return true;

}

bool TaggerTagLib::WriteLyricsToTags(const Song::StorageType storage_type) {

  // Lyrics stored in the database only or in an LRC file are left alone.
  // Lyrics not stored anywhere are written too, so the tags have no lyrics either, the same as when the song was read.
  return storage_type == Song::StorageType::Tag || storage_type == Song::StorageType::None;

}

void TaggerTagLib::SetLyricsFromTag(Song &song, const QString &lyrics) {

  // When reading into an existing song, for example when reloading a playlist item, lyrics stored in the database take precedence over lyrics left in the tags.
  if (song.lyrics_storage_type() == Song::StorageType::Database) return;

  song.set_lyrics(lyrics);
  if (!lyrics.isEmpty()) {
    song.set_lyrics_storage_type(Song::StorageType::Tag);
  }

}

void TaggerTagLib::SetSyncedLyricsFromTag(Song &song, const QString &synced_lyrics) {

  // When reading into an existing song, synchronized lyrics stored in the database or an LRC file take precedence over synchronized lyrics left in the tags.
  if (song.synced_lyrics_storage_type() == Song::StorageType::Database || song.synced_lyrics_storage_type() == Song::StorageType::File) return;

  song.set_synced_lyrics(synced_lyrics);
  if (!synced_lyrics.isEmpty()) {
    song.set_synced_lyrics_storage_type(Song::StorageType::Tag);
  }

}

bool TaggerTagLib::IsSyncedLyrics(const QString &lyrics) {

  const std::optional<Utilities::LRCLines> lrc_lines = Utilities::ParseLRC(lyrics);
  return lrc_lines.has_value() && !lrc_lines->isEmpty();

}

bool TaggerTagLib::HasPlainLyrics(const TagLib::Ogg::XiphComment *vorbis_comment, const char *field) {

  const TagLib::Ogg::FieldListMap &map = vorbis_comment->fieldListMap();
  const TagLib::Ogg::FieldListMap::ConstIterator it = map.find(field);
  return it != map.end() && !it->second.isEmpty() && !IsSyncedLyrics(TagLibStringToQString(it->second.front()));

}

bool TaggerTagLib::IsSupportedSyncLyricsFrame(const TagLib::ID3v2::SynchronizedLyricsFrame *frame) {

  return frame && frame->timestampFormat() == TagLib::ID3v2::SynchronizedLyricsFrame::AbsoluteMilliseconds && (frame->type() == TagLib::ID3v2::SynchronizedLyricsFrame::Lyrics || frame->type() == TagLib::ID3v2::SynchronizedLyricsFrame::Other);

}

QString TaggerTagLib::SynchedTextToLRC(const TagLib::ID3v2::SynchronizedLyricsFrame::SynchedTextList &synched_text) {

  static const QRegularExpression regex_line_break(u"\\r\\n|\\r|\\n"_s);

  QStringList lines;
  lines.reserve(static_cast<qsizetype>(synched_text.size()));
  for (const TagLib::ID3v2::SynchronizedLyricsFrame::SynchedText &line : synched_text) {
    QString text = TagLibStringToQString(line.text);
    // Some taggers prefix each line with a line break, strip those since LRC is line based.
    while (text.startsWith(u'\n') || text.startsWith(u'\r')) text.remove(0, 1);
    while (text.endsWith(u'\n') || text.endsWith(u'\r')) text.chop(1);
    const uint minutes = line.time / 60000U;
    const uint seconds = (line.time / 1000U) % 60U;
    const uint milliseconds = line.time % 1000U;
    // Use the common hundredths format unless that would lose precision.
    const QString fraction = milliseconds % 10U == 0 ? u"%1"_s.arg(milliseconds / 10U, 2, 10, QLatin1Char('0')) : u"%1"_s.arg(milliseconds, 3, 10, QLatin1Char('0'));
    const QString timestamp = u"[%1:%2.%3]"_s.arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0')).arg(fraction);
    // Line breaks inside an entry would produce LRC lines without a timestamp, so give each of them the timestamp of the entry.
    const QStringList text_lines = text.split(regex_line_break);
    for (const QString &text_line : text_lines) {
      lines << timestamp + text_line;
    }
  }

  return lines.join(u'\n');

}

std::optional<TagLib::ID3v2::SynchronizedLyricsFrame::SynchedTextList> TaggerTagLib::LRCToSynchedText(const QString &lrc) {

  const std::optional<Utilities::LRCLines> lrc_lines = Utilities::ParseLRC(lrc);
  if (!lrc_lines.has_value()) {
    return std::nullopt;
  }

  TagLib::ID3v2::SynchronizedLyricsFrame::SynchedTextList synched_text;
  for (const Utilities::LRCLine &lrc_line : *lrc_lines) {
    synched_text.append(TagLib::ID3v2::SynchronizedLyricsFrame::SynchedText(lrc_line.time, QStringToTagLibString(lrc_line.text)));
  }

  return synched_text;

}

bool TaggerTagLib::SetVorbisComments(TagLib::Ogg::XiphComment *vorbis_comment, const Song &song, const QString &previous_track, const bool plain_lyrics_in_lyrics) const {

  const TagLib::Ogg::FieldListMap fields = vorbis_comment->fieldListMap();
  const QString previous_disc = fields.contains(kVorbisComment_Disc) && !fields[kVorbisComment_Disc].isEmpty() ? TagLibStringToQString(fields[kVorbisComment_Disc].front()) : QString();

  vorbis_comment->addField(kVorbisComment_Composer, QStringToTagLibString(song.composer()), true);
  vorbis_comment->addField(kVorbisComment_ComposerSort, QStringToTagLibString(song.composersort()), true);
  vorbis_comment->addField(kVorbisComment_Performer, QStringToTagLibString(song.performer()), true);
  vorbis_comment->addField(kVorbisComment_PerformerSort, QStringToTagLibString(song.performersort()), true);
  vorbis_comment->addField(kVorbisComment_Grouping1, QStringToTagLibString(song.grouping()), true);
  vorbis_comment->removeFields(kVorbisComment_Grouping2);
  vorbis_comment->addField(kVorbisComment_Track, QStringToTagLibString(NumberWithTotal(song.track(), previous_track)), true);
  vorbis_comment->addField(kVorbisComment_Disc, QStringToTagLibString(NumberWithTotal(song.disc(), previous_disc)), true);
  vorbis_comment->addField(kVorbisComment_Compilation, QStringToTagLibString(CompilationValue(song, fields.contains(kVorbisComment_Compilation))), true);

  // Try to be coherent, the two forms are used but the first one is preferred

  vorbis_comment->addField(kVorbisComment_AlbumArtist1, QStringToTagLibString(song.albumartist()), true);
  vorbis_comment->removeFields(kVorbisComment_AlbumArtist2);
  vorbis_comment->addField(kVorbisComment_AlbumArtistSort, QStringToTagLibString(song.albumartistsort()), true);
  vorbis_comment->addField(kVorbisComment_AlbumSort, QStringToTagLibString(song.albumsort()), true);
  vorbis_comment->addField(kVorbisComment_ArtistSort, QStringToTagLibString(song.artistsort()), true);
  vorbis_comment->addField(kVorbisComment_TitleSort, QStringToTagLibString(song.titlesort()), true);

  // Lyrics stored elsewhere, in the database only or in an LRC file next to the media file, are not written to the tags.
  if (WriteLyricsToTags(song.lyrics_storage_type())) {
    SetLyrics(vorbis_comment, song.lyrics(), plain_lyrics_in_lyrics);
  }
  if (WriteLyricsToTags(song.synced_lyrics_storage_type()) && !SetSyncedLyrics(vorbis_comment, song.synced_lyrics(), plain_lyrics_in_lyrics)) {
    return false;
  }
  if (!song.musicbrainz_recording_id().isEmpty()) {
    vorbis_comment->addField(kVorbisComment_MusicBrainz_TackId, QStringToTagLibString(song.musicbrainz_recording_id()), true);
  }

  return true;

}

void TaggerTagLib::RestoreUnchangedVorbisComments(TagLib::Ogg::XiphComment *vorbis_comment, const TagLib::Ogg::FieldListMap &previous_fields, const Song &previous_song, const Song &song) const {

  const auto restore = [vorbis_comment, &previous_fields](const char *key, const bool unchanged) {
    if (!unchanged || !previous_fields.contains(key)) return;
    vorbis_comment->removeFields(key);
    for (const TagLib::String &value : previous_fields[key]) {
      vorbis_comment->addField(key, value, false);
    }
  };

  restore("TITLE", song.title() == previous_song.title());
  restore("ARTIST", song.artist() == previous_song.artist());
  restore("ALBUM", song.album() == previous_song.album());
  restore("GENRE", song.genre() == previous_song.genre());
  restore("DATE", std::max(0, song.year()) == std::max(0, previous_song.year()));
  restore("COMMENT", song.comment() == previous_song.comment());
  restore("DESCRIPTION", song.comment() == previous_song.comment());
  restore(kVorbisComment_AlbumArtist1, song.albumartist() == previous_song.albumartist());
  restore(kVorbisComment_AlbumArtistSort, song.albumartistsort() == previous_song.albumartistsort());
  restore(kVorbisComment_AlbumSort, song.albumsort() == previous_song.albumsort());
  restore(kVorbisComment_ArtistSort, song.artistsort() == previous_song.artistsort());
  restore(kVorbisComment_TitleSort, song.titlesort() == previous_song.titlesort());
  restore(kVorbisComment_Composer, song.composer() == previous_song.composer());
  restore(kVorbisComment_ComposerSort, song.composersort() == previous_song.composersort());
  restore(kVorbisComment_Performer, song.performer() == previous_song.performer());
  restore(kVorbisComment_PerformerSort, song.performersort() == previous_song.performersort());
  restore(kVorbisComment_Grouping1, song.grouping() == previous_song.grouping());
  restore(kVorbisComment_MusicBrainz_TackId, song.musicbrainz_recording_id() == previous_song.musicbrainz_recording_id());

}

void TaggerTagLib::RestoreUnchangedMP4Items(TagLib::MP4::Tag *tag, const TagLib::MP4::ItemMap &previous_items, const Song &previous_song, const Song &song) const {

  // An item which the file didn't have is removed again, the setters write empty items, like a composer without text, or the compilation flag.
  const auto restore = [tag, &previous_items](const char *name, const bool unchanged) {
    if (!unchanged) return;
    if (previous_items.contains(name)) {
      tag->setItem(name, previous_items[name]);
    }
    else {
      tag->removeItem(name);
    }
  };

  restore("\251nam", song.title() == previous_song.title());
  restore("\251ART", song.artist() == previous_song.artist());
  restore("\251alb", song.album() == previous_song.album());
  restore("\251gen", song.genre() == previous_song.genre());
  restore("\251day", std::max(0, song.year()) == std::max(0, previous_song.year()));
  restore("\251cmt", song.comment() == previous_song.comment());
  restore(kMP4_AlbumArtist, song.albumartist() == previous_song.albumartist());
  restore(kMP4_Composer, song.composer() == previous_song.composer());
  restore(kMP4_Grouping, song.grouping() == previous_song.grouping());
  restore(kMP4_Compilation, song.compilation() == previous_song.compilation());
  restore(kMP4_MusicBrainz_RecordingId, song.musicbrainz_recording_id() == previous_song.musicbrainz_recording_id());
  // Synchronized lyrics in the lyrics item are read as synchronized lyrics, plain lyrics with multiple values are joined.
  if (WriteLyricsToTags(song.lyrics_storage_type())) {
    restore(kMP4_Lyrics, song.lyrics() == previous_song.lyrics() && song.synced_lyrics() == previous_song.synced_lyrics());
  }

}

void TaggerTagLib::RestoreUnchangedID3v2Frames(TagLib::ID3v2::Tag *tag, const ID3v2FrameData &previous_frames, const Song &previous_song, const Song &song) const {

  // Frame::render() writes the frame header of ID3v2.3 for frames of an ID3v2.3 tag, and the one of ID3v2.4 for the others, also for ID3v2.2 tags.
  // The rendered frames are not unsynchronised, so the header for parsing them has no unsynchronisation, the tag header can have it.
  TagLib::ID3v2::Header render_header;
  render_header.setMajorVersion(tag->header()->majorVersion() == 3 ? 3 : 4);

  // A frame which the file didn't have is removed again.
  const auto restore = [tag, &previous_frames, &render_header](const char *id, const bool unchanged) {
    if (!unchanged) return;
    const TagLib::ByteVector id_vector(id);
    const TagLib::ID3v2::FrameListMap::ConstIterator it = tag->frameListMap().find(id_vector);
    if (it != tag->frameListMap().end()) {
      const TagLib::ID3v2::FrameList frames = it->second;
      for (TagLib::ID3v2::Frame *frame : frames) {
        tag->removeFrame(frame);
      }
    }
    const QList<TagLib::ByteVector> frame_data = previous_frames.value(QByteArray(id));
    for (const TagLib::ByteVector &data : frame_data) {
      if (TagLib::ID3v2::Frame *frame = TagLib::ID3v2::FrameFactory::instance()->createFrame(data, &render_header)) {
        tag->addFrame(frame);
      }
    }
  };

  restore("TIT2", song.title() == previous_song.title());
  restore("TPE1", song.artist() == previous_song.artist());
  restore("TALB", song.album() == previous_song.album());
  restore("TCON", song.genre() == previous_song.genre());
  restore("TDRC", std::max(0, song.year()) == std::max(0, previous_song.year()));
  restore("COMM", song.comment() == previous_song.comment());
  restore(kID3v2_Composer, song.composer() == previous_song.composer());
  restore(kID3v2_ComposerSort, song.composersort() == previous_song.composersort());
  restore(kID3v2_Grouping, song.grouping() == previous_song.grouping());
  restore(kID3v2_Performer, song.performer() == previous_song.performer());
  restore(kID3v2_AlbumArtist, song.albumartist() == previous_song.albumartist());
  restore(kID3v2_AlbumArtistSort, song.albumartistsort() == previous_song.albumartistsort());
  restore(kID3v2_AlbumSort, song.albumsort() == previous_song.albumsort());
  restore(kID3v2_ArtistSort, song.artistsort() == previous_song.artistsort());
  restore(kID3v2_TitleSort, song.titlesort() == previous_song.titlesort());
  // Lyrics in other languages or with other descriptions are kept with unchanged lyrics.
  const bool lyrics_unchanged = song.lyrics() == previous_song.lyrics() && song.synced_lyrics() == previous_song.synced_lyrics();
  if (WriteLyricsToTags(song.lyrics_storage_type())) {
    restore(kID3v2_UnsychronizedLyrics, lyrics_unchanged);
  }
  if (WriteLyricsToTags(song.synced_lyrics_storage_type())) {
    restore(kID3v2_SynchronizedLyrics, lyrics_unchanged);
  }

}

void TaggerTagLib::SetAPETag(TagLib::APE::Tag *tag, const Song &song, const QString &previous_track) const {

  const TagLib::APE::ItemListMap items = tag->itemListMap();
  const QString previous_disc = items.contains(kAPE_Disc) ? TagLibStringToQString(items[kAPE_Disc].toString()) : QString();

  tag->addValue(kAPE_AlbumArtist, QStringToTagLibString(song.albumartist()), true);
  tag->addValue(kAPE_Track, QStringToTagLibString(NumberWithTotal(song.track(), previous_track)), true);
  tag->addValue(kAPE_Disc, QStringToTagLibString(NumberWithTotal(song.disc(), previous_disc)), true);
  tag->addValue(kAPE_Composer, QStringToTagLibString(song.composer()), true);
  tag->addValue(kAPE_Grouping, QStringToTagLibString(song.grouping()), true);
  tag->addValue(kAPE_Performer, QStringToTagLibString(song.performer()), true);
  // Lyrics stored elsewhere, in the database only or in an LRC file next to the media file, are not written to the tags.
  if (WriteLyricsToTags(song.lyrics_storage_type())) {
    SetLyrics(tag, song.lyrics());
  }
  if (WriteLyricsToTags(song.synced_lyrics_storage_type())) {
    SetSyncedLyrics(tag, song.synced_lyrics());
  }
  tag->addValue(kAPE_Compilation, QStringToTagLibString(CompilationValue(song, items.contains(kAPE_Compilation))), true);
  if (!song.musicbrainz_recording_id().isEmpty()) {
    tag->setItem(kAPE_MusicBrainz_TackId, TagLib::APE::Item(kAPE_MusicBrainz_TackId, TagLib::StringList(QStringToTagLibString(song.musicbrainz_recording_id()))));
  }

}

void TaggerTagLib::SetASFTag(TagLib::ASF::Tag *tag, const Song &song) const {

  SetAsfAttribute(tag, kASF_AlbumArtist, song.albumartist());
  SetAsfAttribute(tag, kASF_Composer, song.composer());
  // Lyrics stored elsewhere are not written to the tags.
  if (WriteLyricsToTags(song.lyrics_storage_type())) {
    SetLyrics(tag, song.lyrics());
  }
  // The number of discs is not stored in the song, so it's kept from the previous disc, like for the other tag types, and the disc is removed when it's not set.
  SetAsfAttribute(tag, kASF_Disc, NumberWithTotal(song.disc(), ASFDiscText(tag->attributeListMap())));
  // Only the year of the original release time is read, which can be a date, so it's only written when the year changed, otherwise the date would be replaced by the year.
  const std::optional<int> previous_originalyear = ASFOriginalYear(tag->attributeListMap());
  if (song.originalyear() != previous_originalyear.value_or(-1)) {
    SetAsfAttribute(tag, kASF_OriginalDate, song.originalyear());
    SetAsfAttribute(tag, kASF_OriginalYear, song.originalyear());
  }
  SetAsfAttribute(tag, kASF_MusicBrainz_RecordingId, song.musicbrainz_recording_id());

}

void TaggerTagLib::SetAsfAttribute(TagLib::ASF::Tag *tag, const char *attribute, const QString &value) const {

  if (value.isEmpty()) {
    if (tag->contains(attribute)) {
      tag->removeItem(attribute);
    }
  }
  else {
    // Replace any existing values, adding would keep the old value first, which is the one read back.
    tag->setAttribute(attribute, QStringToTagLibString(value));
  }

}

void TaggerTagLib::SetAsfAttribute(TagLib::ASF::Tag *tag, const char *attribute, const int value) const {

  if (value == -1) {
    if (tag->contains(attribute)) {
      tag->removeItem(attribute);
    }
  }
  else {
    tag->setAttribute(attribute, QStringToTagLibString(QString::number(value)));
  }

}

TaggerResult TaggerTagLib::LoadEmbeddedCover(const QString &filename, QByteArray &data) const {

  if (filename.isEmpty()) {
    return TaggerResult::ErrorCode::FilenameMissing;
  }

  if (!QFile::exists(filename)) {
    qLog(Error) << "File" << filename << "does not exist";
    return TaggerResult::ErrorCode::FileDoesNotExist;
  }

  qLog(Debug) << "Loading cover from" << filename;

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadOnlyStream(filename));
  ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull()) {
    qLog(Error) << "TagLib could not open file" << filename;
    return TaggerResult::ErrorCode::FileOpenError;
  }

  // FLAC
  if (TagLib::FLAC::File *file_flac = dynamic_cast<TagLib::FLAC::File*>(fileref->file())) {
    // The pictures of the FLAC file are used first, then the pictures in the Vorbis comment.
    const TagLib::FLAC::Picture *picture = CoverPicture(file_flac->pictureList());
    if (!picture && file_flac->xiphComment()) {
      picture = CoverPicture(file_flac->xiphComment()->pictureList());
    }
    if (picture) {
      data = QByteArray(picture->data().data(), static_cast<qsizetype>(picture->data().size()));
      return TaggerResult::ErrorCode::Success;
    }
  }

  // WavPack
  if (TagLib::WavPack::File *file_wavpack = dynamic_cast<TagLib::WavPack::File*>(fileref->file())) {
    if (file_wavpack->APETag()) {
      data = LoadEmbeddedCover(file_wavpack->APETag());
      if (!data.isEmpty()) {
        return TaggerResult::ErrorCode::Success;
      }
    }
  }

  // APE
  if (TagLib::APE::File *file_ape = dynamic_cast<TagLib::APE::File*>(fileref->file())) {
    if (file_ape->APETag()) {
      data = LoadEmbeddedCover(file_ape->APETag());
      if (!data.isEmpty()) {
        return TaggerResult::ErrorCode::Success;
      }
    }
  }

  // MPC
  if (TagLib::MPC::File *file_mpc = dynamic_cast<TagLib::MPC::File*>(fileref->file())) {
    if (file_mpc->APETag()) {
      data = LoadEmbeddedCover(file_mpc->APETag());
      if (!data.isEmpty()) {
        return TaggerResult::ErrorCode::Success;
      }
    }
  }

  // Ogg Vorbis / Opus / Speex
  // TagLib reads the cover in METADATA_BLOCK_PICTURE fields, and in the old COVERART field, as pictures of the Vorbis comment.
  if (TagLib::Ogg::XiphComment *vorbis_comment = dynamic_cast<TagLib::Ogg::XiphComment*>(fileref->file()->tag())) {
    if (const TagLib::FLAC::Picture *picture = CoverPicture(vorbis_comment->pictureList())) {
      data = QByteArray(picture->data().data(), static_cast<qsizetype>(picture->data().size()));
      return TaggerResult::ErrorCode::Success;
    }
  }

  // MP3
  if (TagLib::MPEG::File *file_mp3 = dynamic_cast<TagLib::MPEG::File*>(fileref->file())) {
    if (file_mp3->ID3v2Tag()) {
      data = LoadEmbeddedCover(file_mp3->ID3v2Tag());
      if (!data.isEmpty()) {
        return TaggerResult::ErrorCode::Success;
      }
    }
  }

  // MP4/AAC
  if (TagLib::MP4::File *file_aac = dynamic_cast<TagLib::MP4::File*>(fileref->file())) {
    TagLib::MP4::Tag *tag = file_aac->tag();
    if (tag && tag->item(kMP4_CoverArt).isValid()) {
      const TagLib::MP4::CoverArtList &art_list = tag->item(kMP4_CoverArt).toCoverArtList();

      if (!art_list.isEmpty()) {
        // Just take the first one for now
        const TagLib::MP4::CoverArt &art = art_list.front();
        data = QByteArray(art.data().data(), art.data().size());
        if (!data.isEmpty()) {
          return TaggerResult::ErrorCode::Success;
        }
      }
    }
  }

  // WAV
  if (TagLib::RIFF::WAV::File *file_wav = dynamic_cast<TagLib::RIFF::WAV::File*>(fileref->file())) {
    if (file_wav->hasID3v2Tag()) {
      data = LoadEmbeddedCover(file_wav->ID3v2Tag());
      if (!data.isEmpty()) {
        return TaggerResult::ErrorCode::Success;
      }
    }
  }

  // AIFF
  if (TagLib::RIFF::AIFF::File *file_aiff = dynamic_cast<TagLib::RIFF::AIFF::File*>(fileref->file())) {
    if (file_aiff->hasID3v2Tag()) {
      data = LoadEmbeddedCover(file_aiff->tag());
      if (!data.isEmpty()) {
        return TaggerResult::ErrorCode::Success;
      }
    }
  }

  // DSF, DSDIFF and TrueAudio
  if (TagLib::ID3v2::Tag *file_id3v2_tag = ID3v2FileTag(fileref->file(), false)) {
    data = LoadEmbeddedCover(file_id3v2_tag);
    if (!data.isEmpty()) {
      return TaggerResult::ErrorCode::Success;
    }
  }

  return TaggerResult::ErrorCode::Success;

}

QByteArray TaggerTagLib::LoadEmbeddedCover(TagLib::ID3v2::Tag *tag) const {

  // The front cover is preferred, like for FLAC pictures, other pictures, like the back cover, are not the cover.
  const TagLib::ID3v2::FrameList apic_frames = tag->frameListMap()[kID3v2_CoverArt];
  const TagLib::ID3v2::AttachedPictureFrame *cover_picture = nullptr;
  for (TagLib::ID3v2::Frame *frame : apic_frames) {
    const TagLib::ID3v2::AttachedPictureFrame *picture = dynamic_cast<const TagLib::ID3v2::AttachedPictureFrame*>(frame);
    if (!picture || picture->picture().isEmpty() || !IsCoverPicture(picture->type())) continue;
    if (picture->type() == TagLib::ID3v2::AttachedPictureFrame::FrontCover) {
      cover_picture = picture;
      break;
    }
    if (!cover_picture) cover_picture = picture;
  }
  if (!cover_picture) {
    return QByteArray();
  }
  return QByteArray(reinterpret_cast<const char*>(cover_picture->picture().data()), cover_picture->picture().size());

}

QByteArray TaggerTagLib::LoadEmbeddedCover(TagLib::APE::Tag *tag) const {

  TagLib::APE::ItemListMap::ConstIterator it = tag->itemListMap().find(kAPE_CoverArt);
  if (it != tag->itemListMap().end()) {
    TagLib::ByteVector data = it->second.binaryData();
    const int pos = data.find('\0') + 1;
    if ((pos > 0) && (static_cast<uint>(pos) < data.size())) {
      return QByteArray(data.data() + pos, data.size() - pos);
    }
  }

  return QByteArray();

}

void TaggerTagLib::SetEmbeddedCover(TagLib::FLAC::File *flac_file, TagLib::Ogg::XiphComment *vorbis_comment, const QByteArray &data, const QString &mimetype) const {

  // TagLib reads the cover in the old COVERART field, and in METADATA_BLOCK_PICTURE fields, as pictures of the Vorbis comment, which other players show as the cover too.
  // Those covers are removed, the cover is saved as a picture of the FLAC file.
  if (vorbis_comment) {
    SetEmbeddedCover(vorbis_comment, QByteArray(), QString());
  }

  const TagLib::List<TagLib::FLAC::Picture*> other_pictures = CopyOtherPictures(flac_file->pictureList());
  flac_file->removePictures();
  for (TagLib::FLAC::Picture *picture : other_pictures) {
    flac_file->addPicture(picture);
  }

  if (!data.isEmpty()) {
    TagLib::FLAC::Picture *picture = new TagLib::FLAC::Picture();
    picture->setType(TagLib::FLAC::Picture::FrontCover);
    picture->setMimeType(QStringToTagLibString(mimetype));
    picture->setData(TagLib::ByteVector(data.constData(), static_cast<uint>(data.size())));
    flac_file->addPicture(picture);
  }

}

void TaggerTagLib::SetEmbeddedCover(TagLib::Ogg::XiphComment *vorbis_comment, const QByteArray &data, const QString &mimetype) const {

  // TagLib reads the cover in the old COVERART field as a picture, which is removed below, the field with its MIME type is removed too.
  RemoveLegacyCoverArt(vorbis_comment);

  const TagLib::List<TagLib::FLAC::Picture*> other_pictures = CopyOtherPictures(vorbis_comment->pictureList());
  vorbis_comment->removeAllPictures();
  for (TagLib::FLAC::Picture *picture : other_pictures) {
    vorbis_comment->addPicture(picture);
  }

  if (!data.isEmpty()) {
    TagLib::FLAC::Picture *picture = new TagLib::FLAC::Picture();
    picture->setType(TagLib::FLAC::Picture::FrontCover);
    picture->setMimeType(QStringToTagLibString(mimetype));
    picture->setData(TagLib::ByteVector(data.constData(), static_cast<uint>(data.size())));
    vorbis_comment->addPicture(picture);
  }

}

void TaggerTagLib::RemoveLegacyCoverArt(TagLib::Ogg::XiphComment *vorbis_comment) {

  vorbis_comment->removeFields(kVorbisComment_CoverArt);
  vorbis_comment->removeFields(kVorbisComment_CoverArtMime);

}

void TaggerTagLib::SetEmbeddedCover(TagLib::ID3v2::Tag *tag, const QByteArray &data, const QString &mimetype) const {

  // Remove the existing covers, other pictures, like the back cover, are kept.
  const TagLib::ID3v2::FrameList apiclist = tag->frameListMap()[kID3v2_CoverArt];
  for (TagLib::ID3v2::Frame *frame : apiclist) {
    const TagLib::ID3v2::AttachedPictureFrame *picture = dynamic_cast<const TagLib::ID3v2::AttachedPictureFrame*>(frame);
    if (!picture || IsCoverPicture(picture->type())) {
      tag->removeFrame(frame, true);
    }
  }

  if (!data.isEmpty()) {
    // Add new cover
    TagLib::ID3v2::AttachedPictureFrame *frontcover = nullptr;
    frontcover = new TagLib::ID3v2::AttachedPictureFrame(kID3v2_CoverArt);
    frontcover->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
    frontcover->setMimeType(QStringToTagLibString(mimetype));
    frontcover->setPicture(TagLib::ByteVector(data.constData(), static_cast<uint>(data.size())));
    tag->addFrame(frontcover);
  }

}

void TaggerTagLib::SetEmbeddedCover(TagLib::MP4::File *aac_file, TagLib::MP4::Tag *tag, const QByteArray &data, const QString &mimetype) const {

  (void)aac_file;

  TagLib::MP4::CoverArtList covers;
  if (data.isEmpty()) {
    if (tag->contains(kMP4_CoverArt)) tag->removeItem(kMP4_CoverArt);
  }
  else {
    TagLib::MP4::CoverArt::Format cover_format = TagLib::MP4::CoverArt::Format::JPEG;
    if (mimetype == "image/jpeg"_L1) {
      cover_format = TagLib::MP4::CoverArt::Format::JPEG;
    }
    else if (mimetype == "image/png"_L1) {
      cover_format = TagLib::MP4::CoverArt::Format::PNG;
    }
    else if (mimetype == "image/gif"_L1) {
      cover_format = TagLib::MP4::CoverArt::Format::GIF;
    }
    // MP4 files only have types for JPEG, PNG, BMP and GIF images, other formats like WebP, AVIF and JPEG XL are converted to JPEG.
    QByteArray cover_data = data;
    if (mimetype != "image/jpeg"_L1 && mimetype != "image/png"_L1 && mimetype != "image/gif"_L1) {
      QImage image;
      if (!image.loadFromData(data)) {
        qLog(Error) << "Could not load the" << mimetype << "cover to convert it to JPEG for MP4";
        return;
      }
      cover_data = ImageUtils::SaveImageToData(image, u"jpg"_s, 90);
      if (cover_data.isEmpty()) return;
    }
    covers.append(TagLib::MP4::CoverArt(cover_format, TagLib::ByteVector(cover_data.constData(), static_cast<uint>(cover_data.size()))));
    tag->setItem(kMP4_CoverArt, covers);
  }

}

TaggerResult TaggerTagLib::SaveEmbeddedCover(const QString &filename, const SaveTagCoverData &save_tag_cover_data) const {

  if (filename.isEmpty()) {
    return TaggerResult::ErrorCode::FilenameMissing;
  }

  qLog(Debug) << "Saving cover to" << filename;

  if (!QFile::exists(filename)) {
    qLog(Error) << "File" << filename << "does not exist";
    return TaggerResult::ErrorCode::FileDoesNotExist;
  }

  AlbumCoverTagData cover;
  const TaggerResult cover_result = LoadAlbumCoverTagData(filename, save_tag_cover_data, cover);
  if (!cover_result.success()) {
    return cover_result;
  }

  FileWriteGuard write_guard(filename);
  if (!write_guard.Init()) {
    return TaggerResult::ErrorCode::FileOpenError;
  }

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadWriteStream(write_guard.working_filename()));
  ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull()) {
    qLog(Error) << "TagLib could not open file" << write_guard.working_filename();
    return TaggerResult::ErrorCode::FileOpenError;
  }

  // FLAC
  if (TagLib::FLAC::File *file_flac = dynamic_cast<TagLib::FLAC::File*>(fileref->file())) {
    TagLib::Ogg::XiphComment *vorbis_comment = file_flac->xiphComment(true);
    if (vorbis_comment) {
      SetEmbeddedCover(file_flac, vorbis_comment, cover.data, cover.mimetype);
    }
  }

  // Ogg Vorbis / Opus / Speex
  else if (TagLib::Ogg::XiphComment *vorbis_comment = dynamic_cast<TagLib::Ogg::XiphComment*>(fileref->file()->tag())) {
    SetEmbeddedCover(vorbis_comment, cover.data, cover.mimetype);
  }

  // MP3
  else if (TagLib::MPEG::File *file_mp3 = dynamic_cast<TagLib::MPEG::File*>(fileref->file())) {
    TagLib::ID3v2::Tag *tag = file_mp3->ID3v2Tag(true);
    if (tag) {
      SetEmbeddedCover(tag, cover.data, cover.mimetype);
    }
  }

  // MP4/AAC
  else if (TagLib::MP4::File *file_aac = dynamic_cast<TagLib::MP4::File*>(fileref->file())) {
    TagLib::MP4::Tag *tag = file_aac->tag();
    if (tag) {
      SetEmbeddedCover(file_aac, tag, cover.data, cover.mimetype);
    }
  }

  // WAV
  else if (TagLib::RIFF::WAV::File *file_wav = dynamic_cast<TagLib::RIFF::WAV::File*>(fileref->file())) {
    if (file_wav->ID3v2Tag()) {
      SetEmbeddedCover(file_wav->ID3v2Tag(), cover.data, cover.mimetype);
    }
  }

  // AIFF
  else if (TagLib::RIFF::AIFF::File *file_aiff = dynamic_cast<TagLib::RIFF::AIFF::File*>(fileref->file())) {
    if (file_aiff->tag()) {
      SetEmbeddedCover(file_aiff->tag(), cover.data, cover.mimetype);
    }
  }

  // DSF, DSDIFF and TrueAudio
  else if (TagLib::ID3v2::Tag *file_id3v2_tag = ID3v2FileTag(fileref->file(), true)) {
    SetEmbeddedCover(file_id3v2_tag, cover.data, cover.mimetype);
  }

  // Not supported.
  else {
    qLog(Error) << "Saving embedded art is not supported for %1" << filename;
    return TaggerResult::ErrorCode::Unsupported;
  }

  const bool saved = SaveFile(&*stream, &*fileref);

  fileref.reset();
  const bool success = CloseWriteStream(&*stream) && saved;
  stream.reset();
  if (success && !write_guard.Commit()) {
    qLog(Error) << "Failed to write edited file back to" << filename;
    return TaggerResult::ErrorCode::FileSaveError;
  }

  return success ? TaggerResult::ErrorCode::Success : TaggerResult::ErrorCode::FileSaveError;

}

TagLib::ID3v2::PopularimeterFrame *TaggerTagLib::GetPOPMFrameFromTag(TagLib::ID3v2::Tag *tag) {

  TagLib::ID3v2::PopularimeterFrame *frame = nullptr;

  // The list is checked for frames, since getting the frames of an ID, like when clearing the play count or the rating, adds an empty list for the ID to the map.
  const TagLib::ID3v2::FrameList &popm_frames = tag->frameList(kID3v2_Popularimeter);
  if (!popm_frames.isEmpty()) {
    frame = dynamic_cast<TagLib::ID3v2::PopularimeterFrame*>(popm_frames.front());
  }

  if (!frame) {
    frame = new TagLib::ID3v2::PopularimeterFrame();
    tag->addFrame(frame);
  }

  return frame;

}

void TaggerTagLib::SetPlaycount(TagLib::ID3v2::Tag *tag, const uint playcount) const {

  if (playcount > 0) {
    SetUserTextFrame(QLatin1String(kID3v2_FMPS_Playcount), QString::number(playcount), tag);
    TagLib::ID3v2::PopularimeterFrame *frame = GetPOPMFrameFromTag(tag);
    if (frame) {
      frame->setCounter(playcount);
    }
  }
  else {
    RemoveUserTextFrames(tag, kID3v2_FMPS_Playcount);
    // The POPM frame also has the rating, so only the play count is cleared, and a frame is not added.
    const TagLib::ID3v2::FrameList popm_frames = tag->frameList(kID3v2_Popularimeter);
    if (!popm_frames.isEmpty()) {
      if (TagLib::ID3v2::PopularimeterFrame *frame = dynamic_cast<TagLib::ID3v2::PopularimeterFrame*>(popm_frames.front())) {
        frame->setCounter(0);
      }
    }
  }

}

void TaggerTagLib::SetPlaycount(TagLib::Ogg::XiphComment *vorbis_comment, const uint playcount) const {

  if (playcount > 0) {
    vorbis_comment->addField(kVorbisComment_FMPS_Playcount, TagLib::String::number(static_cast<int>(playcount)), true);
  }
  else {
    vorbis_comment->removeFields(kVorbisComment_FMPS_Playcount);
  }

}

void TaggerTagLib::SetPlaycount(TagLib::APE::Tag *tag, const uint playcount) const {

  if (playcount > 0) {
    tag->setItem(kAPE_FMPS_Playcount, TagLib::APE::Item(kAPE_FMPS_Playcount, TagLib::String::number(static_cast<int>(playcount))));
  }
  else {
    tag->removeItem(kAPE_FMPS_Playcount);
  }

}

void TaggerTagLib::SetPlaycount(TagLib::MP4::Tag *tag, const uint playcount) const {

  if (playcount > 0) {
    tag->setItem(kMP4_FMPS_Playcount, TagLib::MP4::Item(TagLib::String::number(static_cast<int>(playcount))));
  }
  else {
    tag->removeItem(kMP4_FMPS_Playcount);
  }

}

void TaggerTagLib::SetPlaycount(TagLib::ASF::Tag *tag, const uint playcount) const {

  if (playcount > 0) {
    tag->setAttribute(kASF_FMPS_Playcount, TagLib::ASF::Attribute(QStringToTagLibString(QString::number(playcount))));
  }
  else {
    tag->removeItem(kASF_FMPS_Playcount);
  }

}

TaggerResult TaggerTagLib::SaveSongPlaycount(const QString &filename, const uint playcount) const {

  if (filename.isEmpty()) {
    return TaggerResult::ErrorCode::FilenameMissing;
  }

  qLog(Debug) << "Saving song playcount to" << filename;

  if (!QFile::exists(filename)) {
    qLog(Error) << "File" << filename << "does not exist";
    return TaggerResult::ErrorCode::FileDoesNotExist;
  }

  FileWriteGuard write_guard(filename);
  if (!write_guard.Init()) {
    return TaggerResult::ErrorCode::FileOpenError;
  }

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadWriteStream(write_guard.working_filename()));
  ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull()) {
    qLog(Error) << "TagLib could not open file" << write_guard.working_filename();
    return TaggerResult::ErrorCode::FileOpenError;
  }

  if (TagLib::FLAC::File *flac_file = dynamic_cast<TagLib::FLAC::File*>(fileref->file())) {
    TagLib::Ogg::XiphComment *vorbis_comment = flac_file->xiphComment(true);
    if (vorbis_comment) {
      SetPlaycount(vorbis_comment, playcount);
    }
  }
  else if (TagLib::WavPack::File *wavpack_file = dynamic_cast<TagLib::WavPack::File*>(fileref->file())) {
    TagLib::APE::Tag *tag = wavpack_file->APETag(true);
    if (tag) {
      SetPlaycount(tag, playcount);
    }
  }
  else if (TagLib::APE::File *ape_file = dynamic_cast<TagLib::APE::File*>(fileref->file())) {
    TagLib::APE::Tag *tag = ape_file->APETag(true);
    if (tag) {
      SetPlaycount(tag, playcount);
    }
  }
  else if (TagLib::Ogg::XiphComment *vorbis_comment = dynamic_cast<TagLib::Ogg::XiphComment*>(fileref->file()->tag())) {
    if (vorbis_comment) {
      SetPlaycount(vorbis_comment, playcount);
    }
  }
  else if (TagLib::MPEG::File *mpeg_file = dynamic_cast<TagLib::MPEG::File*>(fileref->file())) {
    TagLib::ID3v2::Tag *tag = mpeg_file->ID3v2Tag(true);
    if (tag) {
      SetPlaycount(tag, playcount);
    }
  }
  else if (TagLib::RIFF::WAV::File *wav_file = dynamic_cast<TagLib::RIFF::WAV::File*>(fileref->file())) {
    TagLib::ID3v2::Tag *tag = wav_file->ID3v2Tag();
    if (tag) {
      SetPlaycount(tag, playcount);
    }
  }
  else if (TagLib::RIFF::AIFF::File *aiff_file = dynamic_cast<TagLib::RIFF::AIFF::File*>(fileref->file())) {
    TagLib::ID3v2::Tag *tag = aiff_file->tag();
    if (tag) {
      SetPlaycount(tag, playcount);
    }
  }
  else if (TagLib::ID3v2::Tag *file_id3v2_tag = ID3v2FileTag(fileref->file(), true)) {
    SetPlaycount(file_id3v2_tag, playcount);
  }
  else if (TagLib::MP4::File *mp4_file = dynamic_cast<TagLib::MP4::File*>(fileref->file())) {
    TagLib::MP4::Tag *tag = mp4_file->tag();
    if (tag) {
      SetPlaycount(tag, playcount);
    }
  }
  else if (TagLib::MPC::File *mpc_file = dynamic_cast<TagLib::MPC::File*>(fileref->file())) {
    TagLib::APE::Tag *tag = mpc_file->APETag(true);
    if (tag) {
      SetPlaycount(tag, playcount);
    }
  }
  else if (TagLib::ASF::File *asf_file = dynamic_cast<TagLib::ASF::File*>(fileref->file())) {
    TagLib::ASF::Tag *tag = asf_file->tag();
    if (tag) {
      SetPlaycount(tag, playcount);
    }
  }
  else {
    return TaggerResult::ErrorCode::Unsupported;
  }

  const bool saved = SaveFile(&*stream, &*fileref);

  fileref.reset();
  const bool success = CloseWriteStream(&*stream) && saved;
  stream.reset();
  if (success && !write_guard.Commit()) {
    qLog(Error) << "Failed to write edited file back to" << filename;
    return TaggerResult::ErrorCode::FileSaveError;
  }

  return success ? TaggerResult::ErrorCode::Success : TaggerResult::ErrorCode::FileSaveError;

}

void TaggerTagLib::SetRating(TagLib::ID3v2::Tag *tag, const float rating) const {

  if (rating > 0.0F) {
    SetUserTextFrame(QLatin1String(kID3v2_FMPS_Rating), QString::number(rating), tag);
    TagLib::ID3v2::PopularimeterFrame *frame = GetPOPMFrameFromTag(tag);
    if (frame) {
      frame->setRating(ConvertToPOPMRating(rating));
    }
  }
  else {
    RemoveUserTextFrames(tag, kID3v2_FMPS_Rating);
    // The POPM frame also has the play count, so only the rating is cleared, and a frame is not added.
    const TagLib::ID3v2::FrameList popm_frames = tag->frameList(kID3v2_Popularimeter);
    if (!popm_frames.isEmpty()) {
      if (TagLib::ID3v2::PopularimeterFrame *frame = dynamic_cast<TagLib::ID3v2::PopularimeterFrame*>(popm_frames.front())) {
        frame->setRating(0);
      }
    }
  }

}

void TaggerTagLib::SetRating(TagLib::Ogg::XiphComment *vorbis_comment, const float rating) const {

  if (rating > 0.0F) {
    vorbis_comment->addField(kVorbisComment_FMPS_Rating, QStringToTagLibString(QString::number(rating)), true);
  }
  else {
    vorbis_comment->removeFields(kVorbisComment_FMPS_Rating);
  }

}

void TaggerTagLib::SetRating(TagLib::APE::Tag *tag, const float rating) const {

  if (rating > 0.0F) {
    tag->setItem(kAPE_FMPS_Rating, TagLib::APE::Item(kAPE_FMPS_Rating, TagLib::StringList(QStringToTagLibString(QString::number(rating)))));
  }
  else {
    tag->removeItem(kAPE_FMPS_Rating);
  }

}

void TaggerTagLib::SetRating(TagLib::MP4::Tag *tag, const float rating) const {

  if (rating > 0.0F) {
    tag->setItem(kMP4_FMPS_Rating, TagLib::StringList(QStringToTagLibString(QString::number(rating))));
  }
  else {
    tag->removeItem(kMP4_FMPS_Rating);
  }

}

void TaggerTagLib::SetRating(TagLib::ASF::Tag *tag, const float rating) const {

  // Replace any existing values, adding would keep the old value first.
  if (rating > 0.0F) {
    tag->setAttribute(kASF_FMPS_Rating, TagLib::ASF::Attribute(QStringToTagLibString(QString::number(rating))));
  }
  else {
    tag->removeItem(kASF_FMPS_Rating);
  }

}

TaggerResult TaggerTagLib::SaveSongRating(const QString &filename, const float rating) const {

  if (filename.isEmpty()) {
    return TaggerResult::ErrorCode::FilenameMissing;
  }

  qLog(Debug) << "Saving song rating to" << filename;

  if (!QFile::exists(filename)) {
    qLog(Error) << "File" << filename << "does not exist";
    return TaggerResult::ErrorCode::FileDoesNotExist;
  }

  // A rating of 0 or less clears the rating, the file is only written when it has a rating, so clearing the rating of songs without a rating, like when the ratings of all songs are saved to the files, doesn't write the files.
  if (rating <= 0.0F) {
    Song song;
    const TaggerResult result = ReadFile(filename, song);
    if (!result.success()) {
      return result;
    }
    if (song.rating() <= 0.0F) {
      return TaggerResult::ErrorCode::Success;
    }
  }

  FileWriteGuard write_guard(filename);
  if (!write_guard.Init()) {
    return TaggerResult::ErrorCode::FileOpenError;
  }

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadWriteStream(write_guard.working_filename()));
  ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull()) {
    qLog(Error) << "TagLib could not open file" << write_guard.working_filename();
    return TaggerResult::ErrorCode::FileOpenError;
  }

  if (TagLib::FLAC::File *flac_file = dynamic_cast<TagLib::FLAC::File*>(fileref->file())) {
    TagLib::Ogg::XiphComment *vorbis_comment = flac_file->xiphComment(true);
    if (vorbis_comment) {
      SetRating(vorbis_comment, rating);
    }
  }
  else if (TagLib::WavPack::File *wavpack_file = dynamic_cast<TagLib::WavPack::File*>(fileref->file())) {
    TagLib::APE::Tag *tag = wavpack_file->APETag(true);
    if (tag) {
      SetRating(tag, rating);
    }
  }
  else if (TagLib::APE::File *ape_file = dynamic_cast<TagLib::APE::File*>(fileref->file())) {
    TagLib::APE::Tag *tag = ape_file->APETag(true);
    if (tag) {
      SetRating(tag, rating);
    }
  }
  else if (TagLib::Ogg::XiphComment *vorbis_comment = dynamic_cast<TagLib::Ogg::XiphComment*>(fileref->file()->tag())) {
    SetRating(vorbis_comment, rating);
  }
  else if (TagLib::MPEG::File *mpeg_file = dynamic_cast<TagLib::MPEG::File*>(fileref->file())) {
    TagLib::ID3v2::Tag *tag = mpeg_file->ID3v2Tag(true);
    if (tag) {
      SetRating(tag, rating);
    }
  }
  else if (TagLib::RIFF::WAV::File *wav_file = dynamic_cast<TagLib::RIFF::WAV::File*>(fileref->file())) {
    TagLib::ID3v2::Tag *tag = wav_file->ID3v2Tag();
    if (tag) {
      SetRating(tag, rating);
    }
  }
  else if (TagLib::RIFF::AIFF::File *aiff_file = dynamic_cast<TagLib::RIFF::AIFF::File*>(fileref->file())) {
    TagLib::ID3v2::Tag *tag = aiff_file->tag();
    if (tag) {
      SetRating(tag, rating);
    }
  }
  else if (TagLib::ID3v2::Tag *file_id3v2_tag = ID3v2FileTag(fileref->file(), true)) {
    SetRating(file_id3v2_tag, rating);
  }
  else if (TagLib::MP4::File *mp4_file = dynamic_cast<TagLib::MP4::File*>(fileref->file())) {
    TagLib::MP4::Tag *tag = mp4_file->tag();
    if (tag) {
      SetRating(tag, rating);
    }
  }
  else if (TagLib::ASF::File *asf_file = dynamic_cast<TagLib::ASF::File*>(fileref->file())) {
    TagLib::ASF::Tag *tag = asf_file->tag();
    if (tag) {
      SetRating(tag, rating);
    }
  }
  else if (TagLib::MPC::File *mpc_file = dynamic_cast<TagLib::MPC::File*>(fileref->file())) {
    TagLib::APE::Tag *tag = mpc_file->APETag(true);
    if (tag) {
      SetRating(tag, rating);
    }
  }
  else {
    qLog(Error) << "Unsupported file for saving rating for" << filename;
    return TaggerResult::ErrorCode::Unsupported;
  }

  const bool saved = SaveFile(&*stream, &*fileref);
  if (!saved) {
    qLog(Error) << "TagLib hasn't been able to save file" << write_guard.working_filename();
  }

  fileref.reset();
  const bool success = CloseWriteStream(&*stream) && saved;
  stream.reset();
  if (success && !write_guard.Commit()) {
    qLog(Error) << "Failed to write edited file back to" << filename;
    return TaggerResult::ErrorCode::FileSaveError;
  }

  return success ? TaggerResult::ErrorCode::Success : TaggerResult::ErrorCode::FileSaveError;

}

void TaggerTagLib::SetLyrics(TagLib::Ogg::XiphComment *vorbis_comment, const QString &lyrics, const bool plain_lyrics_in_lyrics) const {

  // Lyrics which are valid LRC would be read back from LYRICS as synchronized lyrics.
  if (plain_lyrics_in_lyrics && !lyrics.isEmpty() && !IsSyncedLyrics(lyrics) && (!vorbis_comment->contains(kVorbisComment_Lyrics) || HasPlainLyrics(vorbis_comment, kVorbisComment_Lyrics))) {
    vorbis_comment->addField(kVorbisComment_Lyrics, QStringToTagLibString(lyrics), true);
    vorbis_comment->removeFields(kVorbisComment_UnsyncedLyrics);
    if (HasPlainLyrics(vorbis_comment, kVorbisComment_SyncedLyrics)) {
      vorbis_comment->removeFields(kVorbisComment_SyncedLyrics);
    }
    return;
  }

  vorbis_comment->addField(kVorbisComment_UnsyncedLyrics, QStringToTagLibString(lyrics), true);

  // Plain lyrics in LYRICS and SYNCEDLYRICS are replaced by UNSYNCEDLYRICS, synchronized lyrics in them are left alone.
  if (HasPlainLyrics(vorbis_comment, kVorbisComment_Lyrics)) {
    vorbis_comment->removeFields(kVorbisComment_Lyrics);
  }
  if (HasPlainLyrics(vorbis_comment, kVorbisComment_SyncedLyrics)) {
    vorbis_comment->removeFields(kVorbisComment_SyncedLyrics);
  }

}

void TaggerTagLib::SetLyrics(TagLib::APE::Tag *tag, const QString &lyrics) const {

  tag->addValue(kAPE_Lyrics, QStringToTagLibString(lyrics), true);

}

void TaggerTagLib::SetLyrics(TagLib::MP4::Tag *tag, const QString &lyrics) const {

  SetMP4TextItem(tag, kMP4_Lyrics, lyrics);

}

void TaggerTagLib::SetLyrics(TagLib::ASF::Tag *tag, const QString &lyrics) const {

  SetAsfAttribute(tag, kASF_Lyrics, lyrics);

}

bool TaggerTagLib::SetSyncedLyrics(TagLib::Ogg::XiphComment *vorbis_comment, const QString &synced_lyrics, const bool plain_lyrics_in_lyrics) const {

  // LYRICS which is not valid LRC is read back as plain lyrics, so do not save it.
  const std::optional<Utilities::LRCLines> lrc_lines = Utilities::ParseLRC(synced_lyrics);
  if (!lrc_lines.has_value()) {
    qLog(Error) << "Synchronized lyrics are not valid LRC, not saving tags";
    return false;
  }

  // Synchronized lyrics are written to LYRICS, so move plain lyrics in it to UNSYNCEDLYRICS instead of overwriting them, unless UNSYNCEDLYRICS already has the lyrics which are read.
  // Plain lyrics in SYNCEDLYRICS, which is removed, are moved the same way, after LYRICS, since plain lyrics in LYRICS are read first.
  for (const char *field : {kVorbisComment_Lyrics, kVorbisComment_SyncedLyrics}) {
    if (HasPlainLyrics(vorbis_comment, field) && !vorbis_comment->contains(kVorbisComment_UnsyncedLyrics)) {
      vorbis_comment->addField(kVorbisComment_UnsyncedLyrics, vorbis_comment->fieldListMap()[field].front(), true);
    }
  }
  vorbis_comment->removeFields(kVorbisComment_SyncedLyrics);
  // LRC without lines, such as only whitespace, clears the synchronized lyrics.
  vorbis_comment->addField(kVorbisComment_Lyrics, lrc_lines->isEmpty() ? TagLib::String() : QStringToTagLibString(synced_lyrics), true);

  // LYRICS is free for the plain lyrics.
  if (plain_lyrics_in_lyrics && lrc_lines->isEmpty() && vorbis_comment->contains(kVorbisComment_UnsyncedLyrics)) {
    const QString lyrics = TagLibStringToQString(vorbis_comment->fieldListMap()[kVorbisComment_UnsyncedLyrics].front());
    SetLyrics(vorbis_comment, lyrics, plain_lyrics_in_lyrics);
  }

  return true;

}

void TaggerTagLib::SetSyncedLyrics(TagLib::APE::Tag *tag, const QString &synced_lyrics) const {

  if (synced_lyrics.isEmpty()) {
    tag->removeItem(kAPE_SyncedLyrics);
  }
  else {
    tag->setItem(kAPE_SyncedLyrics, TagLib::APE::Item(kAPE_SyncedLyrics, QStringToTagLibString(synced_lyrics)));
  }

}

TaggerResult TaggerTagLib::SaveSongLyrics(const QString &filename, const QString &lyrics) const {

  return SaveLyricsToFile(filename, lyrics, false);

}

TaggerResult TaggerTagLib::SaveSongSyncedLyrics(const QString &filename, const QString &synced_lyrics) const {

  return SaveLyricsToFile(filename, synced_lyrics, true);

}

TaggerResult TaggerTagLib::SaveLyricsToFile(const QString &filename, const QString &lyrics, const bool synced) const {

  if (filename.isEmpty()) {
    return TaggerResult::ErrorCode::FilenameMissing;
  }

  qLog(Debug) << "Saving song" << (synced ? "synchronized lyrics" : "lyrics") << "to" << filename;

  if (!QFile::exists(filename)) {
    qLog(Error) << "File" << filename << "does not exist";
    return TaggerResult::ErrorCode::FileDoesNotExist;
  }

  FileWriteGuard write_guard(filename);
  if (!write_guard.Init()) {
    return TaggerResult::ErrorCode::FileOpenError;
  }

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadWriteStream(write_guard.working_filename()));
  ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull()) {
    qLog(Error) << "TagLib could not open file" << write_guard.working_filename();
    return TaggerResult::ErrorCode::FileOpenError;
  }

  // Synchronized lyrics are only supported in Vorbis comments, APE and ID3v2 tags.
  bool id3v2 = false;
  TagLib::ID3v2::Tag *id3v2_tag = nullptr;
  if (TagLib::FLAC::File *flac_file = dynamic_cast<TagLib::FLAC::File*>(fileref->file())) {
    if (TagLib::Ogg::XiphComment *vorbis_comment = flac_file->xiphComment(true)) {
      if (synced) {
        if (!SetSyncedLyrics(vorbis_comment, lyrics, true)) {
          return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Synchronized lyrics are not valid LRC"));
        }
      }
      else {
        SetLyrics(vorbis_comment, lyrics, true);
      }
    }
  }
  else if (TagLib::WavPack::File *wavpack_file = dynamic_cast<TagLib::WavPack::File*>(fileref->file())) {
    if (TagLib::APE::Tag *tag = wavpack_file->APETag(true)) {
      if (synced) SetSyncedLyrics(tag, lyrics);
      else SetLyrics(tag, lyrics);
    }
  }
  else if (TagLib::APE::File *ape_file = dynamic_cast<TagLib::APE::File*>(fileref->file())) {
    if (TagLib::APE::Tag *tag = ape_file->APETag(true)) {
      if (synced) SetSyncedLyrics(tag, lyrics);
      else SetLyrics(tag, lyrics);
    }
  }
  else if (TagLib::MPC::File *mpc_file = dynamic_cast<TagLib::MPC::File*>(fileref->file())) {
    if (TagLib::APE::Tag *tag = mpc_file->APETag(true)) {
      if (synced) SetSyncedLyrics(tag, lyrics);
      else SetLyrics(tag, lyrics);
    }
  }
  else if (TagLib::Ogg::XiphComment *vorbis_comment = dynamic_cast<TagLib::Ogg::XiphComment*>(fileref->file()->tag())) {
    const bool plain_lyrics_in_lyrics = PlainLyricsInLyricsField(fileref->file());
    if (synced) {
      if (!SetSyncedLyrics(vorbis_comment, lyrics, plain_lyrics_in_lyrics)) {
        return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Synchronized lyrics are not valid LRC"));
      }
    }
    else {
      SetLyrics(vorbis_comment, lyrics, plain_lyrics_in_lyrics);
    }
  }
  else if (TagLib::MPEG::File *mpeg_file = dynamic_cast<TagLib::MPEG::File*>(fileref->file())) {
    id3v2 = true;
    id3v2_tag = mpeg_file->ID3v2Tag(true);
  }
  else if (TagLib::RIFF::WAV::File *wav_file = dynamic_cast<TagLib::RIFF::WAV::File*>(fileref->file())) {
    id3v2 = true;
    id3v2_tag = wav_file->ID3v2Tag();
  }
  else if (TagLib::RIFF::AIFF::File *aiff_file = dynamic_cast<TagLib::RIFF::AIFF::File*>(fileref->file())) {
    id3v2 = true;
    id3v2_tag = aiff_file->tag();
  }
  else if (TagLib::ID3v2::Tag *file_id3v2_tag = ID3v2FileTag(fileref->file(), true)) {
    id3v2 = true;
    id3v2_tag = file_id3v2_tag;
  }
  else if (TagLib::MP4::File *mp4_file = dynamic_cast<TagLib::MP4::File*>(fileref->file())) {
    if (synced) {
      qLog(Error) << "Saving synchronized lyrics is not supported for" << filename;
      return TaggerResult::ErrorCode::Unsupported;
    }
    if (TagLib::MP4::Tag *tag = mp4_file->tag()) {
      SetLyrics(tag, lyrics);
    }
  }
  else if (TagLib::ASF::File *asf_file = dynamic_cast<TagLib::ASF::File*>(fileref->file())) {
    if (synced) {
      qLog(Error) << "Saving synchronized lyrics is not supported for" << filename;
      return TaggerResult::ErrorCode::Unsupported;
    }
    if (TagLib::ASF::Tag *tag = asf_file->tag()) {
      SetLyrics(tag, lyrics);
    }
  }
  else {
    qLog(Error) << "Unsupported file for saving" << (synced ? "synchronized lyrics" : "lyrics") << "for" << filename;
    return TaggerResult::ErrorCode::Unsupported;
  }

  // TagLib always returns an ID3v2 tag for these files, but do not report success if nothing could be written.
  if (id3v2 && !id3v2_tag) {
    qLog(Error) << "No ID3v2 tag available for saving" << (synced ? "synchronized lyrics" : "lyrics") << "to" << filename;
    return TaggerResult::ErrorCode::FileSaveError;
  }

  if (id3v2_tag) {
    if (synced) {
      if (!SetSyncLyricsFrame(lyrics, id3v2_tag)) {
        return TaggerResult(TaggerResult::ErrorCode::CustomError, QObject::tr("Synchronized lyrics are not valid LRC"));
      }
    }
    else {
      SetUnsyncLyricsFrame(lyrics, id3v2_tag);
    }
  }

  const bool saved = SaveFile(&*stream, &*fileref);
  if (!saved) {
    qLog(Error) << "TagLib hasn't been able to save file" << write_guard.working_filename();
  }

  fileref.reset();
  const bool success = CloseWriteStream(&*stream) && saved;
  stream.reset();
  if (success && !write_guard.Commit()) {
    qLog(Error) << "Failed to write edited file back to" << filename;
    return TaggerResult::ErrorCode::FileSaveError;
  }

  return success ? TaggerResult::ErrorCode::Success : TaggerResult::ErrorCode::FileSaveError;

}

void TaggerTagLib::ReadProperties(TagLib::File *file, QMap<QString, QStringList> *properties) {

  properties->clear();
  const TagLib::PropertyMap map = file->properties();
  for (TagLib::PropertyMap::ConstIterator it = map.begin(); it != map.end(); ++it) {
    QStringList values;
    for (const TagLib::String &value : it->second) {
      values << TagLibStringToQString(value);
    }
    properties->insert(TagLibStringToQString(it->first).toUpper(), values);
  }

  // TagLib 1 only reads the MP4 freeform items it knows as properties, the others, like ReplayGain and own fields of taggers, are added here.
  if (TagLib::MP4::File *file_mp4 = dynamic_cast<TagLib::MP4::File*>(file)) {
    const QMap<QString, TagLib::String> items = MP4UnsupportedFreeformItems(file_mp4);
    for (QMap<QString, TagLib::String>::const_iterator it = items.constBegin(); it != items.constEnd(); ++it) {
      if (properties->contains(it.key())) continue;
      QStringList values;
      const TagLib::StringList item_values = file_mp4->tag()->item(it.value()).toStringList();
      for (const TagLib::String &value : item_values) {
        values << TagLibStringToQString(value);
      }
      if (!values.isEmpty()) properties->insert(it.key(), values);
    }
    // TagLib 2 reads all freeform items as properties, with the item name as key, like "ACOUSTID ID" and "ORIGINAL YEAR".
    const QMap<QString, QString> &names = MP4FreeformNames();
    for (QMap<QString, QString>::const_iterator it = names.constBegin(); it != names.constEnd(); ++it) {
      const QString name_key = it.value().toUpper();
      if (name_key != it.key() && properties->contains(name_key) && !properties->contains(it.key())) {
        properties->insert(it.key(), properties->take(name_key));
      }
    }
  }

}

const char TaggerTagLib::kRawTagPrefix[] = "ASF:";

namespace {

// The tags of the content description, which are not attributes, and can't have the same key as an attribute.
constexpr char kRawASFTitle[] = "ASF:Content Description/Title";
constexpr char kRawASFAuthor[] = "ASF:Content Description/Author";
constexpr char kRawASFCopyright[] = "ASF:Content Description/Copyright";
constexpr char kRawASFDescription[] = "ASF:Content Description/Description";
constexpr char kRawASFRating[] = "ASF:Content Description/Rating";
constexpr char kASF_Picture[] = "WM/Picture";

// The type, language, stream and value of the attribute.
QString RawASFAttribute(const TagLib::ASF::Attribute &attribute) {

  QString value;
  switch (attribute.type()) {
    case TagLib::ASF::Attribute::UnicodeType:
      value = QString::fromUtf8(attribute.toString().toCString(true));
      break;
    case TagLib::ASF::Attribute::BoolType:
      value = QString::number(attribute.toBool() ? 1 : 0);
      break;
    case TagLib::ASF::Attribute::DWordType:
      value = QString::number(attribute.toUInt());
      break;
    case TagLib::ASF::Attribute::QWordType:
      value = QString::number(attribute.toULongLong());
      break;
    case TagLib::ASF::Attribute::WordType:
      value = QString::number(attribute.toUShort());
      break;
    case TagLib::ASF::Attribute::BytesType:
    case TagLib::ASF::Attribute::GuidType:{
      const TagLib::ByteVector data = attribute.toByteVector();
      value = QString::fromLatin1(QByteArray(data.data(), static_cast<qsizetype>(data.size())).toBase64());
      break;
    }
  }

  return QStringLiteral("%1 %2 %3 ").arg(static_cast<int>(attribute.type())).arg(attribute.language()).arg(attribute.stream()) + value;

}

std::optional<TagLib::ASF::Attribute> ASFAttributeFromRaw(const QString &raw) {

  const qsizetype type_end = raw.indexOf(u' ');
  const qsizetype language_end = raw.indexOf(u' ', type_end + 1);
  const qsizetype stream_end = raw.indexOf(u' ', language_end + 1);
  if (type_end < 0 || language_end < 0 || stream_end < 0) return std::nullopt;

  const QString value = raw.mid(stream_end + 1);
  TagLib::ASF::Attribute attribute;
  switch (raw.left(type_end).toInt()) {
    case TagLib::ASF::Attribute::UnicodeType:
      attribute = TagLib::ASF::Attribute(TagLib::String(value.toUtf8().constData(), TagLib::String::UTF8));
      break;
    case TagLib::ASF::Attribute::BoolType:
      attribute = TagLib::ASF::Attribute(value.toInt() != 0);
      break;
    case TagLib::ASF::Attribute::DWordType:
      attribute = TagLib::ASF::Attribute(static_cast<unsigned int>(value.toUInt()));
      break;
    case TagLib::ASF::Attribute::QWordType:
      attribute = TagLib::ASF::Attribute(static_cast<unsigned long long>(value.toULongLong()));
      break;
    case TagLib::ASF::Attribute::WordType:
      attribute = TagLib::ASF::Attribute(static_cast<unsigned short>(value.toUShort()));
      break;
    case TagLib::ASF::Attribute::BytesType:{
      const QByteArray data = QByteArray::fromBase64(value.toLatin1());
      attribute = TagLib::ASF::Attribute(TagLib::ByteVector(data.constData(), static_cast<unsigned int>(data.size())));
      break;
    }
    default:
      // TagLib can't create GUID attributes, they are kept by the caller.
      return std::nullopt;
  }
  attribute.setLanguage(raw.mid(type_end + 1, language_end - type_end - 1).toInt());
  attribute.setStream(raw.mid(language_end + 1, stream_end - language_end - 1).toInt());

  return attribute;

}

}  // namespace

void TaggerTagLib::ReadRawTags(const TagLib::ASF::Tag *tag, QMap<QString, QStringList> *properties) {

  const auto insert_text = [properties](const char *key, const TagLib::String &text) {
    if (!text.isEmpty()) properties->insert(QLatin1String(key), QStringList() << TagLibStringToQString(text));
  };
  // Also without a title, so there is always a tag, which shows that these are the tags as they are in the file.
  properties->insert(QLatin1String(kRawASFTitle), QStringList() << TagLibStringToQString(tag->title()));
  insert_text(kRawASFAuthor, tag->artist());
  insert_text(kRawASFCopyright, tag->copyright());
  insert_text(kRawASFDescription, tag->comment());
  insert_text(kRawASFRating, tag->rating());

  const TagLib::ASF::AttributeListMap &attributes_map = tag->attributeListMap();
  for (TagLib::ASF::AttributeListMap::ConstIterator it = attributes_map.begin(); it != attributes_map.end(); ++it) {
    if (it->first == kASF_Picture || it->second.isEmpty()) continue;
    QStringList values;
    for (const TagLib::ASF::Attribute &attribute : it->second) {
      values << RawASFAttribute(attribute);
    }
    properties->insert(QLatin1String(kRawTagPrefix) + TagLibStringToQString(it->first), values);
  }

}

void TaggerTagLib::SetRawTags(TagLib::ASF::Tag *tag, const QMap<QString, QStringList> &properties) {

  QMap<QString, QStringList> current_properties;
  ReadRawTags(tag, &current_properties);

  const auto text = [&properties](const char *key) { return QStringToTagLibString(properties.value(QLatin1String(key)).value(0)); };
  tag->setTitle(text(kRawASFTitle));
  tag->setArtist(text(kRawASFAuthor));
  tag->setCopyright(text(kRawASFCopyright));
  tag->setComment(text(kRawASFDescription));
  tag->setRating(text(kRawASFRating));

  const QString content_description_prefix = QLatin1String(kRawTagPrefix) + u"Content Description/"_s;
  const QStringList current_keys = current_properties.keys();
  for (const QString &key : current_keys) {
    if (key.startsWith(content_description_prefix) || properties.contains(key)) continue;
    tag->removeItem(QStringToTagLibString(key.mid(static_cast<qsizetype>(qstrlen(kRawTagPrefix)))));
  }
  for (QMap<QString, QStringList>::const_iterator it = properties.constBegin(); it != properties.constEnd(); ++it) {
    if (!it.key().startsWith(QLatin1String(kRawTagPrefix)) || it.key().startsWith(content_description_prefix)) continue;
    // Not set again when it's the same, so an attribute which can't be created is kept.
    if (current_properties.value(it.key()) == it.value()) continue;
    TagLib::ASF::AttributeList attributes;
    for (const QString &value : it.value()) {
      if (const std::optional<TagLib::ASF::Attribute> attribute = ASFAttributeFromRaw(value)) attributes.append(*attribute);
    }
    tag->setAttribute(QStringToTagLibString(it.key().mid(static_cast<qsizetype>(qstrlen(kRawTagPrefix)))), attributes);
  }

}

TaggerResult TaggerTagLib::ReadRawTags(const QString &filename, QMap<QString, QStringList> *properties) const {

  if (filename.isEmpty()) {
    return TaggerResult::ErrorCode::FilenameMissing;
  }

  if (!QFile::exists(filename)) {
    return TaggerResult::ErrorCode::FileDoesNotExist;
  }

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadOnlyStream(filename));
  ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull() || !fileref->file()) {
    qLog(Error) << "TagLib could not open file" << filename;
    return TaggerResult::ErrorCode::FileOpenError;
  }

  if (const TagLib::ASF::File *file_asf = dynamic_cast<TagLib::ASF::File*>(fileref->file()); file_asf && file_asf->tag()) {
    ReadRawTags(file_asf->tag(), properties);
  }

  return TaggerResult::ErrorCode::Success;

}

TagLib::PropertyMap TaggerTagLib::SetProperties(TagLib::File *file, const QMap<QString, QStringList> &properties) {

  // The tags as they were in the file replace everything the text tags would set.
  if (TagLib::ASF::File *file_asf = dynamic_cast<TagLib::ASF::File*>(file); file_asf && file_asf->tag() && std::any_of(properties.keyBegin(), properties.keyEnd(), [](const QString &key) { return key.startsWith(QLatin1String(kRawTagPrefix)); })) {
    SetRawTags(file_asf->tag(), properties);
    return TagLib::PropertyMap();
  }

  TagLib::PropertyMap map;
  for (QMap<QString, QStringList>::const_iterator it = properties.constBegin(); it != properties.constEnd(); ++it) {
    const QString key = it.key().trimmed().toUpper();
    if (key.isEmpty()) continue;
    TagLib::StringList values;
    for (const QString &value : it.value()) {
      values.append(QStringToTagLibString(value));
    }
    if (values.isEmpty()) continue;
    map.insert(QStringToTagLibString(key), values);
  }

  TagLib::PropertyMap rejected;
  if (TagLib::MP4::File *file_mp4 = dynamic_cast<TagLib::MP4::File*>(file); file_mp4 && file_mp4->tag()) {
    const QMap<QString, TagLib::String> previous_items = MP4UnsupportedFreeformItems(file_mp4);
    rejected = SetMP4FreeformItems(file_mp4->tag(), SetMP4Properties(file_mp4, map), previous_items);
  }
  else {
    rejected = file->setProperties(map);
  }

#ifdef HAVE_TAGLIB_DSDIFFFILE
  // TagLib only sets the properties of the ID3v2 tag, the title and artist in the DIIN chunk would keep the previous values.
  if (TagLib::DSDIFF::File *file_dsdiff = dynamic_cast<TagLib::DSDIFF::File*>(file)) {
    if (TagLib::DSDIFF::DIIN::Tag *diin_tag = file_dsdiff->DIINTag()) {
      const TagLib::ID3v2::Tag *id3v2_tag = file_dsdiff->ID3v2Tag(true);
      diin_tag->setTitle(id3v2_tag->title());
      diin_tag->setArtist(id3v2_tag->artist());
    }
  }
#endif

  return rejected;

}

TaggerResult TaggerTagLib::ReadProperties(const QString &filename, QMap<QString, QStringList> *properties) const {

  if (filename.isEmpty()) {
    return TaggerResult::ErrorCode::FilenameMissing;
  }

  if (!QFile::exists(filename)) {
    return TaggerResult::ErrorCode::FileDoesNotExist;
  }

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadOnlyStream(filename));
  ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull() || !fileref->file()) {
    qLog(Error) << "TagLib could not open file" << filename;
    return TaggerResult::ErrorCode::FileOpenError;
  }

  ReadProperties(fileref->file(), properties);

  return TaggerResult::ErrorCode::Success;

}

TaggerResult TaggerTagLib::WriteProperties(const QString &filename, const QMap<QString, QStringList> &properties, QStringList *unsupported_keys) const {

  if (filename.isEmpty()) {
    return TaggerResult::ErrorCode::FilenameMissing;
  }

  qLog(Debug) << "Writing properties to" << filename;

  if (!QFile::exists(filename)) {
    return TaggerResult::ErrorCode::FileDoesNotExist;
  }

  FileWriteGuard write_guard(filename);
  if (!write_guard.Init()) {
    return TaggerResult::ErrorCode::FileOpenError;
  }

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadWriteStream(write_guard.working_filename()));
  ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull() || !fileref->file()) {
    qLog(Error) << "TagLib could not open file" << write_guard.working_filename();
    return TaggerResult::ErrorCode::FileOpenError;
  }

  const TagLib::PropertyMap rejected = SetProperties(fileref->file(), properties);
  if (unsupported_keys) {
    unsupported_keys->clear();
    for (TagLib::PropertyMap::ConstIterator it = rejected.begin(); it != rejected.end(); ++it) {
      *unsupported_keys << TagLibStringToQString(it->first);
    }
  }

  const bool saved = SaveFile(&*stream, &*fileref);
  if (!saved) {
    qLog(Error) << "TagLib hasn't been able to save file" << write_guard.working_filename();
  }

  fileref.reset();
  const bool success = CloseWriteStream(&*stream) && saved;
  stream.reset();
  if (success && !write_guard.Commit()) {
    qLog(Error) << "Failed to write edited file back to" << filename;
    return TaggerResult::ErrorCode::FileSaveError;
  }

  return success ? TaggerResult::ErrorCode::Success : TaggerResult::ErrorCode::FileSaveError;

}

TaggerResult TaggerTagLib::CopyTags(const QString &input, const QString &output, QStringList *unsupported_keys) const {

  if (unsupported_keys) unsupported_keys->clear();

  // Read everything from the input, and close it.
  Song song;
  const TaggerResult song_result = ReadFile(input, song);
  if (!song_result.success()) return song_result;

  // With the MP4 freeform items which TagLib 1 doesn't read as properties, like ReplayGain and own fields of other taggers.
  QMap<QString, QStringList> properties;
  const TaggerResult properties_result = ReadProperties(input, &properties);
  if (!properties_result.success()) return properties_result;

  PictureList pictures;
  {
    ScopedPtr<TagLib::IOStream> stream(factory_->GetReadOnlyStream(input));
    ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
    if (!fileref || fileref->isNull() || !fileref->file()) {
      qLog(Error) << "TagLib could not open file" << input;
      return TaggerResult::ErrorCode::FileOpenError;
    }
    pictures = ReadPictures(fileref->file());
  }

  // These describe the encoding of the input, the gapless information would be wrong for the output.
  static const QStringList kEncodingKeys = { u"ENCODER"_s, u"ENCODER_OPTIONS"_s, u"ENCODING"_s, u"ITUNSMPB"_s, u"ITUNNORM"_s, u"ITUNPGAP"_s, u"COMMENT:ITUNSMPB"_s, u"COMMENT:ITUNNORM"_s, u"COMMENT:ITUNPGAP"_s };
  for (const QString &key : kEncodingKeys) {
    properties.remove(key);
  }

  // The lyrics are saved separately, other lyrics, like a translation in ID3v2, are kept.
  for (const char *field : {kVorbisComment_Lyrics, kVorbisComment_UnsyncedLyrics, kVorbisComment_SyncedLyrics}) {
    properties.remove(QLatin1String(field));
  }
  properties.removeIf([&song](const QMap<QString, QStringList>::iterator it) { return it.key().startsWith("LYRICS:"_L1) && it.value() == QStringList(song.lyrics()); });

  // TagLib reads the musician credits of ID3v2 as a field for each instrument, Vorbis comments and MP4 have the instrument after the name.
  const QStringList keys = properties.keys();
  for (const QString &key : keys) {
    if (!key.startsWith("PERFORMER:"_L1)) continue;
    const QString instrument = key.mid(10).toLower();
    const QStringList performers = properties.take(key);
    for (const QString &performer : performers) {
      properties[QLatin1String(kVorbisComment_Performer)] << (instrument.isEmpty() ? performer : u"%1 (%2)"_s.arg(performer, instrument));
    }
  }

  // ID3v2 has the grouping in the frame which TagLib 1 reads as the work.
  const QLatin1String grouping_key(kVorbisComment_Grouping1);
  if (!song.grouping().isEmpty() && !properties.contains(grouping_key) && properties.value(u"WORK"_s) == QStringList(song.grouping())) {
    properties.insert(grouping_key, properties.take(u"WORK"_s));
  }

  // Fields which are read from other frames, items or attributes than the ones TagLib knows.
  const auto add_missing = [&properties](const char *key, const QString &value) {
    if (!value.isEmpty() && !properties.contains(QLatin1String(key))) properties.insert(QLatin1String(key), QStringList() << value);
  };
  add_missing(kVorbisComment_AlbumArtist1, song.albumartist());
  add_missing(kVorbisComment_Composer, song.composer());
  add_missing(kVorbisComment_Performer, song.performer());
  add_missing(kVorbisComment_Grouping1, song.grouping());
  add_missing(kVorbisComment_Disc, song.disc() > 0 ? QString::number(song.disc()) : QString());
  add_missing(kVorbisComment_OriginalYear1, song.originalyear() > 0 ? QString::number(song.originalyear()) : QString());
  add_missing(kVorbisComment_BPM, song.bpm() > 0 ? QString::number(song.bpm()) : QString());
  add_missing(kVorbisComment_Mood, song.mood());
  add_missing(kVorbisComment_Initial_Key, song.initial_key());
  add_missing(kVorbisComment_AcoustId, song.acoustid_id());
  add_missing(kVorbisComment_AcoustId_Fingerprint, song.acoustid_fingerprint());
  add_missing(kVorbisComment_MusicBrainz_AlbumArtistId, song.musicbrainz_album_artist_id());
  add_missing(kVorbisComment_MusicBrainz_ArtistId, song.musicbrainz_artist_id());
  add_missing(kVorbisComment_MusicBrainz_OriginalArtistId, song.musicbrainz_original_artist_id());
  add_missing(kVorbisComment_MusicBrainz_AlbumId, song.musicbrainz_album_id());
  add_missing(kVorbisComment_MusicBrainz_OriginalAlbumId, song.musicbrainz_original_album_id());
  add_missing(kVorbisComment_MusicBrainz_TackId, song.musicbrainz_recording_id());
  add_missing(kVorbisComment_MusicBrainz_ReleaseTrackId, song.musicbrainz_track_id());
  add_missing(kVorbisComment_MusicBrainz_DiscId, song.musicbrainz_disc_id());
  add_missing(kVorbisComment_MusicBrainz_ReleaseGroupId, song.musicbrainz_release_group_id());
  add_missing(kVorbisComment_MusicBrainz_WorkId, song.musicbrainz_work_id());
  add_missing(kVorbisComment_FMPS_Playcount, song.playcount() > 0 ? QString::number(song.playcount()) : QString());
  add_missing(kVorbisComment_FMPS_Rating, song.rating() > 0 ? QString::number(song.rating()) : QString());

  // Write to the output.
  FileWriteGuard write_guard(output);
  if (!write_guard.Init()) {
    return TaggerResult::ErrorCode::FileOpenError;
  }

  ScopedPtr<TagLib::IOStream> stream(factory_->GetReadWriteStream(write_guard.working_filename()));
  ScopedPtr<TagLib::FileRef> fileref(factory_->GetFileRef(&*stream));
  if (!fileref || fileref->isNull() || !fileref->file()) {
    qLog(Error) << "TagLib could not open file" << write_guard.working_filename();
    return TaggerResult::ErrorCode::FileOpenError;
  }

  // The R128 gain tags of an Opus input are relative to the output gain, which the decoder applied to the audio of the output, ReplayGain tags in Opus files are not valid.
  const bool r128_input = song.filetype() == Song::FileType::OggOpus;

  TagLib::PropertyMap rejected;
  TagLib::FLAC::File *file_flac = dynamic_cast<TagLib::FLAC::File*>(fileref->file());
  TagLib::MP4::File *file_mp4 = dynamic_cast<TagLib::MP4::File*>(fileref->file());
  TagLib::Ogg::XiphComment *vorbis_comment = file_flac ? file_flac->xiphComment(true) : dynamic_cast<TagLib::Ogg::XiphComment*>(fileref->file()->tag());
  if (file_mp4 && file_mp4->tag()) {
    TagLib::MP4::Tag *tag = file_mp4->tag();
    JoinNumberTotal(properties, QLatin1String(kVorbisComment_Track), QStringList() << u"TRACKTOTAL"_s << u"TOTALTRACKS"_s);
    JoinNumberTotal(properties, QLatin1String(kVorbisComment_Disc), QStringList() << u"DISCTOTAL"_s << u"TOTALDISCS"_s);
    ConvertR128GainToReplayGain(properties, r128_input);

    // GStreamer writes the tags to the track, where TagLib and most players don't read them, only the tags of an MP4 input are written where they are read.
    // The lyrics and ReplayGain are removed, the other items are kept when the input doesn't have them.
    TagLib::PropertyMap map = PropertiesForCopy(file_mp4->properties(), properties);
    const QMap<QString, TagLib::String> previous_items = MP4UnsupportedFreeformItems(file_mp4);
    rejected = SetMP4FreeformItems(tag, SetMP4Properties(file_mp4, map), previous_items);

    // MP4 has no picture types and descriptions, the first picture is the cover.
    if (!pictures.empty()) {
      std::stable_partition(pictures.begin(), pictures.end(), [](const std::unique_ptr<TagLib::FLAC::Picture> &picture) { return picture->type() == TagLib::FLAC::Picture::FrontCover; });
      TagLib::MP4::CoverArtList covers;
      for (const std::unique_ptr<TagLib::FLAC::Picture> &picture : pictures) {
        if (picture->mimeType() == "-->") continue;
        covers.append(TagLib::MP4::CoverArt(MP4CoverArtFormat(picture->mimeType()), picture->data()));
      }
      // MP4 can't store links to pictures, with only links the cover GStreamer copied is kept.
      if (!covers.isEmpty()) tag->setItem(kMP4_CoverArt, covers);
    }
  }
  else if (vorbis_comment) {
    const bool opus = dynamic_cast<TagLib::Ogg::Opus::File*>(fileref->file());
    SplitNumberTotal(properties, QLatin1String(kVorbisComment_Track), u"TRACKTOTAL"_s);
    SplitNumberTotal(properties, QLatin1String(kVorbisComment_Disc), u"DISCTOTAL"_s);
    if (opus) {
      ConvertReplayGainToR128Gain(properties, r128_input);
    }
    else {
      ConvertR128GainToReplayGain(properties, r128_input);
    }

    // The fields which GStreamer wrote are kept when the input doesn't have them, except the ReplayGain it copied without converting it, and the lyrics.
    rejected = vorbis_comment->setProperties(PropertiesForCopy(vorbis_comment->properties(), properties));

    // GStreamer only copies some pictures, without their descriptions and with wrong types.
    if (!pictures.empty()) {
      vorbis_comment->removeAllPictures();
      if (file_flac) file_flac->removePictures();
      for (std::unique_ptr<TagLib::FLAC::Picture> &picture : pictures) {
        // FLAC has picture blocks, other formats have the pictures in the Vorbis comment.
        if (file_flac) file_flac->addPicture(picture.release());
        else vorbis_comment->addPicture(picture.release());
      }
    }
  }
  else {
    return TaggerResult::ErrorCode::Unsupported;
  }

  if (unsupported_keys) {
    for (TagLib::PropertyMap::ConstIterator it = rejected.begin(); it != rejected.end(); ++it) {
      *unsupported_keys << TagLibStringToQString(it->first);
    }
  }

  const bool success = SaveFile(&*stream, &*fileref);
  fileref.reset();
  stream.reset();
  if (!success || !write_guard.Commit()) {
    qLog(Error) << "Failed to save the tags to" << output;
    return TaggerResult::ErrorCode::FileSaveError;
  }

  return TaggerResult::ErrorCode::Success;

}

TagLib::String TaggerTagLib::TagLibStringListToSlashSeparatedString(const TagLib::StringList &taglib_string_list, const uint begin_index) {

  TagLib::String result_string;
  for (uint i = begin_index; i < taglib_string_list.size(); ++i) {
    const TagLib::String &taglib_string = taglib_string_list[i];
    if (!result_string.isEmpty()) {
      result_string += '/';
    }
    result_string += taglib_string;
  }

  return result_string;

}
