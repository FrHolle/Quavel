# Quavel – Feature-Papier

Stand: 2027-01-02 · Base: Strawberry December 2026 · Last Release: Desktop 5.7.1 

# Quavel – Feature List

## 1. Playback and Display

### Standalone Mini Player
- Separate, borderless window.
- Album artwork or lyrics display.
- Track title, artist and album information.
- Playback controls.
- Multiple audio visualizers.
- Always-on-top mode.
- Transparent background.
- Adjustable opacity (40–100%).
- Automatically show when the main window is minimized.
- Resizable and movable.
- Mouse wheel volume control.
- Optional circular, rotating CD artwork.
- Synchronized lyrics with current-line highlighting.

### Visualizers and Moodbar
- Visualizer colors derived from the current track's Moodbar.
- Smooth color gradients and bloom lighting effects.
- Spectrogram displaying the full frequency spectrum.
- Moodbar colors available in the Mini Player.
- Moodbar progress visualization distinguishing played and unplayed sections.

### Playback Speed
- Change playback speed without changing pitch.
- Music playback speed from 0.25× to 2×.
- Separate playback speed settings for audiobooks.
- Audiobook playback speed from 0.25× to 4×.
- Individual playback speed stored per audiobook.

### A-B Repeat
- Define start and end points of a passage.
- Repeat the selected section indefinitely.
- Remove the repeat section.
- Avoid incorrect additional play counts caused by looping.

### Queue Repeat
- Automatically move previously played tracks to the end of the queue when they finish.

### MIDI and Sheet Music
- MIDI playback.
- Karaoke files (.kar).
- Configurable SoundFonts.
- Integration with Quavel Noten for sheet music and tablature.
- Automatically switch sheet music when the next track starts.

## 2. Audiobooks, Audio Dramas and Podcasts

### Audiobook Management
- Automatic detection of audiobooks, audio dramas and podcasts based on genre and file format.
- Dedicated "Spoken Works" section.
- Separate playback position for each audiobook.
- Listen to music without losing the current audiobook position.
- Store playback position per chapter and timestamp.
- Automatically resume playback when reopening an audiobook.
- Optional confirmation before resuming.
- "Continue Listening" section with playback progress.
- Manually assign albums and folders to spoken works.
- Detect predominantly spoken-word albums.
- Regularly save bookmarks and playback positions.
- Individual playback speed per audiobook.
- Automatic restart after completing an audiobook.
- Configurable retention periods for playback positions.
- Pin playback positions to prevent automatic expiration.
- Support for up to 500 active playback positions.

### Transcripts and Subtitles
- SRT support.
- WebVTT support.
- Synchronized transcript display.
- External transcript files alongside audio tracks.
- Export transcripts as SRT, WebVTT, LRC or plain text.

## 3. Advanced Tag Editor

### Table-Based Bulk Editing
- One row per audio file.
- Direct editing of individual cells.
- Sortable columns.
- Show and hide columns.
- Change column order.
- Edit multiple files simultaneously.
- Apply common values to selected files.
- Preserve different values when fields are not modified.
- Clear individual fields selectively.
- Display modified fields and rows.
- Save only modified fields.
- Undo and redo before saving.
- Undo the most recent save operation.
- Cover preview and editing.
- Highlight the currently playing track.

### Supported Table Fields
- Filename
- Title
- Artist
- Album
- Album Artist
- Track Number
- Disc Number
- Year
- Genre
- BPM
- Composer
- Performer
- Grouping
- Comment
- Lyrics
- Artwork
- Duration
- Bitrate
- Sample Rate
- File Type
- File Path

### Editing Without Library Import
- Open any folder directly.
- Optionally include subfolders.
- Edit up to 10,000 files.
- Save changes directly to the audio files.

## 4. Tag Converters and Automation

### Filename to Tags
Example:

`03 - Artist - Title.flac`

Automatically extracts:
- Artist
- Title
- Track number

### Tags to Filename
- Generate filenames from metadata.
- Numbering with leading zeros.
- Rename files when saving.
- Replace special characters with similar characters, simple characters or underscores.
- Rename files within the existing folder.

### Tag to Tag
- Copy values between metadata fields.
- Generate formatted values.
- Use formatting expressions.

### Formatting Functions
Includes:
- `$if`, `$if2`, `$ifgreater`
- `$upper`, `$lower`
- `$caps`, `$caps2`
- `$left`, `$right`, `$mid`
- `$replace`, `$regexp`
- `$add`, `$sub`
- `$trim`, `$len`, `$num`

### Automated Actions
- Replace text.
- Use regular expressions.
- Normalize capitalization.
- Correct sentence and title case.
- Apply formatting expressions.
- Clear tags.
- Clean up whitespace.
- Modify filenames.
- Execute multiple actions sequentially.
- Preview changes before saving.

Predefined actions include:
- `feat.` handling.
- Underscore replacement.
- General metadata cleanup.

## 5. Advanced Metadata and Online Sources

### Extended Metadata
- ID3v2
- Vorbis Comments
- MP4
- APE
- ASF
- ISRC
- BPM
- LABEL
- MusicBrainz fields
- ReplayGain fields
- Custom metadata fields
- Edit multiple values.
- Edit extended fields across multiple files.

### Online Metadata
- MusicBrainz search.
- Discogs search.
- Search by artist and album.
- Search for individual tracks.
- Display release year, country, format and label.
- Match files to tracks based on duration.
- Alternative matching by track number, filename or manual selection.
- Drag-and-drop matching.
- Select which metadata fields to import.
- Import artwork from online sources.

### BPM Analysis
- Automatically estimate BPM from audio files.
- Analyze audio data.
- Display detection confidence.
- Halve or double the detected BPM.
- Manually enter BPM values.
- Determine BPM using tap tempo.
- Optionally overwrite existing BPM values.

## 6. Lyrics and Artwork Management

### Lyrics
- Edit standard lyrics.
- Edit synchronized lyrics.
- LRC support.
- SYLT support.
- Search for lyrics online.
- Store lyrics directly in audio file tags.
- Edit lyrics for multiple tracks.
- Preserve synchronized lyrics during format conversion.

### Artwork
- Load artwork from local files.
- Load artwork from URLs.
- Import artwork from the clipboard.
- Search for artwork online.
- Embed artwork in audio files.
- Save artwork separately in album folders.
- Hide, reset or delete artwork.
- Undo artwork changes.

### Additional Image Formats
- GIF
- APNG
- PNG
- WebP
- AVIF
- JPEG XL

Animated artwork is supported and displayed with animation during playback.

## 7. Audio Conversion and Export

### Audio Conversion
- Convert between different audio formats.
- Preserve metadata.
- Preserve embedded artwork, including artwork type and description.
- Preserve ratings and play counts.
- Preserve ReplayGain values.
- Convert ReplayGain values to R128 for Opus.
- Preserve standard lyrics.
- Preserve synchronized lyrics.
- If the target format does not support synchronized lyrics, save them as a separate LRC file.
- Avoid overwriting existing LRC files.

### Library Export
- CSV export.
- HTML export.
- Custom export templates.
- JSON export using templates.
- Export selected files or the entire library.
- Export in current sorting order.
- Export visible columns.
- Preview before exporting.
- Custom placeholders and formatting functions.
- HTML/XML, CSV and JSON escaping.

### Playlist Export
- Generate playlists from the tag editor selection.
- M3U8 export.
- UTF-8 support.
- Relative file paths.
- Track information through `#EXTINF`.

## 8. Cross-Device Synchronization

### Synchronization Using a Custom Folder
Synchronizable data includes:
- Audiobook playback positions.
- Playback speeds.
- Ratings.
- Play counts.
- Playlists.
- Metadata changes.

Possible synchronization methods:
- NAS.
- Syncthing.
- Other file synchronization applications.
- Custom synchronization folders.

### Security and Conflict Handling
- No registration required.
- No Quavel cloud account required.
- Optional end-to-end encryption.
- Synchronization preview.
- Conflict handling for simultaneous metadata changes.
- Old and new values are documented.
- Changes from other devices are not written to audio files without confirmation.
- Individual data categories can be enabled or disabled separately.
- Audio files themselves are not transferred.

## 9. Android Application

### Music Player
- Dedicated music library.
- Playback queue.
- Playlists.
- Favorites.
- ReplayGain.
- Sleep timer.
- Audio visualizers displayed over album artwork.
- Lock-screen playback controls.

### Widgets
- Android home screen widgets.
- Widgets with visualizers.
- Widgets without visualizers.
- Playback controls.

### Android Auto
- Android Auto integration.
- Music library.
- Spoken works.
- Search.
- Voice control.
- Shuffle playback.
- Playback speed control.
- Radio favorites.
- Access to personal servers.

### Tag Editor
- Table-based tag editing and bulk editing.
- Filename-to-tag conversion.
- Automated actions.
- Artwork editing.
- Synchronized lyrics.
- MusicBrainz integration.
- Audio fingerprint recognition through AcoustID.

### Internet Radio
- Search the Radio Browser directory.
- Save radio stations as favorites.
- Add custom stations.
- Access stations from personal servers.
- M3U import and export.

### Lyrics
- LRCLIB integration.
- Automatic lyrics search on demand.
- Preference for synchronized lyrics.
- Highlight the currently displayed lyric line.
- Save lyrics to metadata only after confirmation.

## 10. Personal Music Server

Quavel can also work with personal music servers.

Supported integrations:
- Subsonic-compatible servers.
- Jellyfin (Desktop).
- Music streaming.
- Album artwork retrieval.
- Scrobbling.
- Synchronization of playback positions.
- Synchronization of ratings.
- Synchronization of playlists.
- Synchronization of favorites (Subsonic).
- Synchronization of playback queues (Subsonic).
- Separate synchronization options for individual data categories.
- Separate streaming quality settings for Wi-Fi and mobile data on Android.

## 11. Additional Desktop and System Features

- Portable mode: settings, database and cache stored in the application folder.
- Multiple independent portable installations.
- Import from Strawberry.
- Import from Clementine.
- Import settings, library, album artwork and Smart Playlists.
- Export and import application settings.
- Searchable settings interface.
- German user interface.
- Keyboard shortcuts for new features.
- No telemetry.
- No usage statistics.
- No crash reports.
- Credentials stored in the system keychain whenever possible.

## 12. Limitations and Missing Features

The following limitations are explicitly documented.

| Feature | Status |
|---|---|
| Full scripting language | Not available |
| Move files during tag-based renaming | Not available |
| Folder tree navigation | Not available |
| Windows MIDI playback | Probably not possible |
| Karaoke text display | Not available |
| Equalizer in Android | Planned / missing |
| Discogs in Android | Planned / missing |
| Extended tags in Android | Planned / missing |
| CSV/HTML export in Android | Planned / missing |
| Offline copies from servers | Planned / missing |
| Smart Playlist synchronization | Planned / missing |
| Desktop internet radio favorites | Planned / missing |
| Customizable "Drop" Mini Player | Discontinued |

### External Service Limitations

Last.fm, ListenBrainz, Tidal, Spotify and Genius are unavailable in published builds because the required API keys are not compiled into those builds.

## 13. Overall Comparison: Quavel vs. Strawberry

The following table summarizes the main additional features.

| Feature | Strawberry | Quavel |
|---|---|---|
| Advanced tag editor table | No | Yes |
| Bulk tag editing | No | Yes |
| Filename ↔ Tags conversion | No | Yes |
| Tag-to-tag conversion | No | Yes |
| Automated tag actions | No | Yes |
| Extended metadata fields | Partial | Yes |
| MusicBrainz text search | No | Yes |
| Discogs text search | No | Yes |
| BPM detection | No | Yes |
| CSV/HTML export | No | Yes |
| Custom export templates | No | Yes |
| Edit folders without library import | No | Yes |
| Generate playlists from tag selection | No | Yes |
| Undo last tag save operation | No | Yes |
| Preserve lyrics during conversion | Partial | Yes, including synchronized lyrics |
| Animated artwork | No | Yes |
| AVIF artwork | No | Yes |
| JPEG XL artwork | No | Yes |
| Standalone Mini Player | No | Yes |
| Rotating CD artwork | No | Yes |
| Moodbar-colored visualizers | No | Yes |
| Audiobook playback positions | No | Yes |
| Individual audiobook playback speed | No | Yes |
| SRT/WebVTT transcripts | No | Yes |
| A-B repeat | No | Yes |
| Music playback speed adjustment | No | Yes |
| MIDI playback | No | Yes |
| Sheet music/tablature integration | No | Yes |
| Portable mode | No | Yes |
| Clementine import | No | Yes |
| Strawberry import | No | Yes |
| Android synchronization | No | Yes |
| Synchronization of metadata changes | No | Yes |
| Android application | No | Yes |
| Android Auto | No | Yes |
| Android widgets | No | Yes |
| Internet radio on Android | No | Yes |
| Subsonic server integration | No | Yes |
| Jellyfin integration on Desktop | No | Yes |

**Note:** "No" means that the feature is not available in the documented Strawberry comparison. Some features, particularly tag editing and lyric conversion, have partial equivalents in Strawberry.

## 14. Overall Assessment

The three most significant advantages of Quavel are:

### 1. Music Library Management
The advanced tag editor is a substantial extension. The combination of table-based editing, formatting converters, automated actions and online metadata sources provides considerably more flexibility.

### 2. Modern Artwork Support
Animated artwork, including JPEG XL, AVIF and WebP, combined with the standalone Mini Player, provides a significantly more advanced visual experience.

### 3. Cross-Device Library Integration
The combination of desktop playback, audiobook management and Android synchronization makes Quavel a much more versatile application.

**The key distinction:** Quavel aims to combine music management, audiobook management and playback in a single application rather than simply providing an improved music player.

---

## Official Resources

- Quavel Feature Paper: https://github.com/FrHolle/Quavel/blob/master/FEATURE-PAPIER.md
- Quavel GitHub Repository: https://github.com/FrHolle/Quavel
- Quavel Changelog: https://github.com/FrHolle/Quavel/blob/master/Changelog
- Quavel Releases: https://github.com/FrHolle/Quavel/releases

*Important: This list reflects the documented features and extensions, not just the README. Not every feature is available on both Desktop and Android. Feature availability and implementation status should be verified against the current source code and release version.*