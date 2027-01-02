# Quavel für Android

Moderner Musikplayer für die eigene Musiksammlung, mit den Tag-Werkzeugen des
Desktop-Quavel. Kotlin, Jetpack Compose (Material 3 Expressive), Media3/ExoPlayer,
jaudiotagger. Mindestens Android 11.

Die Oberfläche gibt es auf Englisch (Standard, `res/values/strings.xml`) und
Deutsch (`res/values-de/strings.xml`). Sie folgt der Systemsprache; ab Android 13
lässt sich die Sprache auch in den Systemeinstellungen nur für Quavel wählen.
Klassen ohne Zugriff auf Ressourcen melden Texte als `UiText`.

## Leitidee

Der Player steht im Vordergrund, Tagging ist immer einen Tipp entfernt.
Vorbilder für die Bedienung waren verbreitete Android-Player:

| Idee | übernommen als |
|---|---|
| Material-You-Player mit Farben aus dem Cover | Farbschema folgt dem laufenden Cover, weich überblendet |
| schwebender Miniplayer, der zum Vollbild aufgeht | Miniplayer über der Navigation, Tippen/Wischen nach oben öffnet, seitlich wischen springt |
| großes Cover, wischen für Weiter/Zurück | Cover im Vollbild-Player, mit Wischgeste |
| wellige Fortschrittsleiste (Material 3 Expressive) | `WavySeekBar`, schwingt nur während der Wiedergabe |
| Knöpfe mit Formwechsel, verbundene Auswahl, Gruppen in den Einstellungen (Material 3 Expressive) | `ui/Expressive.kt`; bei „Animationen entfernen“ steht alles still |
| Sleep-Timer mit Restzeit in der Leiste des Players | `SleepTimer`, läuft im Wiedergabedienst weiter, auch wenn die App geschlossen ist; auf Wunsch bis zum Ende des Titels oder Kapitels |
| Mehrfachwerte bei Interpreten (`;`, `feat.`) | Interpreten-Liste teilt Mehrfachwerte auf |
| Warteschlange als eigenes Blatt | Warteschlange: springen, am Griff verschieben, zum Entfernen wischen, leeren, mit „Rückgängig“ |
| synchronisierte Songtexte | LRC aus den Tags (auch ID3 `SYLT`), einer Datei oder von LRCLIB, aktuelle Zeile hervorgehoben, Antippen springt |
| kein Internet nötig | Netz nur für MusicBrainz, AcoustID und LRCLIB, nur auf Knopfdruck oder nach Rückfrage, und für Webradio und den eigenen Server, wenn benutzt |

Aus dem Desktop-Miniplayer: **rundes Cover, dreht sich wie eine CD**
(eine Umdrehung in 6 Sekunden, Pause hält an), im Menü des Players.

**Animierte Cover**, eingebettet oder als Bilddatei im Albumordner, laufen im Vollbild-Player,
solange der Titel spielt, und halten bei Pause an. Überall sonst, beim runden Cover
und bei „Animationen entfernen“ in den Systemeinstellungen steht das Standbild.
Es laufen dieselben Formate wie am Desktop:

| Format | Dekodiert von |
|---|---|
| GIF, WebP | Android |
| PNG (APNG) | eigener Code (`data/Apng.kt`), Einzelbilder von Android |
| AVIF | libavif, offizielle Android-Anbindung (`org.aomedia.avif.android:avif`, BSD-2-Clause) |
| JPEG XL | jxl-coder (`io.github.awxkee:jxl-coder`, Apache-2.0) mit dem Rust-Decoder jxl-rs von libjxl (BSD-3-Clause) |

Beide Bibliotheken zeigen auch Standbilder, die Android nicht liest (JPEG XL, AVIF
auf Android 11). Sie enthalten nativen Code für alle vier Architekturen und
vergrößern die APK um etwa 10 MB.
Code: `data/AnimatedImage.kt` (Erkennung), `data/FrameSources.kt`,
`data/CoverAnimation.kt`, `data/ExtraFormats.kt`, `ui/PlayerArtwork.kt`.

**Bilddateien im Albumordner:** Ohne Weiteres zeigt die App dort nur JPEG und PNG als
Standbild, so wie Android sie liefert. Unter „Darstellung“ lässt sich der Musikordner
einmal freigeben, nur zum Lesen. Danach gelten die Regeln vom Desktop: JPEG, PNG, GIF,
WebP, AVIF und JPEG XL, zuerst Namen mit „front“, dann mit „cover“, sonst das größte Bild.
Ein eingebettetes Cover geht immer vor. Neue Bilder werden nach spätestens einer Minute
gefunden, schon angezeigte Cover erst nach einem Neustart der App ersetzt. Es gibt einen
freigegebenen Ordner, Musik auf einer zweiten Speicherkarte bleibt beim Bisherigen.
Code: `data/AlbumFolder.kt`.

**Analyzer im Cover:** Balken (Vorgabe) und die Arten vom Desktop am unteren Rand des Covers, aus dem
laufenden Ton berechnet. Beschreibung: [docs/analyzer.md](docs/analyzer.md).

**Sortierung:** Titel nach Name, zuletzt gehört, zuletzt hinzugefügt,
Interpret, Bewertung oder Häufigkeit, Alben auch nach Jahr; die Wahl bleibt gespeichert. Fehlende Angaben
stehen am Ende. Abgespielt wird in der sichtbaren Reihenfolge (`data/Sorting.kt`).
Ordner haben eine eigene Reihenfolge, auch in Android Auto: Enthält ein Ordner genau ein
Album mit eindeutigen Nummern, gelten CD- und Titelnummer, sonst der Dateiname
(`sortedInFolder` in `data/Library.kt`).
Als gehört gilt Musik vom Gerät nach 10 Sekunden am Stück; Hörwerke zählen nicht
mit, sie stehen unter „Weiterhören“ (`playback/PlayedTracker.kt`,
`data/PlayHistory.kt`).

**Warteschlange:** Der laufende Titel lässt sich verschieben, aber nicht
entfernen; „Leeren“ lässt ihn stehen und spielt ihn weiter. Ist er der letzte,
beendet „Leeren“ nach Rückfrage die Wiedergabe. Verschieben und Entfernen gibt es
auch als Aktionen für Screenreader (`ui/QueueList.kt`, `playback/QueueRows.kt`).

**Widget** für den Startbildschirm in drei Varianten: deckend, halbtransparent
und transparent (weiße Schrift mit Schatten, auch auf hellen Hintergründen
lesbar). Cover, Titel, Interpret, Zurück/Abspielen/Weiter darunter; Standardgröße 4×2,
in der Größe veränderbar. Läuft nichts, öffnet ein Tipp die App.
Passt der Titel nicht hinein, läuft er nach 2 Sekunden einmal ganz durch und steht danach wieder am Anfang, das schont den Akku. Der nächste
Titel läuft wieder durch. Die Animation läuft allein im Launcher, ohne die App zu wecken.
Mit „Animationen entfernen“ in den Systemeinstellungen steht der Titel gekürzt; das gilt ab dem nächsten Titel oder
Knopfdruck (`widget/PlayerWidget.kt`, `widget/Marquee.kt`).

**Widget mit Analyzer:** dieselben drei Varianten, dazu der Analyzer Boom zwischen Interpret und Knöpfen, unabhängig von der
Art im Cover. Er passt in 4×2 und wächst mit der Höhe des Widgets. Er läuft nur, solange Musik spielt, der Bildschirm an und
nicht gesperrt ist und die App nicht im Vordergrund steht. Ob eine andere App das Widget verdeckt, teilt Android nicht mit,
dann läuft er weiter (`widget/WidgetAnalyzer.kt`).

**Widget nur mit Analyzer:** ebenfalls in drei Varianten, zeigt die in den Einstellungen für das Cover gewählte Art. Steht sie
auf „Aus“, erklärt ein kurzer Hinweis das. Ein Tipp öffnet die App.

**Widget für einen ganzen Bildschirm:** großes Cover, Titel, Interpret, Analyzer Boom und große Knöpfe, deckend. Es füllt eine
leere Seite des Startbildschirms und lässt sich verkleinern.

**Player über dem Sperrbildschirm:** einschaltbar in den Einstellungen unter „Darstellung“, ab Werk aus. Ist der große Player beim
Sperren offen, erscheint er beim Einschalten des Bildschirms wieder, ohne zusätzliche Berechtigung. Das Gerät bleibt gesperrt:
Gezeigt werden nur Cover, Analyzer, Titel, Fortschritt und die Wiedergabeknöpfe, alles andere erst nach dem Entsperren. Wischen
nach unten oder „Zurück“ führt zum normalen Sperrbildschirm (`MainActivity.kt`, `ui/LockedPlayer.kt`).

**A-B-Schleife** zum Üben: „A–B“ im Vollbild-Player setzt Anfang und Ende an der
aktuellen Stelle, der Bereich ist auf der Fortschrittsleiste markiert und läuft auch
bei ausgeschaltetem Bildschirm, bis die Schleife entfernt wird oder ein anderer Titel
kommt. Nichts davon wird gespeichert (`playback/AbLoop.kt`, `playback/AbLoopPlayer.kt`).
**Geschwindigkeit** von 0,25× bis 2× bei gleicher Tonhöhe, auch für Musik, etwa zum Üben oder
Mitschreiben. Bei Musik gilt sie über Titel hinweg bis zum Zurückstellen oder Beenden und wird
nicht gespeichert; Hörwerke behalten ihre eigene. Läuft Musik nicht normal schnell, zeigen beide
Player das an, ein Tipp darauf stellt zurück.
**Hell und dunkel:** wie das System (Vorgabe), hell oder dunkel, in den Einstellungen wählbar (`ui/theme/Theme.kt`).
**Lautstärke angleichen** (ReplayGain, ab Werk aus): nach Titel oder Album, mit Vorverstärkung, aus den Werten in den Tags,
bei Opus auch `R128_TRACK_GAIN` und `R128_ALBUM_GAIN`. Lauter wird ein Titel nur, soweit sein Spitzenwert es ohne Übersteuern
zulässt. Titel ohne Werte bleiben unverändert (`playback/ReplayGain.kt`).
**Fehler bei der Wiedergabe:** Ein defekter Titel wird gemeldet und übersprungen, nach drei hintereinander hält die Wiedergabe an.
Fehlt die Verbindung zum Server, versucht es die App eine Weile weiter und hält dann an der Stelle an (`playback/PlaybackProblems.kt`).
**Wiederholen** schaltet zwischen aus, Warteschlange und Titel um und nennt den Modus.

**MIDI- und Karaoke-Dateien** (`.mid`, `.midi`, `.kar`) spielt das MIDI-Modul von
Media3 (`androidx.media3:media3-exoplayer-midi`, Apache-2.0) mit eigenen
Instrumentenklängen, eine SoundFont lässt sich nicht wählen. Sein Synthesizer JSyn
(Apache-2.0) kommt als einziges Paket von JitPack, mit fester Version und Prüfsumme
(`gradle/verification-metadata.xml`). Titel und Länge liest die App aus der Datei, Tags
lassen sich nicht speichern (`tagging/MidiFile.kt`, `playback/MidiExtractors.kt`).

**Noten:** Die eigene App [Quavel Noten](https://github.com/FrHolle/Quavel-Noten#android) zeigt Noten
und Tabs zum laufenden Titel und steuert die Wiedergabe. Einzustellen ist dafür hier nichts.

**Android Auto:** Quavel erscheint als Medien-App im Auto, mit den Reitern „Start“ (Weiterhören, Alles zufällig,
Zuletzt hinzugefügt), „Musik“ (Playlists, Alben, Interpreten, Genres, Ordner, Titel) und „Hörwerke“. Alben und Hörwerke
erscheinen als Kacheln mit Cover, Hörwerke auch mit dem gehörten Anteil. Ein Titel spielt die Liste, aus der er stammt;
Hörwerke gehen im Auto ohne Rückfrage an der gemerkten Stelle weiter. Lange Listen sind nach
Anfangsbuchstaben geteilt. Die Anzeige zeichnet Android Auto selbst. Für Apps, die nicht aus dem
Play Store kommen, müssen in den Entwicklereinstellungen von Android Auto „Unbekannte Quellen“
erlaubt sein. Die Suche findet Hörwerke, Playlists, Alben, Interpreten, Titel und Genres; „Spiele … mit Quavel“ spielt
den besten Treffer, ohne Namen geht es mit der Warteschlange weiter. Zusätzliche Knöpfe, auch in der Benachrichtigung:
bei Musik Zufall, Wiederholen und Favorit, bei Hörwerken 10 Sekunden zurück, 30 Sekunden vor und Geschwindigkeit, bei
Sendern nur Favorit. Gibt es Radio-Favoriten, kommt der Reiter „Radio“ dazu; er braucht keinen Zugriff auf die Musik.
Ist der eigene Server eingerichtet, kommt auch er in die Übersicht: als Reiter „Server“, zusammen mit Radio-Favoriten als ein Reiter
„Streaming“ (`auto/`).

**Songtext:** Ein Tipp aufs Cover oder auf „Songtext“ zeigt den Text aus den
Tags. Fehlt er, sucht „Bei LRCLIB suchen“ nach Titel, Interpret, Album und Länge
(erst genauer Abruf, dann Suche; Treffer mit ±5 s Abweichung, synchronisierte
zuerst, „Anderer Treffer“ blättert). Nach der ersten Suche fragt das Panel,
ob es für die nächsten Titel ohne Songtext selbst suchen soll; das gilt nur,
solange es offen ist, sonst wird nie von selbst gesucht.
„In Tags speichern“ schreibt den Treffer (ohne Steuerzeichen, höchstens
256 K Zeichen) in die Datei (ID3 `USLT`, Vorbis/FLAC `LYRICS`, MP4 `©lyr`) mit
Schreibfreigabe von Android; vorhandener Text wird nur nach Rückfrage ersetzt
(`lyrics/`). „Datei“ öffnet ein Transkript (SRT, WebVTT), eine LRC- oder
Textdatei und speichert den gezeigten Text als SRT, WebVTT, LRC oder Text. Das
läuft über die Dateiauswahl des Systems, ohne zusätzliche Berechtigung.

**Wiedergabe bleibt erhalten:** Warteschlange, aktueller Titel, Stelle, Zufall und
Wiederholen werden gespeichert (`warteschlange.json` im App-Speicher, ohne
Cloud-Sicherung). Nach dem Beenden steht beim nächsten Start der letzte Titel
angehalten an seiner Stelle im Player; Abspielen macht dort weiter. Wird die App
während der Wiedergabe weggewischt, spielt sie weiter, solange der Player in den
Benachrichtigungen steht. Sonst hält sie an und wird beendet.

**Hörpositionen:** Hörbücher, Hörspiele und Podcasts (erkannt über Genre,
MediaStore oder `.m4b`) merken sich nach mehr als 2 Minuten Hören ihre Stelle,
auch wenn zwischendurch Musik läuft. Gespeichert auf dem Gerät
(`hoerpositionen.json`), ohne Cloud-Sicherung.

**Hörwerke:** Der Reiter „Hörwerke“ zeigt oben „Weiterhören“ und darunter alle
Hörbücher, Hörspiele und Podcasts; „Weiterhören“ steht auch als Zeile in der
Bibliothek. Vor dem Fortsetzen fragt die App „Weiter bei …?“ und macht ohne
Antwort nach 5 Sekunden weiter. Die Geschwindigkeit wird für jedes Werk gemerkt,
Kapitel werden nie zufällig gespielt. Ein Album, das überwiegend gesprochen ist,
gehört ganz zum Hörwerk, auch mit Liedern darin; ein Album lässt sich auch von
Hand als Hörbuch oder Musik behandeln. Genres, Ordner, Fristen und Rückfrage
stehen in den Einstellungen (`resume/`, `ui/SpokenWorks.kt`).
Angefangene Hörwerke von anderen Geräten, deren Dateien hier fehlen, stehen im
Reiter ausgegraut unter „Weiterhören“ und lassen sich dort nicht abspielen. Das
Cover kommt vom eigenen Server, wenn die Anbindung eingeschaltet ist und es das
Album dort gibt (`resume/MissingWork.kt`).

**Mit anderen Geräten abgleichen (optional, aus):** Über das Sync-Symbol oben in der
Bibliothek einen Ordner wählen, den ein anderes
Programm auf allen Geräten gleich hält, und dort einen Sync einrichten
oder einem bestehenden (etwa vom Desktop) beitreten. Optional Ende-zu-Ende mit
einer Passphrase verschlüsselt (age-Format); der Schlüssel liegt dann mit dem
Android Keystore geschützt auf dem Gerät. Ordner eines Cloud-Dienstes lassen sich
direkt wählen, wenn dessen App das unterstützt, sonst über eine Abgleich-App, die
einen Ordner auf dem Gerät mit der Cloud gleich hält. Abgeglichen wird beim Start, kurz
nach Pause oder Stopp, wenn die App in den Hintergrund geht, und alle 5
Minuten, solange sie läuft. Format: `../docs/sync-format-v1.md`, Code:
`app/src/main/java/strawberrytag/android/sync/`.

**Bewertungen und Zähler:** Sterne im Player, im Querformat in dessen Menü, und für
mehrere Titel über langes Drücken und „Bewerten …“; der gewählte Stern
noch einmal angetippt entfernt die Bewertung. Gezählt wird Musik vom Gerät, die bis
zum Ende lief, nicht eine A-B-Schleife, Hörwerke oder Titel vom Server
(`playback/PlayCounter.kt`). Beides liegt in `quavel-sync.db`, nicht in den Dateien
(`sync/TitleStore.kt`). Auf der Seite des Abgleichs lässt sich beides mit
anderen Geräten abgleichen; vor dem ersten Mal zeigt eine Vorschau, was sich ändert.

**Playlists abgleichen:** Auf derselben Seite, mit derselben Vorschau: die Favoriten und
alle eigenen Playlists, am Desktop die mit Stern. Titel, die auf dem Gerät fehlen,
bleiben ausgegraut an ihrer Stelle. Beim Löschen einer abgeglichenen Playlist gibt es
die Wahl „Nur hier“ oder „Auf allen Geräten“; entfernte Playlists lassen sich auf der
Seite des Abgleichs zurückholen (`sync/PlaylistSyncModule.kt`, `sync/SyncPlaylists.kt`).

**Tag-Änderungen abgleichen:** Auf derselben Seite, ab Werk aus. Ab dem Einschalten
gespeicherte Tags werden den anderen Geräten angeboten, ihre Änderungen stehen unter
„Tag-Änderungen anderer Geräte“ je Feld zur Wahl: übernehmen, hier nicht, später.
Konflikte sind nie vorausgewählt, die Wahl gilt dann für alle Geräte. Geschrieben wird
nur, wenn in der Datei noch der gezeigte Wert steht, und das Letzte lässt sich
zurücknehmen. Musikdateien und Cover werden nicht übertragen. Format:
`../docs/sync-tags-format-v1.md`, Code: `sync/TagChangeStore.kt`, `sync/TagProposals.kt`,
`sync/TagApplier.kt`, `ui/TagChangesScreen.kt`.

**Webradio:** Der Reiter „Radio“ zeigt Favoriten, eigene Sender und die Sender des eigenen Servers. „Sender suchen“ fragt das
freie Verzeichnis [Radio Browser](https://www.radio-browser.info) nach Name, Land und Stichwort, erst auf Knopfdruck. „Eigene
Adresse“ nimmt die Adresse eines Datenstroms oder einer `.m3u`- oder `.pls`-Datei. Gespielt werden MP3, AAC, Ogg und HLS,
ausschließlich über verschlüsselte Verbindungen (`https`); bietet ein Sender keine an, sagt das eine Meldung. Sendet der Sender
den laufenden Titel mit, steht er im Player, in der Benachrichtigung und im Widget. Springen, Geschwindigkeit, A-B-Schleife und
Songtext gibt es bei Sendern nicht, gezählt und gemeldet wie ein Titel werden sie auch nicht. Reißt die Verbindung ab,
verbindet die App eine Weile neu; nach einer Pause geht es live weiter. Das Herz im Player oder in der Liste merkt einen Sender
als Favoriten.
Import und Export als M3U-Datei stehen im Menü des Reiters. Selbst eingegebene Adressen können Zugangsschlüssel enthalten, die
dann lesbar in der Datei stehen; darauf weist die App vorher hin.
Ab Werk erfährt das Verzeichnis, welcher seiner Sender gestartet wurde, daraus entsteht dort die Beliebtheit. Das lässt sich in
den Einstellungen unter „Streaming“ abschalten.
Code: `app/src/main/java/strawberrytag/android/radio/`, `playback/RadioPlayback.kt`, `ui/RadioScreen.kt`, `auto/AutoRadio.kt`.

**Eigener Server (optional, aus):** In den Einstellungen (Zahnrad) unter „Streaming“, „Eigener Server“
einen Server mit Subsonic-Schnittstelle einrichten.
Hat der Server ein eigenes „Subsonic API password“, dieses aus den Einstellungen nehmen,
nicht das Kontopasswort. Danach gibt es den Bereich „Server“ mit Alben und Suche.
Nur HTTPS; gesendet wird je Anfrage ein neuer Einmal-Token statt des Passworts.
Adresse, Benutzer und Passwort liegen mit dem Android Keystore verschlüsselt auf
dem Gerät, ohne Sicherung; Warteschlange, Widget und Sperrbildschirm sehen nur
Adressen ohne Anmeldung. In den Einstellungen (Zahnrad) gibt es die Streaming-Qualität
getrennt für WLAN und mobile Daten und, wenn gewünscht, das Melden gehörter Titel an
den Server. Favoriten (Herz im Player) und Playlists des Servers lassen sich nutzen,
Hörbücher und Podcasts vom Server merken sich ihre Stelle wie lokale Dateien. Ein
kleines Wolken-Symbol zeigt Titel vom Server, auch im Widget. Kennt ein Server keine Anmeldung mit Token,
sendet die App das Passwort selbst, weiterhin nur über HTTPS, und weist darauf hin.

Auf Wunsch gleicht die App Titel vom Server mit ihm ab: Hörpositionen, Bewertungen, Playlists und Warteschlange, je mit
eigenem Schalter bei „Eigener Server“, ab Werk aus und zuerst mit Vorschau. Die später gehörte Stelle gilt, eine noch nicht
gesendete eigene Bewertung geht vor. Playlists des Servers lassen sich umsortieren, umbenennen und löschen, eine gelöschte
ist 30 Tage wiederherstellbar. Die Warteschlange eines anderen Geräts wird nur angeboten. Code: `server/sync/`.
Code: `app/src/main/java/strawberrytag/android/server/`.

**Playlists:** Im Reiter „Playlists“ stehen die Favoriten und eigene Listen. Titel kommen über langes Drücken und
„Zur Playlist hinzufügen“ hinein, der laufende Titel auch über das Menü oder das Herz im Player. In der Liste am Griff
verschieben, zum Entfernen wischen. Umbenannte Dateien findet die App wieder, fehlende bleiben ausgegraut stehen.
Import und Export als M3U-Datei; beim Import dürfen die Pfade von einem anderen Gerät stammen
(`data/Playlists.kt`, `data/M3u.kt`, `ui/PlaylistScreens.kt`).

**Einstellungen exportieren und importieren:** In den Einstellungen (Zahnrad) unter „Einstellungen sichern“.
Der Export ist eine JSON-Datei mit Darstellung, Wiedergabe, Sortierung, Aktionen und Mustern für Tags, Erkennung der Hörwerke
und Streaming-Qualität, auf Wunsch auch mit Sendern und Favoriten des Webradios. Zugangsdaten, AcoustID-Schlüssel, Sync-Ordner und Hörpositionen sind nicht dabei und
bleiben beim Import unverändert. Sender kommen beim Import dazu, vorhandene bleiben. Der Import fragt vorher nach und übernimmt nur bekannte, gültige Werte. Exporte
vom Desktop lassen sich nicht einlesen (`data/SettingsTransfer.kt`).

## Tagging

- **„Tags“** im Vollbild-Player, in der Auswahlleiste der Bibliothek
  (lange tippen = auswählen), bei Alben und Gruppen; langes Tippen auf ein
  Album, einen Interpreten, ein Genre oder einen Ordner öffnet ein Menü mit
  „Abspielen“, „Als Nächstes“, „Anhängen“ und „Tags bearbeiten“.
- **Feld-Panel** wie in der Tag-Tabelle: unterschiedliche Werte stehen als
  `<keep>`, `<blank>` leert ein Feld; geänderte Felder sind rot mit `*`.
  Hat ein Feld in der Datei mehrere Werte, steht das darunter; eine Änderung ersetzt alle.
- **Dateiname → Tag**, **Tag → Dateiname**, **Tag → Tag** mit Vorschau,
  `%dummy%`, Ordnerebenen mit `/`, `%track2%`/`%disc2%` zweistellig,
  `%track3%`/`%track4%` drei-/vierstellig; zuletzt benutzte Muster werden gemerkt.
  Sonderzeichen in Dateinamen werden wie am Desktop durch ähnlich aussehende
  ersetzt (`AC∕DC꞉ Back？`), wählbar sind auch einfache Zeichen und Unterstriche.
- **Aktionen**: Ersetzen, Regex (`$1`/`\1`), Groß-/Kleinschreibung, Format,
  Feld leeren, Leerzeichen bereinigen. Gleiches JSON-Format wie die
  Aktionsgruppen am Desktop.
- **MusicBrainz**: Suche nach Interpret + Album oder nach einzelnen Liedern
  (Titel + Interpret, mit CD- und Titelnummer je Ausgabe). Felder wählbar,
  Cover aus dem Cover Art Archive.
- **Fingerabdruck** wie am Desktop: Chromaprint wird auf dem Gerät berechnet
  (`tagging/Chromaprint.kt`, bitgleich mit libchromaprint getestet), AcoustID
  nennt Aufnahme, Album und Titelposition. Braucht einen eigenen, kostenlosen
  AcoustID-Schlüssel (acoustid.org/new-application). Er wird verdeckt angezeigt
  und mit einem Schlüssel aus dem Android-Keystore verschlüsselt gespeichert
  (`data/SecretStore.kt`), nicht gesichert und nicht auf ein neues Gerät übertragen.
- **Zuordnung** von Dateien zu den Titeln eines Albums nach Fingerabdruck,
  Länge, Titel-Ähnlichkeit und Titelnummer (`tagging/TrackMatcher.kt`);
  die Vorschau zeigt vor dem Übernehmen, welche Datei welcher Titel wird,
  unsichere Dateien bleiben unverändert.
- **Animierte Cover** (GIF, PNG, WebP, AVIF, JPEG XL) werden unverändert eingebettet und
  bleiben beim Speichern erhalten. M4A kann als Animation nur GIF und PNG
  enthalten; bei anderen fragt die App, ob das Standbild (JPEG) hinein soll.
- **Cover** aus der Galerie einbetten oder entfernen; **Songtext** bei
  einzelnen Dateien.
- **Tag-Werkstatt** (zweiter Reiter): findet Titel ohne Interpret, Album,
  Titelnummer, Jahr, Genre, mit Dateiname als Titel (Schreibweise egal) oder Unterstrichen.
- Rückgängig/Wiederherstellen bis zum Speichern. Gespeichert werden nur
  geänderte Felder; Android fragt einmal pro Speichern nach der
  Schreibfreigabe für die Dateien.

Die Formatstring- und Aktionslogik ist aus `src/tagtable/tagformatparser.cpp`
und `tagactions.cpp` portiert (`tagging/TagFormat.kt`, `tagging/TagActions.kt`),
Tests in `app/src/test`.

## Privatsphäre

Kein Konto, keine Telemetrie, keine Werbe- oder Analysebibliotheken.
Keine Android-Cloud-Sicherung der Einstellungen (`data_extraction_rules.xml`).
Der Abgleich der Hörpositionen schreibt nur in den selbst gewählten Ordner und
spricht mit keinem Server.
Beim Webradio erfährt das Senderverzeichnis Suchbegriffe, IP-Adresse und, wenn nicht abgeschaltet,
gestartete Sender; ein gestarteter Sender erfährt die IP-Adresse. Vor der ersten Suche oder
Wiedergabe gibt es keine Anfrage, Zugangsdaten des eigenen Servers gehen nie an einen Sender.
MusicBrainz bekommt nur die Suchbegriffe und den Programmnamen mit der
öffentlichen Projektadresse als User-Agent; ohne Kontaktangabe lehnt der
Dienst Anfragen ab. LRCLIB bekommt Titel, Interpret, Album und Länge des
Songs, sonst nichts (kein Schlüssel, kein Konto). AcoustID bekommt nur auf
Knopfdruck einen Audio-Fingerabdruck des Liedes (aus den ersten zwei Minuten
berechnet, nicht das Audio selbst), seine Länge und den selbst eingetragenen
API-Schlüssel. Beim Gerätewechsel gehen Einstellungen und Hörpositionen
mit, die Geräte-ID der Hörpositionen nicht.

## Sicherheit

- Der Wiedergabedienst ist für Systemsteuerung, Sperrbildschirm, Bluetooth und
  Auto erreichbar. Apps, denen das System nicht vertraut, dürfen nur steuern
  und den laufenden Titel sehen, aber weder Bibliothek und Warteschlange lesen
  noch Titel setzen. Menü und Cover bekommt Android Auto nur mit der Signatur von
  Google (`playback/ForeignControllers.kt`, `auto/CoverProvider.kt`).
- „Öffnen mit“ nimmt nur `content://` an, kein `http://` oder `file://`.
- Netzantworten (MusicBrainz und AcoustID 4 MiB, LRCLIB 1 MiB) und Bilder sind in der Größe begrenzt, LRCLIB nur über
  HTTPS ohne Weiterleitungen; Cover werden nur als
  echtes JPEG oder PNG übernommen, selbst gewählte auch als animiertes GIF, WebP,
  AVIF oder JPEG XL (`data/ImageData.kt`). Animationen laufen bis 10 MB und 2048 × 2048
  Pixel, größere zeigen das Standbild.
- Werte aus gespeicherten Lesezeichen werden geprüft (Geschwindigkeit 0,25–4).

## Bauen

```bash
./gradlew assembleRelease
```

```bash
./gradlew testDebugUnitTest
```

## Versionen

`versionName` in `app/build.gradle.kts`, Git-Tags `android-vX.Y.Z` (getrennt von
den Desktop-Tags `v1.2.31-tag…`). 0.x.0 für neue Funktionen, 0.x.y für
Fehlerkorrekturen, `versionCode` je Veröffentlichung +1. Die Version steht auch
im User-Agent für MusicBrainz. Die Änderungen je Version stehen in
`../FEATURE-PAPIER.md`, Abschnitt 9. Herausgegeben wird seit 0.3.0 der
Release-Build: Im Debug-Build dauert die Schlüsselableitung für einen
verschlüsselten Sync-Ordner Minuten statt etwa 5 Sekunden, und die App-Daten
wären über adb auslesbar.

R8 steht noch aus.

APK: `app/build/outputs/apk/release/app-release.apk`. Braucht JDK 17 und das
Android-SDK mit Plattform 37 (`local.properties`).

Liegt der Projektordner in einem Cloud-Ordner, lassen sich die Build-Ausgaben
mit `build.dir=/pfad/außerhalb` in `local.properties` dorthin verlegen; die APK
liegt dann unter `<build.dir>/app/outputs/apk/release/`.

Hinweis: Die Compose-BOM steht auf `2026.09.00`, weil neuere Versionen
compileSdk 37.1 verlangen, installiert ist 37.0. Material 3 ist einzeln auf
`1.5.0` angehoben (Material 3 Expressive), das kommt mit 37.0 aus.

Offene Punkte und Ideen: [FEATURE-PAPIER.md, Abschnitt 8 „Android“](../FEATURE-PAPIER.md).

## Lizenz

GPLv3 wie Quavel und Strawberry (`../COPYING`). Teile der Tag-Logik
sind aus dem Desktop-Code portiert.
