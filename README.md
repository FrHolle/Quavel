# Quavel

**[English](#english)** | **[Deutsch](#deutsch)**

![Main window with the context view: cover and lyrics next to the playlist / Hauptfenster mit Kontextansicht](docs/screenshots/hauptfenster-kontext.png)

![Tag table: edit many files at once / Tag-Tabelle: mehrere Dateien gleichzeitig bearbeiten](docs/screenshots/tag-tabelle.png)

| Mini player: spectrogram / Spektrogramm | Mini player: bar analyzer / Balken-Analyzer |
|---|---|
| ![Mini player with spectrogram](docs/screenshots/miniplayer-spektrogramm.png) | ![Mini player with bar analyzer](docs/screenshots/miniplayer-balken.png) |

---

## English

Quavel (formerly Tonwerk and Strawberrytag) is an **unofficial fork** of the music player
[Strawberry](https://github.com/strawberrymusicplayer/strawberry).
With Strawberry you play and organize your music; with Quavel you can also clean up its tags in bulk,
without switching to a separate tag editor, on Linux too.
Instead of working through dialogs, you edit many files side by side in one table, build tags from file names
(or file names from tags) and fix spelling across whole albums with a few actions.
Albums can be found on MusicBrainz and Discogs by text search, not only by audio fingerprint.
Also handy: when you convert music to another format, the embedded lyrics come along, synced ones too.
It can also run portably and take over your settings and library from Strawberry or Clementine.

Music and audiobooks, radio plays and podcasts live in one library. An [Android app](android/) brings the converters
(without functions like `$if`) and actions to the phone, and listening positions, ratings, play counts, playlists and tag changes can be synced between desktop and phone
through a folder of your own (kept in sync by a program of your choice, or on a NAS), optionally end-to-end encrypted, without an account.

Changes are shown before saving and can be undone until you save.

> **Note:** Quavel writes directly to your music files. Make a backup before saving.

### Highlights

- **Analyzer in moodbar colors (desktop):** all analyzers, the spectrogram included, can take their colors from the moodbar of the playing song at the current position.
- **Tag tools on desktop and phone:** converters with preview and action groups, on the desktop and in the Android app.
- **Audiobooks across devices:** position and speed for each audiobook, radio play and podcast episode, synced through a folder of your own, optionally end-to-end encrypted, without an account.
- **Ratings and play counts across devices:** the newest rating counts, plays of all devices are added up. Optional, through the same folder.
- **Playlists across devices:** songs added on several devices are all kept, and a playlist can be deleted only here or on all devices. Optional, through the same folder.
- **Tag changes across devices:** tags edited on the phone can be taken over on the desktop and the other way round, field by field, with a question when both changed. No music files are copied. Optional, through the same folder.
- **Listening and practising in one program:** A-B loop, speed without changing the pitch, tempo estimate and sheet music for the current track.

### Features

| Area | Summary | Shortcut |
|---|---|---|
| **Tag table** | One row per file, cells editable in place, genres of the collection to choose from, field panel for all selected files (`<keep>`, `<blank>`), tabs for tags, cover, lyrics and everything else, one save for all of them which writes only changed fields, undo/redo, also for the last save; one file opens in a compact view; also opens a folder without the collection | Ctrl+E or right-click → *Tags* → *Edit tags...*, Ctrl+S, *Open folder* Ctrl+O |
| **Converters** | Filename → Tag, Tag → Filename, Tag → Tag, with preview; format strings with functions like `$if(%disc%,%disc%-)$num(%track%,2)` | Alt+1 / Alt+2 / Alt+3 |
| **Extended tags** | All text fields (ID3v2, Vorbis Comments, MP4, APE, ASF), e.g. `ISRC`, `BPM`, `MUSICBRAINZ_*`, `REPLAYGAIN_*` | Alt+T |
| **Actions** | Replace, regular expressions, case conversion, format strings, clear field, trim whitespace; action groups | Alt+6, quick action Alt+5 |
| **Estimate tempo** | Suggests the BPM from the audio, with half, double and tapping along; works offline | Alt+7 |
| **A-B loop** | Repeats a section of a track for practising, marked in the seekbar | F9 / F10, remove with F11 |
| **Speed** | Plays music slower or faster (0.25× to 2×) at the same pitch, for practising or writing down notes and lyrics | Ctrl+- / Ctrl++, back to 1× with Ctrl+0 |
| **MIDI and karaoke files** | Plays `.mid`, `.midi` and `.kar` files, with a sound font of your choice (*Settings → Backend*); karaoke lyrics are not shown | |
| **Sheet music** | Starts the separate program [Quavel Noten](https://github.com/FrHolle/Quavel-Noten), which shows the sheet music or tabs of the current track (Linux, user interface in German). It is also available as a separate Android app that works with Quavel for Android | Tools → *Open sheet music* |
| **Search online** | Complete tags automatically by the sound of the songs (fingerprint); search albums on MusicBrainz (no login) and Discogs (your own token); match files ↔ tracks, embed cover or save it as `cover.jpg` | Ctrl+T, Alt+S |
| **Export** | Selected or all files as CSV (UTF-8 with BOM), HTML table or with your own templates; new playlist or M3U file from the files | *Export* button |
| **Lyrics and covers** | Lyrics editor (synced too, LRC/SYLT), cover management, **AVIF** and **JPEG XL** covers | |
| **Transcode music** | Carries embedded lyrics, synced ones too, over to the converted file | |
| **Mini player** | Frameless window with its own analyzer, cover or lyrics, optional **round spinning cover** | Ctrl+Shift+M |
| **Audiobooks and podcasts** | An own tab to continue listening; remembers the position and **playback speed** of each audiobook, radio play and podcast episode, so music in between doesn't lose it; mostly spoken albums count as a whole, songs in them like chapters; imports **SRT/WebVTT transcripts** as synced lyrics; optional **position sync** between devices (off by default) | |
| **Your own server** | Plays from servers with a Subsonic interface and from Jellyfin; optional **sync of positions, ratings and playlists** with the server, each with its own switch (off by default) | |
| **Analyzer** | Spectrogram with the whole spectrum, moodbar colors for all analyzers ([how to read both](docs/spektrogramm-und-moodbar.md), in German) | Right-click on the analyzer |
| **Portable mode** | Settings, database and cache in a `portable` folder next to the program | |
| **Import** | Settings, library and covers from Strawberry or Clementine into a portable copy | Tools → *Import from Strawberry / Clementine...* |

All keyboard shortcuts: *Help → Keyboard shortcuts...*, with a search field.

Detailed usage (German): [STRAWBERRYTAG.md](STRAWBERRYTAG.md),
feature scope with limits and history: [FEATURE-PAPIER.md](FEATURE-PAPIER.md).

### Android app

The [Android app](android/) (Android 11 or newer) is a player for the music on the phone with the tools of the desktop version:

<img src="docs/screenshots/android-widget-analyzer.jpg" width="260" alt="Transparent home screen widget with analyzer / Durchsichtiges Widget mit Analyzer">

- **Tags:** field panel, converters with preview, action groups, MusicBrainz, identification by fingerprint, finding incomplete tags
- **Audiobooks and podcasts:** continue listening, speed per work, position sync with the desktop
- **Ratings and play counts:** stars in the player and for several songs at once, sorting by rating and plays, optional sync with the desktop
- **Player:** analyzer in the cover, lyrics, A-B loop, speed, ReplayGain, sleep timer, home screen widgets, optionally on the lock screen, Android Auto with search and voice commands
- **Web radio:** search by name, country and keyword, favorites, your own stations, import and export as M3U, current title, encrypted connections only
- **Optional:** your own server with a Subsonic interface, also in Android Auto, with optional sync of positions, ratings, playlists and the queue
- **Playlists:** favorites and playlists on the device, import and export as M3U, optional sync with the desktop
- **Settings:** export to a file and import, without login data

[Download the APK](https://github.com/FrHolle/Quavel/releases/tag/android-v1.1.0), or build the app from source.

### Download

Releases: <https://github.com/FrHolle/Quavel/releases>

- **Linux:** AppImage for x86_64. GStreamer plugins come from the system, for MIDI files a sound font too. For emojis in color, a color emoji font like Noto Color Emoji has to be installed.
- **Windows:** installer (German/English, its own install folder, an installed Strawberry stays untouched)
  or portable ZIP. Not signed, so SmartScreen warns on first start.
  Not every Linux release is also built for Windows; the releases page shows what is available.

### Portable mode

Put a folder named `portable` next to the AppImage or next to `strawberry.exe`. Then
`portable/config` (settings), `portable/data` (database) and `portable/cache` live there instead of in your user profile.
A portable copy has its own library and runs independently of other installations.
The Discogs token stays in the system keyring. Don't share the `portable` folder.

### Privacy and security

- No telemetry, no usage statistics, no crash reports.
- MusicBrainz and Discogs are only queried when you search.
- No account needed. Sync is off by default and only writes to the folder you choose.
- No API keys compiled in, so Last.fm, ListenBrainz, Tidal, Spotify and Genius don't work in the release.
- Completing tags by fingerprint needs your own free AcoustID key (<https://acoustid.org> → Register your application), entered in the settings under AcoustID.
- Everyone enters their own Discogs token (<https://www.discogs.com> → Settings → Developers).
  It is stored in the keyring and sent only over HTTPS to `api.discogs.com`.

### Building

Same requirements as Strawberry: C++20 compiler, CMake, Qt 6, GStreamer, TagLib, KDSingleApplication and more
(see the [Strawberry](https://github.com/strawberrymusicplayer/strawberry#gear-requirements) documentation).
Optional: `libavif` and `libjxl` for AVIF and JPEG XL covers (`-DENABLE_AVIF=ON/OFF`, `-DENABLE_JXL=ON/OFF`).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DENABLE_LAYERSHELLQT=OFF
cmake --build build -j$(nproc)
./build/strawberry
```

Tests:

```bash
cmake --build build --target tagformatparser_test tagtableeditor_test tagsourcesearch_test tagactions_test tagreader_test
```

Test release (own profile, no installation): `dist/scripts/strawberrytag_build_release.sh`.

### Known limits

- No scripting language, only the fixed action types.
- *Tag → Filename* renames only within the same folder.
- A portable copy doesn't pick up an installation's library automatically (see Import above).
- MIDI files can most likely not be played on Windows, because the synthesizer is missing there.
- Windows build not signed.

### License and notes

GNU General Public License version 3 (see [COPYING](COPYING)), like Strawberry, without any warranty.
Quavel is not affiliated with Strawberry. MusicBrainz metadata is mostly CC0,
Discogs data is subject to the Discogs API terms of use. Covers belong to their rights holders and are meant
for your own collection only.

---

## Deutsch

Quavel (früher Tonwerk und Strawberrytag) ist ein **inoffizieller Fork** des Musikplayers
[Strawberry](https://github.com/strawberrymusicplayer/strawberry).
Mit Strawberry hört und verwaltet man seine Musik, mit Quavel bringt man zusätzlich die Tags in großen Mengen
in Ordnung, ohne in ein separates Tag-Programm zu wechseln, auch unter Linux.
Statt sich durch Dialoge zu arbeiten, bearbeitet man viele Dateien nebeneinander in einer Tabelle, erzeugt Tags aus
Dateinamen (oder Dateinamen aus Tags) und korrigiert die Schreibweise ganzer Alben mit wenigen Aktionen.
Alben findet man bei MusicBrainz und Discogs auch per Textsuche, nicht nur per Fingerabdruck.
Praktisch auch: Wandelt man Musik in ein anderes Format um, kommen die eingebetteten Lyrics mit, auch synchronisierte.
Außerdem läuft es auf Wunsch portabel und übernimmt Einstellungen und Bibliothek aus Strawberry oder Clementine.

Musik und Hörbücher, Hörspiele und Podcasts liegen in einer Bibliothek. Eine [Android-App](android/) bringt die Konverter
(ohne Funktionen wie `$if`) und Aktionen aufs Handy, und Hörpositionen, Bewertungen, Abspielzähler, Playlists und Tag-Änderungen lassen sich zwischen Rechner und Handy über einen
eigenen Ordner abgleichen (mit einem Abgleichprogramm nach Wahl oder auf einem NAS), auf Wunsch Ende-zu-Ende verschlüsselt, ohne Konto.

Die Änderungen werden vor dem Speichern angezeigt und sind bis zum Speichern rückgängig zu machen.

> **Hinweis:** Quavel schreibt direkt in die Musikdateien. Vor dem Speichern eine Sicherung anlegen.

### Besonderheiten

- **Analyzer in den Farben der Moodbar (Desktop):** Alle Analyzer, auch das Spektrogramm, können ihre Farben aus der Moodbar des laufenden Titels an der Abspielposition nehmen.
- **Tag-Werkzeuge auf Rechner und Handy:** Konverter mit Vorschau und Aktionsgruppen, am Desktop und in der Android-App.
- **Hörbücher über Geräte hinweg:** Stelle und Geschwindigkeit je Hörbuch, Hörspiel und Podcast-Folge, abgeglichen über einen eigenen Ordner, auf Wunsch Ende-zu-Ende verschlüsselt, ohne Konto.
- **Bewertungen und Zähler über Geräte hinweg:** Es gilt die neueste Bewertung, gehörte Titel aller Geräte werden zusammengezählt. Auf Wunsch, über denselben Ordner.
- **Playlists über Geräte hinweg:** Auf mehreren Geräten hinzugefügte Titel bleiben alle, gelöscht wird nur hier oder auf allen Geräten. Auf Wunsch, über denselben Ordner.
- **Tag-Änderungen über Geräte hinweg:** Am Handy bearbeitete Tags lassen sich am Rechner übernehmen und umgekehrt, Feld für Feld und mit Rückfrage, wenn beide geändert wurden. Musikdateien werden nicht kopiert. Auf Wunsch, über denselben Ordner.
- **Hören und Üben in einem Programm:** A-B-Schleife, Geschwindigkeit bei gleicher Tonhöhe, Tempo-Schätzung und Noten zum laufenden Titel.

### Funktionen

| Bereich | Kurzbeschreibung | Kürzel |
|---|---|---|
| **Tag-Tabelle** | Eine Zeile pro Datei, Zellen direkt editierbar, Genres der Bibliothek zur Auswahl, Feld-Panel für alle markierten Dateien (`<keep>`, `<blank>`), Reiter für Tags, Titelbild, Songtexte und alles Weitere, ein Speichern für alles, das nur geänderte Felder schreibt, Undo/Redo, auch für das letzte Speichern; ein einzelner Titel öffnet kompakt; öffnet auch einen Ordner ohne Bibliothek | Strg+E oder Rechtsklick → *Tags* → *Tags bearbeiten …*, Strg+S, *Ordner öffnen* Strg+O |
| **Konverter** | Filename → Tag, Tag → Filename, Tag → Tag, mit Vorschau; Formatausdrücke mit Funktionen wie `$if(%disc%,%disc%-)$num(%track%,2)` | Alt+1 / Alt+2 / Alt+3 |
| **Erweiterte Tags** | Alle Textfelder (ID3v2, Vorbis Comments, MP4, APE, ASF), z. B. `ISRC`, `BPM`, `MUSICBRAINZ_*`, `REPLAYGAIN_*` | Alt+T |
| **Aktionen** | Ersetzen, reguläre Ausdrücke, Groß-/Kleinschreibung, Formatstrings, Feld leeren, Leerzeichen bereinigen; Aktionsgruppen | Alt+6, Schnellaktion Alt+5 |
| **Tempo schätzen** | Schlägt die BPM anhand des Tons vor, mit Halb, Doppelt und Mitklopfen; ohne Internet | Alt+7 |
| **A-B-Schleife** | Wiederholt einen Abschnitt eines Titels zum Üben, markiert auf der Positionsleiste | F9 / F10, entfernen mit F11 |
| **Tempo** | Spielt Musik langsamer oder schneller (0,25× bis 2×) bei gleicher Tonhöhe, zum Üben oder Mitschreiben | Strg+- / Strg++, zurück auf 1× mit Strg+0 |
| **MIDI- und Karaoke-Dateien** | Spielt `.mid`, `.midi` und `.kar` ab, mit wählbarer SoundFont (*Einstellungen → Backend*); Karaoke-Text wird nicht angezeigt | |
| **Noten** | Startet das Zusatzprogramm [Quavel Noten](https://github.com/FrHolle/Quavel-Noten), das Noten oder Tabs zum laufenden Titel zeigt (Linux). Es gibt es auch als eigene Android-App, die mit Quavel für Android zusammenarbeitet | Werkzeuge → *Noten öffnen* |
| **Online suchen** | Tags automatisch am Klang vervollständigen (Fingerabdruck); Album suchen bei MusicBrainz (ohne Anmeldung) und Discogs (eigener Token); Zuordnung Datei ↔ Titel, Cover einbetten oder als `cover.jpg` speichern | Strg+T, Alt+S |
| **Export** | Markierte oder alle Dateien als CSV (UTF-8 mit BOM), HTML-Tabelle oder mit eigenen Vorlagen; neue Wiedergabeliste oder M3U-Datei aus den Dateien | Schaltfläche *Export* |
| **Lyrics und Cover** | Lyrics-Editor (auch synchronisiert, LRC/SYLT), Cover-Verwaltung, Cover-Formate **AVIF** und **JPEG XL** | |
| **Musik umwandeln** | Übernimmt eingebettete Lyrics, auch synchronisierte, in die umgewandelte Datei | |
| **Miniplayer** | Rahmenloses Fenster mit eigenem Analyzer, Cover oder Songtext, optional **rundes, rotierendes Cover** | Strg+Umschalt+M |
| **Hörbücher und Podcasts** | Eigener Bereich zum Weiterhören; merkt sich Stelle und **Geschwindigkeit** jedes Hörbuchs, Hörspiels und jeder Podcast-Folge, Musik zwischendurch nimmt sie nicht weg; überwiegend gesprochene Alben zählen ganz dazu, Lieder darin wie Kapitel; liest **Transkripte (SRT/WebVTT)** als synchronisierte Lyrics; auf Wunsch **Abgleich der Positionen** zwischen Geräten (standardmäßig aus) | |
| **Eigener Server** | Spielt von Servern mit Subsonic-Schnittstelle und von Jellyfin; auf Wunsch **Abgleich von Hörpositionen, Bewertungen und Playlists** mit dem Server, je mit eigenem Schalter (standardmäßig aus) | |
| **Analyzer** | Spektrogramm mit dem ganzen Spektrum, Farben aus der Moodbar für alle Analyzer ([beides lesen](docs/spektrogramm-und-moodbar.md)) | Rechtsklick auf den Analyzer |
| **Portable-Modus** | Einstellungen, Datenbank und Cache im Ordner `portable` neben dem Programm | |
| **Import** | Einstellungen, Bibliothek und Cover aus Strawberry oder Clementine in eine portable Kopie | Werkzeuge → *Aus Strawberry / Clementine importieren …* |

Alle Tastenkürzel: *Hilfe → Tastenkürzel …*, mit Suchfeld. Alle Änderungen: *Hilfe → Changelog …*.

Die ausführliche Bedienung steht in [STRAWBERRYTAG.md](STRAWBERRYTAG.md),
der Funktionsumfang mit Grenzen und Historie im [FEATURE-PAPIER.md](FEATURE-PAPIER.md).

### Android-App

Die [Android-App](android/) (ab Android 11) ist ein Player für die Musik auf dem Handy mit den Werkzeugen des Desktop-Programms:

- **Tags:** Feld-Panel, Konverter mit Vorschau, Aktionsgruppen, MusicBrainz, Erkennung per Fingerabdruck, Suche nach unvollständigen Tags
- **Hörbücher und Podcasts:** Weiterhören, Geschwindigkeit je Werk, Abgleich der Positionen mit dem Desktop
- **Bewertungen und Zähler:** Sterne im Player und für mehrere Titel auf einmal, Sortierung nach Bewertung und Häufigkeit, auf Wunsch Abgleich mit dem Desktop
- **Player:** Analyzer im Cover, Songtexte, A-B-Schleife, Geschwindigkeit, ReplayGain, Sleep-Timer, Widget für den Startbildschirm, Android Auto mit Suche und Sprachbefehlen
- **Webradio:** Suche nach Name, Land und Stichwort, Favoriten, eigene Sender, Import und Export als M3U, laufender Titel, nur verschlüsselte Verbindungen
- **Optional:** eigener Server mit Subsonic-Schnittstelle, auch in Android Auto, auf Wunsch mit Abgleich von Hörpositionen, Bewertungen, Playlists und Warteschlange
- **Playlists:** Favoriten und Playlists auf dem Gerät, Import und Export als M3U, auf Wunsch Abgleich mit dem Desktop
- **Einstellungen:** Export in eine Datei und Import, ohne Zugangsdaten

Die APK gibt es [zum Herunterladen](https://github.com/FrHolle/Quavel/releases/tag/android-v1.1.0), die App lässt sich auch aus dem Quelltext bauen.

### Download

Releases: <https://github.com/FrHolle/Quavel/releases>

- **Linux:** AppImage für x86_64. Die GStreamer-Plugins kommen vom System, für MIDI-Dateien auch eine SoundFont. Für farbige Emojis muss eine Farbemoji-Schrift wie Noto Color Emoji installiert sein.
- **Windows:** Installer (Deutsch/Englisch, eigener Installationsordner, ein installiertes Strawberry bleibt unberührt)
  oder portables ZIP. Nicht signiert, daher warnt SmartScreen beim ersten Start.
  Nicht jedes Linux-Release erscheint auch für Windows, die Releases-Seite zeigt, was jeweils verfügbar ist.

### Portable-Modus

Ordner `portable` neben die AppImage-Datei bzw. neben `strawberry.exe` legen. Dann liegen
`portable/config` (Einstellungen), `portable/data` (Datenbank) und `portable/cache` dort statt im Benutzerprofil.
Eine portable Kopie hat eine eigene Bibliothek und läuft unabhängig von anderen Installationen.
Der Discogs-Token liegt weiterhin im Schlüsselbund des Systems. Den Ordner `portable` nicht weitergeben.

### Datenschutz und Sicherheit

- Keine Telemetrie, keine Nutzungsstatistik, keine Absturzberichte.
- MusicBrainz und Discogs werden nur auf ausdrückliche Suche abgefragt.
- Kein Konto nötig. Der Abgleich ist standardmäßig aus und schreibt nur in den gewählten Ordner.
- Keine API-Schlüssel einkompiliert. Last.fm, ListenBrainz, Tidal, Spotify und Genius sind im Release daher nicht nutzbar.
- Das Vervollständigen per Fingerabdruck braucht einen eigenen, kostenlosen AcoustID-Schlüssel (<https://acoustid.org> → Register your application), einzutragen in den Einstellungen unter AcoustID.
- Den Discogs-Token trägt jeder selbst ein (<https://www.discogs.com> → Settings → Developers).
  Er wird im Schlüsselbund gespeichert und nur per HTTPS an `api.discogs.com` gesendet.

### Bauen

Voraussetzungen wie bei Strawberry: C++20-Compiler, CMake, Qt 6, GStreamer, TagLib, KDSingleApplication und weitere
(Liste in der Dokumentation von [Strawberry](https://github.com/strawberrymusicplayer/strawberry#gear-requirements)).
Optional: `libavif` und `libjxl` für AVIF- und JPEG-XL-Cover (`-DENABLE_AVIF=ON/OFF`, `-DENABLE_JXL=ON/OFF`).

Befehle zum Bauen und für die Tests: siehe [Building](#building) im englischen Teil.

Release zum Testen (eigenes Profil, ohne Installation): `dist/scripts/strawberrytag_build_release.sh`.

### Bekannte Grenzen

- Keine Skriptsprache, nur die festen Aktionstypen.
- *Tag → Filename* benennt nur im selben Ordner um.
- Die portable Kopie übernimmt die Bibliothek einer Installation nicht automatisch (Import siehe oben).
- MIDI-Dateien lassen sich unter Windows voraussichtlich nicht abspielen, weil dort der Synthesizer fehlt.
- Windows-Build nicht signiert.

### Lizenz und Hinweise

GNU General Public License Version 3 (siehe [COPYING](COPYING)), wie Strawberry, ohne jede Gewährleistung.
Quavel steht in keiner Verbindung zu Strawberry. Metadaten von MusicBrainz stehen überwiegend unter CC0,
Discogs-Daten unterliegen den Discogs-API-Nutzungsbedingungen. Cover gehören den Rechteinhabern und sind nur
für die eigene Sammlung gedacht.
