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

#ifndef TAGGERTAGLIB_H
#define TAGGERTAGLIB_H

#include "config.h"

#include <optional>
#include <functional>

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QList>
#include <QMap>

#include <taglib/tstring.h>
#include <taglib/fileref.h>
#include <taglib/xiphcomment.h>
#include <taglib/flacfile.h>
#include <taglib/mpegfile.h>
#include <taglib/mp4file.h>
#include <taglib/apetag.h>
#include <taglib/apefile.h>
#include <taglib/asffile.h>
#include <taglib/id3v2tag.h>
#include <taglib/id3v2frame.h>
#include <taglib/attachedpictureframe.h>
#include <taglib/flacpicture.h>
#include <taglib/popularimeterframe.h>
#include <taglib/synchronizedlyricsframe.h>
#include <taglib/mp4tag.h>
#include <taglib/asftag.h>

#include "includes/shared_ptr.h"
#include "core/song.h"

#include "taggerbase.h"
#include "savetagcoverdata.h"
#include "tagid3v2version.h"

#undef TStringToQString
#undef QStringToTString

class FileRefFactory;

// Copies of ID3v2 frames as their rendered data, by frame ID.
using ID3v2FrameData = QMap<QByteArray, QList<TagLib::ByteVector>>;

class TaggerTagLib : public TaggerBase {
 public:
  explicit TaggerTagLib();
  // The total of a number with a total, like 12 of "3/12", or an empty string.
  static QString NumberTotal(const QString &value);
  ~TaggerTagLib() override;

  static inline TagLib::String QStringToTagLibString(const QString &s) {
    return TagLib::String(s.toUtf8().constData(), TagLib::String::UTF8);
  }

  static inline QString TagLibStringToQString(const TagLib::String &s) {
    return QString::fromUtf8(s.toCString(true));
  }

  TaggerResult IsMediaFile(const QString &filename) const override;

  TaggerResult ReadFile(const QString &filename, Song &song) const override;
  // Reads the song and, when properties is set, all text tags as with ReadProperties(), from one opening of the file.
  TaggerResult ReadFile(const QString &filename, Song &song, QMap<QString, QStringList> *properties) const;
#ifdef HAVE_STREAMTAGREADER
  TaggerResult ReadStream(const QUrl &url, const QString &filename, const quint64 size, const quint64 mtime, const QString &token_type, const QString &access_token, Song &song) const override;
#endif

  TaggerResult WriteFile(const QString &filename, const Song &song, const SaveTagsOptions save_tags_options, const SaveTagCoverData &save_tag_cover_data, const TagID3v2Version tag_id3v2_version) const override;
  // Changes the text tags after the song is set, before the file is saved, so both are saved at once.
  // update_properties gets the text tags with the song set, as with ReadProperties(), and returns true when it changed them, then they are set like with WriteProperties().
  using UpdateProperties = std::function<bool(QMap<QString, QStringList> *properties)>;
  TaggerResult WriteFile(const QString &filename, const Song &song, const SaveTagsOptions save_tags_options, const SaveTagCoverData &save_tag_cover_data, const TagID3v2Version tag_id3v2_version, const UpdateProperties &update_properties) const;

  TaggerResult LoadEmbeddedCover(const QString &filename, QByteArray &data) const override;
  TaggerResult SaveEmbeddedCover(const QString &filename, const SaveTagCoverData &save_tag_cover_data) const override;

  TaggerResult SaveSongPlaycount(const QString &filename, const uint playcount) const override;
  TaggerResult SaveSongRating(const QString &filename, const float rating) const override;
  TaggerResult SaveSongLyrics(const QString &filename, const QString &lyrics) const override;
  TaggerResult SaveSongSyncedLyrics(const QString &filename, const QString &synced_lyrics) const override;

  // Reads all text tags of the file as a generic property map (like "TITLE", "ARTIST", "REPLAYGAIN_TRACK_GAIN", "MUSICBRAINZ_ALBUMID"), the keys are upper case.
  // Embedded pictures and frames which can't be represented as text are not included.
  TaggerResult ReadProperties(const QString &filename, QMap<QString, QStringList> *properties) const;
  // The text tags of ASF files don't have everything, several artists are joined to one, so the tags as they are in the file can be read too, to write exactly the same tags again.
  // Their keys start with this and have the name of the attribute, the values are encoded, they are only for WriteProperties(), which replaces all tags except the pictures with them.
  static const char kRawTagPrefix[];
  // Adds the tags as they are in the file to the properties, at least the title, which can be empty, only for ASF files, the text tags of other files have everything.
  TaggerResult ReadRawTags(const QString &filename, QMap<QString, QStringList> *properties) const;
  // Replaces the text tags of the file with the given properties, a property not in the map is removed.
  // Embedded pictures and frames which can't be represented as text are kept.
  // Returns the keys which the tag format doesn't support in unsupported_keys.
  TaggerResult WriteProperties(const QString &filename, const QMap<QString, QStringList> &properties, QStringList *unsupported_keys = nullptr) const;
  // Copies all text tags, the rating, the playcount and all embedded pictures from the input to an output with Vorbis comments (FLAC, Opus, Ogg Vorbis, Ogg FLAC, Speex) or MP4 tags (AAC, ALAC).
  // Pictures keep their types and descriptions, FLAC gets picture blocks, MP4 only the pictures, the front cover first.
  // ReplayGain is converted to the R128 gain tags of Opus, and R128 gain tags of an Opus input to ReplayGain for the other formats, the audio of the output must have the same loudness as the input.
  // Fields without an MP4 item are saved as iTunes freeform items.
  // Lyrics are not copied, fields describing the encoding of the input are left out.
  // Returns the keys which can't be stored in unsupported_keys.
  TaggerResult CopyTags(const QString &input, const QString &output, QStringList *unsupported_keys = nullptr) const;

 private:
  static void ClearTags(Song &song);
  static bool IsVariousArtists(const Song &song);
  static QString CompilationValue(const Song &song, const bool has_compilation);
  static QString NumberWithTotal(const int number, const QString &previous_value);
  static bool IsSameRating(const float rating1, const float rating2);
  static bool IsValidFMPSRating(const float rating);
  static bool IsOtherCommentsFrame(const TagLib::ID3v2::Frame *frame);
  static TagLib::String ID3v2Comment(const TagLib::ID3v2::Tag *tag);
  static TagLib::ID3v2::FrameList TakeOtherCommentsFrames(TagLib::ID3v2::Tag *tag);
  static TagLib::ID3v2::FrameList TakeCommentsFrames(TagLib::ID3v2::Tag *tag);
  static void RestoreCommentsFrames(TagLib::ID3v2::Tag *tag, const TagLib::ID3v2::FrameList &comments_frames);
  static bool IsOtherCommentsData(const TagLib::ID3v2::FrameList &comments_frames, const TagLib::String &comment);
  static TagLib::ID3v2::Tag *ExistingID3v2Tag(TagLib::File *file);
  static TagLib::ID3v2::Tag *ID3v2FileTag(TagLib::File *file, const bool create);
  static void RemoveUserTextFrames(TagLib::ID3v2::Tag *tag, const TagLib::String &description);
  static void SetMusicBrainzRecordingIdUFIDFrame(const QString &recording_id, TagLib::ID3v2::Tag *tag);
  static bool IsCoverPicture(const TagLib::ID3v2::AttachedPictureFrame::Type type);
  static bool IsCoverPicture(const TagLib::FLAC::Picture::Type type);
  static TagLib::List<TagLib::FLAC::Picture*> CopyOtherPictures(const TagLib::List<TagLib::FLAC::Picture*> &pictures);
  static const TagLib::FLAC::Picture *CoverPicture(const TagLib::List<TagLib::FLAC::Picture*> &pictures);
  static void SetMP4TextItem(TagLib::MP4::Tag *tag, const char *key, const QString &text);
  static std::optional<TagLib::String> ASFAttribute(const TagLib::ASF::AttributeListMap &attributes_map, const char *attribute);
  static QString ASFDiscText(const TagLib::ASF::AttributeListMap &attributes_map);
  static std::optional<int> ASFOriginalYear(const TagLib::ASF::AttributeListMap &attributes_map);

  static Song::FileType GuessFileType(TagLib::FileRef *fileref);
  static TagLib::ID3v2::Version ID3v2VersionToSave(const TagLib::ID3v2::Tag *tag, const TagID3v2Version tag_id3v2_version);
  static bool SaveFile(TagLib::IOStream *stream, TagLib::FileRef *fileref, const TagID3v2Version tag_id3v2_version = TagID3v2Version::Default);
  static bool CloseWriteStream(TagLib::IOStream *stream);
  TaggerResult Read(const SharedPtr<TagLib::FileRef> &fileref, Song &song) const;
  static void ReadProperties(TagLib::File *file, QMap<QString, QStringList> *properties);
  static void ReadRawTags(const TagLib::ASF::Tag *tag, QMap<QString, QStringList> *properties);
  static void SetRawTags(TagLib::ASF::Tag *tag, const QMap<QString, QStringList> &properties);
  static void KeepASFValueOrder(TagLib::ASF::File *file);
  static TagLib::PropertyMap SetProperties(TagLib::File *file, const QMap<QString, QStringList> &properties);

  void ParseID3v2Tags(TagLib::ID3v2::Tag *tag, QString &disc, QString &compilation, Song &song) const;
  void ParseVorbisComments(const TagLib::Ogg::FieldListMap &map, QString &disc, QString &compilation, Song &song) const;
  void ParseAPETags(const TagLib::APE::ItemListMap &map, QString &disc, QString &compilation, Song &song) const;
  void ParseMP4Tags(TagLib::MP4::Tag *tag, QString &disc, QString &compilation, Song &song) const;
  void ParseASFTags(TagLib::ASF::Tag *tag, QString &disc, QString &compilation, Song &song) const;

  bool SetID3v2Tag(TagLib::ID3v2::Tag *tag, const Song &song, const QString &previous_track) const;
  void SetTextFrame(const char *id, const QString &value, TagLib::ID3v2::Tag *tag) const;
  void SetUserTextFrame(const QString &description, const QString &value, TagLib::ID3v2::Tag *tag) const;
  void SetUnsyncLyricsFrame(const QString &value, TagLib::ID3v2::Tag *tag) const;
  bool SetSyncLyricsFrame(const QString &value, TagLib::ID3v2::Tag *tag) const;

  // Restores the fields which the song didn't change, since the song only has the first or the joined value of fields with multiple values, and only the year of the date.
  void RestoreUnchangedVorbisComments(TagLib::Ogg::XiphComment *vorbis_comment, const TagLib::Ogg::FieldListMap &previous_fields, const Song &previous_song, const Song &song) const;
  // The same for ID3v2 frames, the previous frames are their rendered data by frame ID.
  void RestoreUnchangedID3v2Frames(TagLib::ID3v2::Tag *tag, const ID3v2FrameData &previous_frames, const Song &previous_song, const Song &song) const;
  // The same for MP4 items, which the setters replace with one value, and the date with the year.
  void RestoreUnchangedMP4Items(TagLib::MP4::Tag *tag, const TagLib::MP4::ItemMap &previous_items, const Song &previous_song, const Song &song) const;

  static bool WriteLyricsToTags(const Song::StorageType storage_type);
  static void SetLyricsFromTag(Song &song, const QString &lyrics);
  static void SetSyncedLyricsFromTag(Song &song, const QString &synced_lyrics);
  static bool IsSyncedLyrics(const QString &lyrics);
  static bool HasPlainLyrics(const TagLib::Ogg::XiphComment *vorbis_comment, const char *field);
  static bool IsSupportedSyncLyricsFrame(const TagLib::ID3v2::SynchronizedLyricsFrame *frame);
  static QString SynchedTextToLRC(const TagLib::ID3v2::SynchronizedLyricsFrame::SynchedTextList &synched_text);
  static std::optional<TagLib::ID3v2::SynchronizedLyricsFrame::SynchedTextList> LRCToSynchedText(const QString &lrc);

  bool SetVorbisComments(TagLib::Ogg::XiphComment *vorbis_comment, const Song &song, const QString &previous_track, const bool plain_lyrics_in_lyrics) const;
  void SetAPETag(TagLib::APE::Tag *tag, const Song &song, const QString &previous_track) const;
  void SetASFTag(TagLib::ASF::Tag *tag, const Song &song) const;
  void SetAsfAttribute(TagLib::ASF::Tag *tag, const char *attribute, const QString &value) const;
  void SetAsfAttribute(TagLib::ASF::Tag *tag, const char *attribute, const int value) const;

  QByteArray LoadEmbeddedCover(TagLib::ID3v2::Tag *tag) const;
  QByteArray LoadEmbeddedCover(TagLib::APE::Tag *tag) const;

  static TagLib::ID3v2::PopularimeterFrame *GetPOPMFrameFromTag(TagLib::ID3v2::Tag *tag);

  void SetPlaycount(TagLib::Ogg::XiphComment *vorbis_comment, const uint playcount) const;
  void SetPlaycount(TagLib::APE::Tag *tag, const uint playcount) const;
  void SetPlaycount(TagLib::ID3v2::Tag *tag, const uint playcount) const;
  void SetPlaycount(TagLib::MP4::Tag *tag, const uint playcount) const;
  void SetPlaycount(TagLib::ASF::Tag *tag, const uint playcount) const;

  void SetRating(TagLib::Ogg::XiphComment *vorbis_comment, const float rating) const;
  void SetRating(TagLib::APE::Tag *tag, const float rating) const;
  void SetRating(TagLib::ID3v2::Tag *tag, const float rating) const;
  void SetRating(TagLib::MP4::Tag *tag, const float rating) const;
  void SetRating(TagLib::ASF::Tag *tag, const float rating) const;

  // Returns true for the formats which save plain lyrics in LYRICS, which more players read than UNSYNCEDLYRICS: Opus, FLAC and Ogg Vorbis.
  static bool PlainLyricsInLyricsField(TagLib::File *file);
  // With plain_lyrics_in_lyrics, plain lyrics are saved in LYRICS, unless LYRICS has synchronized lyrics, then they are saved in UNSYNCEDLYRICS.
  void SetLyrics(TagLib::Ogg::XiphComment *vorbis_comment, const QString &lyrics, const bool plain_lyrics_in_lyrics) const;
  void SetLyrics(TagLib::APE::Tag *tag, const QString &lyrics) const;
  void SetLyrics(TagLib::MP4::Tag *tag, const QString &lyrics) const;
  void SetLyrics(TagLib::ASF::Tag *tag, const QString &lyrics) const;
  bool SetSyncedLyrics(TagLib::Ogg::XiphComment *vorbis_comment, const QString &synced_lyrics, const bool plain_lyrics_in_lyrics) const;
  void SetSyncedLyrics(TagLib::APE::Tag *tag, const QString &synced_lyrics) const;
  TaggerResult SaveLyricsToFile(const QString &filename, const QString &lyrics, const bool synced) const;

  void SetEmbeddedCover(TagLib::FLAC::File *flac_file, TagLib::Ogg::XiphComment *vorbis_comment, const QByteArray &data, const QString &mimetype) const;
  void SetEmbeddedCover(TagLib::Ogg::XiphComment *vorbis_comment, const QByteArray &data, const QString &mimetype) const;
  static void RemoveLegacyCoverArt(TagLib::Ogg::XiphComment *vorbis_comment);
  void SetEmbeddedCover(TagLib::ID3v2::Tag *tag, const QByteArray &data, const QString &mimetype) const;
  void SetEmbeddedCover(TagLib::MP4::File *aac_file, TagLib::MP4::Tag *tag, const QByteArray &data, const QString &mimetype) const;

  static TagLib::String TagLibStringListToSlashSeparatedString(const TagLib::StringList &taglib_string_list, const uint begin_index = 0);

 private:
  FileRefFactory *factory_;

  Q_DISABLE_COPY(TaggerTagLib)
};

#endif  // TAGGERTAGLIB_H
