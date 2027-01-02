# Quavel

**Music player and tag editor for Linux, Windows and Android / Musikplayer und Tag-Editor für Linux, Windows und Android**

**[English](#english)** | **[Deutsch](#deutsch)**

![Main window with the context view: cover and lyrics next to the playlist / Hauptfenster mit Kontextansicht](docs/screenshots/hauptfenster-kontext.png)

![Playlist with moodbar column, colored position bar and waveform / Wiedergabeliste mit Moodbar-Spalte, farbiger Positionsleiste und Wellenform](docs/screenshots/hauptfenster-moodbar.png)

![Tag table: edit many files at once / Tag-Tabelle: mehrere Dateien gleichzeitig bearbeiten](docs/screenshots/tag-tabelle.png)

| Mini player: spectrogram / Spektrogramm | Mini player: bar analyzer / Balken-Analyzer |
|---|---|
| ![Mini player with spectrogram](docs/screenshots/miniplayer-spektrogramm.png) | ![Mini player with bar analyzer](docs/screenshots/miniplayer-balken.png) |

---

## English

Quavel plays your own music, audiobooks and radio plays, cleans up their tags, and keeps desktop and phone in step, without a
cloud service.

**[Download](https://github.com/FrHolle/Quavel/releases)** · Linux (AppImage), Windows (installer or portable ZIP),
[Android APK](https://github.com/FrHolle/Quavel/releases/tag/android-v1.1.0)

The desktop version is an unofficial fork of the music player [Strawberry](https://github.com/strawberrymusicplayer/strawberry).

### What makes Quavel different

- **Your phone and your computer know the same things.** Listening positions, ratings, play counts, playlists and even tag changes
  are synced through a folder of your own (kept in sync by a program of your choice, or on a NAS). No account, optionally
  end-to-end encrypted, and no music files are copied.
- **Audiobooks don't lose their place.** Every audiobook, radio play and podcast episode keeps its own position and speed, no
  matter how much music you play in between. SRT/WebVTT transcripts run along like synced lyrics.
- **A tag editor inside the player, on the phone too.** Edit hundreds of files in one table, build tags from file names and the
  other way round, fix whole albums with a few actions, look them up on MusicBrainz. Changes are shown before saving.
- **Made for practising.** A-B loop, slower or faster at the same pitch, tempo estimate, MIDI playback and sheet music or tabs for
  the current track with [Quavel Noten](https://github.com/FrHolle/Quavel-Noten) (Linux and Android).
- **Analyzers in the colors of the song.** All analyzers, the spectrogram included, can follow the moodbar of the playing track
  ([how to read them](docs/spektrogramm-und-moodbar.md), in German).
- **Covers that move.** AVIF and JPEG XL covers, and animated ones (GIF, PNG, WebP, AVIF, JPEG XL), on the desktop and on Android.
- **Lyrics come along.** Converting music to another format keeps the embedded lyrics, synced ones too.
- **Runs without proprietary services too.** Desktop and Android app work without them and without an account; the Android app needs no
  vendor services on the phone.

### Also on board

**Desktop:** undo of the last save, search on Discogs, export as CSV, HTML or with your own templates,
mini player with a spinning cover, portable mode, import from Strawberry or
Clementine.

**Android** (11 or newer): analyzer in the cover, home screen widgets, player on the lock screen, Android Auto with search and voice
commands, web radio, ReplayGain, sleep timer.

**Your own server:** plays from servers with a Subsonic interface (on the desktop from Jellyfin too) and can sync positions, ratings
and playlists with them.

<img src="docs/screenshots/android-widget-analyzer.jpg" width="260" alt="Transparent home screen widget with analyzer">

Manual (German): [STRAWBERRYTAG.md](STRAWBERRYTAG.md) · All features and limits: [FEATURE-PAPIER.md](FEATURE-PAPIER.md)

### Good to know

- Quavel writes directly to your music files. Make a backup before saving.
- Linux: GStreamer plugins come from the system, for MIDI files a sound font too.
- Windows: not signed, so SmartScreen warns on first start. MIDI files can most likely not be played. Not every release has a
  Windows build.
- Portable mode: a folder named `portable` next to the program keeps settings and library there.
- Privacy: no telemetry, no usage statistics, no crash reports. Sync is off by default.
- Completing tags by fingerprint needs your own free [AcoustID](https://acoustid.org) key, Discogs your own token. No API keys are
  compiled in, so Last.fm, ListenBrainz, Tidal, Spotify and Genius don't work in the release.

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

### License and notes

GNU General Public License version 3 (see [COPYING](COPYING)), like Strawberry, without any warranty.
Quavel is not affiliated with Strawberry. MusicBrainz metadata is mostly CC0,
Discogs data is subject to the Discogs API terms of use. Covers belong to their rights holders and are meant
for your own collection only.

---

## Deutsch

Quavel spielt die eigene Musik, Hörbücher und Hörspiele, bringt ihre Tags in Ordnung und hält Rechner und Handy auf demselben
Stand, ohne Cloud-Dienst.

**[Herunterladen](https://github.com/FrHolle/Quavel/releases)** · Linux (AppImage), Windows (Installer oder portables ZIP),
[Android-APK](https://github.com/FrHolle/Quavel/releases/tag/android-v1.1.0)

Die Desktop-Version ist ein inoffizieller Fork des Musikplayers [Strawberry](https://github.com/strawberrymusicplayer/strawberry).

### Was Quavel besonders macht

- **Handy und Rechner wissen dasselbe.** Hörpositionen, Bewertungen, Abspielzähler, Playlists und sogar Tag-Änderungen werden über
  einen eigenen Ordner abgeglichen (mit einem Abgleichprogramm nach Wahl oder auf einem NAS). Ohne Konto, auf Wunsch Ende-zu-Ende
  verschlüsselt, und ohne Musikdateien zu kopieren.
- **Hörbücher verlieren ihre Stelle nicht.** Jedes Hörbuch, Hörspiel und jede Podcast-Folge behält eigene Stelle und
  Geschwindigkeit, egal wie viel Musik dazwischen läuft. Transkripte (SRT/WebVTT) laufen wie synchronisierte Lyrics mit.
- **Ein Tag-Editor im Player, auch auf dem Handy.** Viele Dateien in einer Tabelle bearbeiten, Tags aus Dateinamen erzeugen und
  umgekehrt, ganze Alben mit wenigen Aktionen korrigieren, bei MusicBrainz nachschlagen. Änderungen sind vor dem Speichern zu sehen.
- **Gemacht zum Üben.** A-B-Schleife, langsamer oder schneller bei gleicher Tonhöhe, Tempo-Schätzung, MIDI-Wiedergabe sowie Noten
  oder Tabs zum laufenden Titel mit [Quavel Noten](https://github.com/FrHolle/Quavel-Noten) (Linux und Android).
- **Analyzer in den Farben des Titels.** Alle Analyzer, auch das Spektrogramm, können der Moodbar des laufenden Titels folgen
  ([so liest man sie](docs/spektrogramm-und-moodbar.md)).
- **Cover, die sich bewegen.** Cover in AVIF und JPEG XL, auch animierte (GIF, PNG, WebP, AVIF, JPEG XL), am Desktop und in Android.
- **Lyrics kommen mit.** Beim Umwandeln in ein anderes Format bleiben die eingebetteten Lyrics erhalten, auch synchronisierte.
- **Läuft auch ohne proprietäre Dienste.** Desktop-Programm und Android-App laufen ohne sie und ohne Konto; die Android-App braucht keine
  Herstellerdienste auf dem Handy.

### Außerdem dabei

**Desktop:** Zurücknehmen des letzten Speicherns, Suche bei Discogs, Export als CSV, HTML oder mit eigenen Vorlagen,
Miniplayer mit rotierendem Cover,
Portable-Modus, Import aus Strawberry oder Clementine.

**Android** (ab 11): Analyzer im Cover, Widgets für den Startbildschirm, Player über dem Sperrbildschirm, Android Auto mit Suche und
Sprachbefehlen, Webradio, ReplayGain, Sleep-Timer.

**Eigener Server:** spielt von Servern mit Subsonic-Schnittstelle (am Desktop auch von Jellyfin) und gleicht auf Wunsch
Hörpositionen, Bewertungen und Playlists mit ihnen ab.

Bedienung: [STRAWBERRYTAG.md](STRAWBERRYTAG.md) · Alle Funktionen und Grenzen: [FEATURE-PAPIER.md](FEATURE-PAPIER.md)

### Gut zu wissen

- Quavel schreibt direkt in die Musikdateien. Vor dem Speichern eine Sicherung anlegen.
- Linux: Die GStreamer-Plugins kommen vom System, für MIDI-Dateien auch eine SoundFont.
- Windows: nicht signiert, daher warnt SmartScreen beim ersten Start. MIDI-Dateien lassen sich voraussichtlich nicht abspielen.
  Nicht jedes Release hat einen Windows-Build.
- Portable-Modus: Ein Ordner `portable` neben dem Programm nimmt Einstellungen und Bibliothek auf.
- Datenschutz: keine Telemetrie, keine Nutzungsstatistik, keine Absturzberichte. Der Abgleich ist ab Werk aus.
- Das Vervollständigen per Fingerabdruck braucht einen eigenen, kostenlosen [AcoustID](https://acoustid.org)-Schlüssel, Discogs
  einen eigenen Token. Es sind keine API-Schlüssel einkompiliert, Last.fm, ListenBrainz, Tidal, Spotify und Genius funktionieren
  im Release daher nicht.

Bauen aus dem Quelltext: siehe [Building](#building) im englischen Teil.

### Lizenz und Hinweise

GNU General Public License Version 3 (siehe [COPYING](COPYING)), wie Strawberry, ohne jede Gewährleistung.
Quavel steht in keiner Verbindung zu Strawberry. Metadaten von MusicBrainz stehen überwiegend unter CC0,
Discogs-Daten unterliegen den Discogs-API-Nutzungsbedingungen. Cover gehören den Rechteinhabern und sind nur
für die eigene Sammlung gedacht.
