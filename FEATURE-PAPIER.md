# Quavel – Feature-Papier

Stand: 2026-12-30 · Basis: Strawberry bis Dezember 2026 · Letztes Release: 5.6.4 (Linux-AppImage, Windows-Installer und portables ZIP)

## 1. Zusammenfassung

Quavel (früher Tonwerk und Strawberrytag) ist ein inoffizieller Fork des Musikplayers Strawberry. Er ergänzt
Tag-Werkzeuge direkt in der Musikverwaltung: Tabellen-Massenbearbeitung, Konverter, Aktionen,
Online-Tag-Quellen, Export und einen Portable-Modus. Die Bearbeitung läuft über den vorhandenen
Tag-Leser (TagLib), die Änderungen werden vor dem Speichern angezeigt und sind rückgängig machbar.
Beim Umwandeln in ein anderes Format („Musik umwandeln“) bleiben die in die Tags eingebetteten
Lyrics erhalten, auch synchronisierte; Strawberry selbst übernimmt dabei nur einen Teil.

## 2. Zielgruppe und Nutzen

- **Zielgruppe:** Menschen mit lokaler Musiksammlung, die Tags in großen Mengen korrigieren
  wollen und dafür bisher ein eigenes Tag-Programm oder mehrere Einzelwerkzeuge nutzen.
- **Nutzen:** Tags bearbeiten, Dateien umbenennen, Metadaten online abgleichen und Cover
  einbetten, ohne die Musikverwaltung zu verlassen, auch unter Linux.
- **Nicht-Ziele:** Quavel ersetzt spezialisierte Tag-Programme nicht vollständig (siehe Abschnitt 5) und ist
  kein eigenständiges Tag-Programm ohne Player und Bibliothek.

## 3. Funktionen

Umsetzung: `src/tagtable/`. Aufruf: Rechtsklick in Bibliothek oder Playlist →
**Tags** → **Edit tags...**, außerdem über das Werkzeuge-Menü.

### 3.1 Tag-Tabelle
- Eine Zeile pro Datei, Zellen direkt editierbar (Doppelklick/F2), Spalten sortierbar,
  ein-/ausblendbar und verschiebbar.
- Spalten: Dateiname, Titel, Interpret, Album, Album-Interpret, Track, Disc, Jahr, Genre,
  BPM, Komponist, Ausführender, Gruppierung, Kommentar, Lyrics, Cover, Länge, Bitrate,
  Samplerate, Dateityp, Pfad.
- Feld-Panel links für alle markierten Dateien: abweichende Werte als `<keep>`, `<blank>`
  leert das Feld; Übernahme mit Enter oder **Apply to selected files**.
- Genre: Auswahl aus den Genres der Bibliothek und der geöffneten Dateien, im Feld-Panel und in der Zelle,
  mit Vorschlägen beim Tippen; neue Genres frei eingebbar.
- Anzeige des laufenden Titels, ein Klick markiert seine Datei.
- Geänderte Felder fett/rot, geänderte Zeilen mit `*`.
- **Save** (Strg+S) schreibt nur geänderte Felder; Undo/Redo (Strg+Z / Strg+Umschalt+Z)
  bis zum Speichern; Neu laden (Refresh-Kürzel).
- Cover-Vorschau und editierbares Cover.
- **Ordner öffnen** (Strg+O, auch im Werkzeuge-Menü): Audiodateien eines Ordners (wahlweise mit
  Unterordnern, höchstens 10.000) ohne Bibliothek laden, bearbeiten und speichern
  (`TagTableEditor::OpenFolder`). Nicht lesbare Dateien bleiben weg.

### 3.2 Konverter mit Vorschau
| Konverter | Kürzel | Beispiel |
|---|---|---|
| Filename → Tag | Alt+1 | `%track% - %artist% - %title%`, `%dummy%`, `/` für Ordner |
| Tag → Filename | Alt+2 | `%track2% - %artist% - %title%` (zweistellig), Umbenennen beim Speichern, Datei bleibt im Ordner |
| Tag → Tag | Alt+3 | Zielfeld + `%title% (%year%)` |

Zuletzt verwendete Formatstrings werden gemerkt. Gemeinsame Logik: `TagFormatParser`
(reine Funktionen, GTest-Tests).

Formatausdrücke (Tag → Filename, Tag → Tag, Aktion „Format-Zeichenkette“, Export-Vorlagen): Funktionen
`$if`, `$if2`, `$ifgreater`, `$not`, `$and`, `$or`, `$eql`, `$upper`, `$lower`, `$caps`,
`$caps2`, `$num`, `$left`, `$right`, `$mid`, `$len`, `$trim`, `$replace`, `$regexp`, `$add`, `$sub`.
In Funktionen: leer = falsch, Text in `'…'` wörtlich, unbekannte Platzhalter leer. Unbekannte
Funktionen und `$` ohne Funktion bleiben Text, `$$` ist ein Dollarzeichen; höchstens 32 Ebenen
verschachtelt, `$num` höchstens 64 Stellen. Keine Schleifen, Variablen oder eigene Funktionen.

### 3.3 Erweiterte Tags (Alt+T)
Im Reiter „Mehr“ von „Tags bearbeiten“ (`TagMoreTab`). Alle Textfelder über TagLib-PropertyMap (ID3v2, Vorbis Comments, MP4, APE, ASF), z. B. `ISRC`,
`BPM`, `LABEL`, `MUSICBRAINZ_*`, `REPLAYGAIN_*`, eigene Felder. Hinzufügen, ändern, löschen,
auch für mehrere Dateien (`<keep>`); Mehrfachwerte mit `\\`. Eingebettete Cover und
synchronisierte Lyrics bleiben erhalten.

### 3.4 Aktionen (Alt+6) und Schnellaktion (Alt+5)
- Typen: Ersetzen, Ersetzen mit regulärem Ausdruck (`$1`/`\1`), Groß-/Kleinschreibung
  (klein, GROSS, erster Buchstabe, Satz, Jedes Wort Groß), Format-Zeichenkette, Feld leeren,
  Leerzeichen bereinigen.
- Wirkung auf ein Feld, alle Textfelder oder den Dateinamen.
- Aktionsgruppen (als JSON in den Einstellungen) laufen nacheinander auf der Auswahl, mit
  Vorschau der Anzahl geänderter Werte; auch direkt im Menü **Aktionen**.
- Vorgaben: „feat.“ vereinheitlichen, Aufräumen, Unterstriche zu Leerzeichen.

### 3.4a Tempo schätzen (Alt+7)
Schätzt die BPM der Auswahl aus dem Ton (`TempoEstimator`: Anschläge aus dem Spektrum alle 10 ms, dann
Autokorrelation; `TempoAnalysis`: Dekodieren mit GStreamer, höchstens zehn Minuten je Datei). Dialog
`TagTempoDialog` mit Sicherheit, Halb, Doppelt, Eintippen und Mitklopfen (`TempoTapper`). Vorhandene Werte
werden nur nach Anhaken ersetzt, geschrieben wird erst beim Speichern, über die PropertyMap (`TagMultiValues::UpdateBpm`).
Keine Analyse beim Einlesen der Bibliothek, kein Netz.

### 3.5 Online-Tag-Quellen (Alt+S)
- **MusicBrainz** (ohne Anmeldung, gedrosselt auf 1 Anfrage/s) und **Discogs** (persönlicher
  Token). Suche nach Interpret + Album, auch nach Titel.
- Release-Liste (Jahr, Land, Format, Titelanzahl, Label); Zuordnung Datei ↔ Titel nach
  Länge (Standard, wenn Dateien und Titel eine Länge haben, sonst Titelnummer oder Titel),
  Titelnummer, Dateiname, manuell (hoch/runter, Drag & Drop), mit Disc-Auswahl.
- Auswahl der Felder: Titel, Interpret, Album, Album-Interpret, Track, Disc, Jahr, Genre.
- Cover: in alle Dateien einbetten und/oder als `cover.jpg` im Albumordner speichern;
  nur von Web-URLs geladen. Tags landen in der Tabelle und werden mit Save geschrieben.

### 3.6 Export (CSV/HTML, Vorlagen) und Wiedergabelisten
Markierte oder alle Dateien in aktueller Sortierung mit sichtbaren Spalten. CSV mit Semikolon,
Komma oder Tab (UTF-8 mit BOM) oder HTML-Tabelle.
- **Mit Vorlage exportieren**: Text vor `$loop()` einmal, zwischen `$loop()` und `$loopend()` je Datei,
  danach einmal; Platzhalter und Funktionen wie in den Konvertern plus `%_counter%`, `%_path%`,
  `%_directory%`, `%_filename%`, `%_total%`, `%_date%`, `%_title%`. Werte wahlweise für HTML/XML, CSV
  oder JSON maskiert, der Vorlagentext nie. Vorlagen (Name, Endung, Maskierung, Text) als JSON in den
  Einstellungen, mitgeliefert Textliste, HTML-Liste und JSON; Vorschau der ersten fünf Dateien.
- **Neue Wiedergabeliste aus den Dateien**: Strawberry-Wiedergabeliste in der Reihenfolge der Tabelle,
  benannt nach dem geöffneten Ordner; ungespeicherte Änderungen werden vorher abgefragt.
- **Wiedergabeliste als M3U-Datei speichern**: M3U8 (UTF-8) mit `#EXTINF`, Pfade relativ zur
  Wiedergabeliste (auf anderem Laufwerk absolut); Zeilenumbrüche in Tags werden zu Leerzeichen,
  Pfade mit Zeilenumbruch bleiben weg.

### 3.7 Lyrics und Cover
- Reiter „Songtexte“ (`TagLyricsPanel`) für die Auswahl: normale und synchronisierte Lyrics
  (LRC/SYLT), Suche bei Anbietern. Lyrics werden standardmäßig in die Tags gespeichert, bei Mehrfachauswahl wählbar.
- Reiter „Titelbild“ (`TagCoverTab`): aus Datei, URL oder Zwischenablage laden, online suchen, einbetten,
  als Datei im Albumordner speichern, ausblenden, zurücksetzen, löschen.
- Alles wird vorgemerkt und mit einem „Speichern“ geschrieben (`TagSaveJob`: Tags, Cover, Lyrics,
  Umbenennen je Datei) und mit „Letztes Speichern zurücknehmen“ zurückgeholt (`TagUndoJob`).
- „Musik umwandeln“ (Transcoder) übernimmt Lyrics und synchronisierte Lyrics in die umgewandelte
  Datei, auch aus einer LRC-Datei neben dem Original. Kann das Zielformat keine synchronisierten
  Lyrics speichern (MP4, ASF), landen sie in einer LRC-Datei daneben; eine vorhandene LRC-Datei
  wird dabei nie überschrieben.

### 3.8 Portable-Modus
Ordner `portable` neben dem Programm (AppImage bzw. `strawberry.exe`) → Einstellungen
(`portable/config`, unter Windows als INI), Datenbank (`portable/data`) und Cache
(`portable/cache`) liegen dort. Eigene Bibliothek, unabhängig von installierter Version und
anderen portablen Kopien, auch gleichzeitig lauffähig. Nicht beschreibbar → normaler Start mit
Benutzerprofil. Grenzen: Discogs-Token bleibt im System-Schlüsselbund; die Bibliothek speichert
absolute Pfade.

### 3.9 Import aus Strawberry oder Clementine
Nur in einer portablen Kopie: **Extras → Aus Strawberry / Clementine importieren …** übernimmt
Einstellungen, Bibliothek, Album-Cover und Smart-Playlists eines installierten Strawberry bzw.
Strawberrytag oder von Clementine, beim ersten Start einer leeren portablen Kopie wird es
angeboten. Passwörter, Tokens und Schlüsselbund-Einträge werden nie kopiert; der bisherige
Stand der portablen Kopie wird vorher gesichert. Sind Quelle und Ziel gleich oder liegt eines
im anderen, bricht der Import ab. Außerdem: alle Einstellungen exportieren (überall, ohne
Passwörter), importieren und zurücksetzen (nur portabel), Änderungen an Servern, Proxy und
Zertifikatsprüfung nur nach Bestätigung. Herkunft: Fork Akousma von Genki (GPLv3), angepasst.
Umsetzung: `src/import/`, `src/core/settingstransfer.*`; Bedienung in `STRAWBERRYTAG.md`.

### 3.10 Analyzer und Stimmungsbarometer (Moodbar)
Rechtsklick auf den Analyzer → „Colors from moodbar“ färbt alle Analyzer nach der Moodbar des
aktuellen Songs an der Abspielposition, mit weichem Übergang und Leuchten (Bloom). Die Moodbar
wird dafür auch erzeugt, wenn die Fortschrittsleiste keine Moodbar zeigt. Zeigt sie eine, ist
der gespielte Teil in voller Farbe, der Rest mit 40 % Sättigung, die Position als helle Linie.
Umsetzung: `src/analyzer/`, `src/moodbar/moodbarcontroller.*`, `src/moodbar/moodbarproxystyle.*`.

### 3.11 Miniplayer
**Werkzeuge → Miniplayer** (Strg+Umschalt+M) blendet das Hauptfenster aus und zeigt ein kleines,
rahmenloses Fenster mit eigenem Analyzer und wahlweise Cover oder Songtext, Titel, Interpret,
Album und Wiedergabeknöpfen. Im Rechtsklick-Menü: Elemente ein-/ausblenden, Analyzer neben oder
unter den anderen Anzeigen, Hintergrund deckend/halbtransparent/transparent (die Analyzer werden
mit durchsichtig), immer im Vordergrund, Deckkraft 100–40 %, automatisch beim Minimieren des
Hauptfensters anzeigen. Ein Klick auf Cover oder Songtext wechselt zwischen beiden; synchronisierte
Songtexte zeigen die aktuelle Zeile in der Mitte, einfache laufen mit der Position mit, das Feld ist
mindestens zu 78 % deckend. Der Songtext kommt aus der Kontextansicht (Signal `LyricsChanged`).
Cover bzw. Songtext, Titel, Interpret, Album und Wiedergabeknöpfe bilden einen festen Block
(`cover_layout_`), der Text ist so breit wie das Cover, bündig unter einem eckigen und mittig unter
einem runden Cover; Cover und Text teilen sich die Höhe, damit sie sich nicht überdecken. Querformat:
Block links (höchstens halbe Breite), Analyzer daneben; Hochformat oder „Analyzer unten“: Block mittig
über dem Analyzer. Ohne Cover ist der Text neben dem Analyzer nur so breit wie nötig. Verschieben per Ziehen, Größe über die Ecke,
Mausrad = Lautstärke, Doppelklick oder Strg+Umschalt+M holt das Hauptfenster zurück. Moodbar-Farben gelten für beide Analyzer.
Rechtsklick auf den Analyzer zeigt dessen Menü mit allen Analyzern, der Bildrate und „Colors from
moodbar“, das Miniplayer-Menü oben als Untermenü (vorher fing der Miniplayer den Rechtsklick ab, die
Analyzer-Auswahl war im Miniplayer nicht erreichbar). Option „Rundes Titelbild, dreht sich wie eine CD“
(`[MiniPlayer] round_cover`, Vorgabe aus): runde Scheibe mit Mittelloch, zugeschnitten wie auf
Android (`ContentScale.Crop` + Kreis): das Cover füllt die Scheibe, ein nicht quadratisches Cover wird
auf sein mittiges Quadrat beschnitten, der Kreis schneidet die Ecken ab (bis 4.6.0: ganzes Cover mit
Scheibe in der Randfarbe, `EdgeColor()`, entfernt); dreht sich während der Wiedergabe in 6 s
einmal, steht bei Pause, springt bei Stopp zurück. Umsetzung:
`src/widgets/miniplayer.*`, `src/widgets/miniplayerlyrics.*`, `src/constants/miniplayersettings.h`.

### 3.12 Hörpositionen (Hörbücher, Hörspiele, Podcasts)
Jedes Hörwerk behält seine eigene Stelle, Musik zwischendurch nimmt sie nicht weg. Erkennung am Genre
(Hörbuch, Hörspiel, Podcast, Audiobook, Spoken Word, Lesung …, Liste in `[Hoerpositionen] genres`)
oder an `.m4b`. Werk = Album (sonst Ordner), Podcast-Folge und `.m4b` je ein eigenes Werk; Stelle =
Kapitel (Titel-Schlüssel `mb:`/`mbr:`/`meta:`) + Zeit. Lesezeichen erst nach mehr als 2 min Hören;
gespeichert bei Pause, Stopp, Werkwechsel, Beenden und alle 15 s. Album von vorn gestartet → weiter
beim gemerkten Kapitel; Zurückspulen 3/10/30 s je nach Pausenlänge; zu Ende gehört → von vorn.
Ablauf nach 90 (Podcast), 180 (Hörspiel), 365 Tagen (Hörbuch), angeheftete nie; höchstens 500 offene.
Gespeichert in `hoerpositionen.json` im Datenordner (nicht in der mit Strawberry geteilten Datenbank),
nur lokal; das Format ist für einen späteren, optionalen Abgleich zwischen Geräten vorbereitet
(Uhr `<ms>-<zähler>-<geräte-id>`, letzte Änderung gewinnt, unbekannte Felder bleiben erhalten).
Die Wiedergabegeschwindigkeit eines Lesezeichens wird beim Einlesen auf 0,25–4 begrenzt (NaN und
Unendlich werden zu 1), auf beiden Seiten gleich, damit eine beschädigte Datei oder ein späterer Abgleich
die Wiedergabe nicht zum Absturz bringt. Auf Android wird die Geräte-ID beim Gerätewechsel nicht
mitgenommen, die Lesezeichen schon.

Bereich „Hörwerke“ (`src/resume/spokenworksview.*`): „Weiterhören“ mit Fortschritt, darunter alle Hörwerke.
Ein Album, das zu mehr als der Hälfte der Spielzeit gesprochen ist, gehört ganz zum Hörwerk, Lieder darin
zählen wie Kapitel (`workresolver.*`); Markierungen von Hand (Album, dann Ordner) haben Vorrang. Rückfrage
„Weiter bei …?“ mit automatischem Fortsetzen nach 5 s (`resumepromptbar.*`), bei Sprüngen bleibt die vorige
Stelle gemerkt. Geschwindigkeit 0,25–4 je Werk (`speedbutton.*`, GStreamer `scaletempo`, bei Musik nur
bei geändertem Tempo in der Pipeline, siehe 3.13). Keine Zufallswiedergabe und keine automatische Lyrics-Suche
bei Hörwerken. Einstellungsseite für Genres, Ordner, Alben und Fristen (`spokenworkssettingspage.*`).
Transkripte (`src/utilities/transcriptutils.*`): SRT/WebVTT als synchronisierte Lyrics, auch als Datei neben
dem Titel; Export als SRT, WebVTT, LRC, Text. Beide Plattformen prüfen `tests/data/transcripts.json`.
Konzept: `releases/KONZEPT-hoerpositionen.md`. Umsetzung: `src/resume/`, Einhängepunkt
`Player::SetPlayOffsetHook()`; Android: `android/…/resume/` (gleiche Schlüssel und Regeln, gleiche
Testfälle in `tests/src/resume_test.cpp` und `ResumeLogicTest.kt`).

### 3.13 A-B-Schleife, Tempo und Wiederholen
Wiederholt einen Abschnitt des laufenden Titels (F9 Anfang, F10 Ende, F11 entfernen, `ABLoop` in
`src/core/abloop.cpp`). `Player::CheckLoop()` prüft die Position beim Abspielen und springt mit
`EngineBase::Seek()`. Dabei wird `Player::Looped()` statt `Seeked()` gemeldet und der Scrobble-Punkt nicht neu
gesetzt, sonst zählte jede Wiederholung. Solange die Schleife gilt, wird der nächste Titel nicht vorgeladen oder
überblendet. Zeiten bis zum Ende der Schleife rechnet
`CheckLoop()` mit dem Tempo um.

Tempo für Musik: Stufen 0,25 · 0,5 · 0,6 · 0,7 · 0,8 · 0,9 · 1 · 1,25 · 1,5 · 2 (`ResumeManager::SpeedSteps()`),
Strg+-, Strg++, Strg+0, Knopf (`speedbutton.*`) und Menü „Wiedergabe → Tempo“. Gilt bis zum Beenden, wird nicht
gespeichert, getrennt von den Hörwerken. Bei 1× läuft Musik ohne `scaletempo`; beim ersten Wechsel lädt
`Player::ChangePlaybackRate()` den Titel an derselben Stelle neu, ohne dass er neu zählt. Bei anderem Tempo wird
der nächste Titel nicht vorgeladen, daher gibt es dann eine kurze Lücke zwischen den Titeln. Radio und fehlendes `scaletempo`: Knopf und
Menü aus, mit Grund im Hinweistext. MPRIS meldet und setzt `Rate`.

„Warteschlange wiederholen“ (`PlaylistSequence::RepeatMode::Queue`) stellt gespielte Titel beim
Verlassen wieder ans Ende der Warteschlange.

### 3.14 MIDI-Dateien und Noten

- MIDI- und Karaoke-Dateien (`.mid`, `.midi`, `.kar`) lassen sich aufnehmen und abspielen, die SoundFont ist
  unter **Einstellungen → Backend** wählbar. Titel und Länge kommen aus der Datei, geschrieben wird in sie nie.
- **Werkzeuge → Noten öffnen** startet das Zusatzprogramm [Quavel Noten](https://github.com/FrHolle/Quavel-Noten)
  (Linux). Es zeigt Noten oder Tabs zum laufenden Titel und wechselt beim nächsten mit.
  Für Android gibt es sie als eigene App, die sich mit der Quavel-App verbindet.
- Grenzen: Karaoke-Text wird nicht angezeigt, unter Windows lassen sich MIDI-Dateien voraussichtlich nicht abspielen.

### 3.15 Abgleich von Bewertungen und Zählern

Auf Wunsch über den Sync-Ordner der Hörpositionen, Format und Regeln in `docs/sync-format-v1.md` („Ratings and play
counts“). Desktop: `src/sync/titlestats.*` (Regeln) und `titlesyncmodule.*`, Android: `sync/TitleStats.kt`, `TitleStore.kt` und
`TitleSyncModule.kt`; beide prüfen die Regeln mit `tests/data/sync/title-stats.json`.

- Jedes Gerät schreibt nur, was es selbst bewertet und gezählt hat. Bewertung: die neueste gilt. Zähler: Summe aller Geräte
  plus der höchste Stand von vor dem Einschalten; Zurücksetzen beginnt auf allen Geräten neu.
- Gezählt wird das Ereignis, nicht der Unterschied in der Datenbank. Werte aus Dateien oder von einem zweiten
  Programm mit derselben Bibliothek ersetzen abgeglichene Werte nicht.
- Vor dem ersten Abgleich eine Vorschau mit Zahlen, vorher wird nichts geändert oder geschrieben.
- Android speichert Bewertungen und Zähler in `quavel-sync.db`, auch ohne Abgleich, nicht in den Dateien.

### 3.16 Abgleich von Playlists

Über denselben Ordner, Format und Regeln in `docs/sync-format-v1.md` („Playlists“). Desktop: `src/sync/syncplaylists.*`
(Regeln), `playlistsyncmodule.*` und `src/playlist/playlistsync.*` (Zugriff auf die Playlists), Android: `sync/SyncPlaylists.kt`
und `PlaylistSyncModule.kt`; beide prüfen die Regeln mit `tests/data/sync/playlists.json`.

- Desktop: Playlists mit Stern; Android: Favoriten und eigene Playlists. Jeder Eintrag zählt für sich, die neueste Änderung gilt.
- Änderungen werden durch Vergleich mit dem zuletzt gezeigten Stand gefunden. Dieser Stand wird erst gespeichert, wenn die
  Playlist selbst gespeichert ist, damit ein Absturz nicht wie Entfernen aussieht.
- Fehlende Titel bleiben in der Liste: auf Android ausgegraut, am Desktop nur als Zahl.
- Beim Löschen die Wahl „Nur hier“ (Vorgabe) oder „Auf allen Geräten“, beides lässt sich zurückholen.

### 3.17 Abgleich von Tag-Änderungen

Über denselben Ordner, in beide Richtungen, ab Werk aus. Format und Regeln: `docs/sync-tags-format-v1.md`. Desktop:
`src/sync/tagchange*.*`, `tagsyncmodule.*`, `tagsyncdialog.*`, Android: `sync/TagChange*.kt`, `TagProposals.kt`, `TagApplier.kt`,
`TagSyncModule.kt`, `ui/TagChangesScreen.kt`; beide prüfen die Regeln mit `tests/data/sync/tag-rules.json`.

- Jedes Gerät führt eine Liste der geänderten Felder mit altem und neuem Wert. Musikdateien und Cover liegen nie im Ordner.
- Je Feld sagt ein Stand, welche Änderungen welcher Geräte ein Wert enthält. Nur daran entscheidet sich, ob er auf den hiesigen folgt
  oder ein Konflikt ist, nie an der Uhrzeit.
- Änderungen werden vor dem Schreiben der Datei festgehalten, damit sie einen Absturz überstehen.
- Geschrieben wird nur nach Entscheidung: am Desktop über die Tag-Tabelle, auf Android nach der Schreibfreigabe.

## 4. Querschnittsanforderungen

### 4.1 Datensicherheit und Datenschutz
- Strawberrytag schreibt direkt in die Musikdateien; vor dem Speichern Sicherung empfohlen.
  Pro Datei wird gesperrt, nicht während des Schreibens gelesen.
- Keine Telemetrie, keine Nutzungsstatistik, keine Absturzberichte.
- MusicBrainz/Discogs werden nur auf ausdrückliche Suche abgefragt; gesendet werden nur die
  eingegebenen Suchbegriffe.
- Discogs-Token: Schlüsselbund (KWallet, GNOME, libsecret), nur per HTTPS an
  `api.discogs.com`, nicht bei Weiterleitungen, Antworten nicht im Cache. Ohne Schlüsselbund
  verschleiert in der Einstellungsdatei, mit Hinweis im Dialog.
- Keine API-Schlüssel einkompiliert (Release-Skript und AppImage-Build brechen sonst ab);
  Last.fm, ListenBrainz, AcoustID, Tidal, Spotify, Genius sind im Release daher nicht nutzbar.
- Sicherheitsprüfung der Tag-Tabelle vom 2026-12-09 (`releases/sicherheitspruefung-2026-12-09.md`),
  Befunde im Commit `bb0392b65` behoben.
- Sicherheitsprüfung der Android-App vom 2026-12-12, Befunde im Commit `acde2952a` behoben (ab 0.1.1):
  Der exportierte Wiedergabedienst gibt Apps, denen das System nicht vertraut, nur Steuerung und den
  laufenden Titel, keine Warteschlange und kein Setzen von Titeln; „Öffnen mit“ nimmt nur `content://`
  an; Antworten von MusicBrainz (4 MB) und Cover (10 MB) sind begrenzt, Cover nur als echtes JPEG/PNG;
  gewählte Bilder höchstens 10 MB und 8192 px Kantenlänge, verkleinert dekodiert.

### 4.2 Lokalisierung
Oberfläche der Tag-Tabelle auf Deutsch übersetzt (`src/translations/strawberry_de_DE.ts`), erzeugt über
`dist/scripts/strawberrytag_translations_de.py`.

### 4.3 Qualitätssicherung
GTest-Tests: `tagformatparser_test`, `tagtableeditor_test`, `tagsourcesearch_test`,
`tagactions_test`, `tagreader_test`, `tagreaderfilelocks_test`. Live-Netztests sind bewusst
nicht Teil des Standardlaufs.

### 4.4 Plattformen und Verteilung
- Linux x86_64: AppImage (benötigt glibc 2.39 oder neuer), SHA256-Prüfsumme.
  GStreamer-Plugins kommen vom System.
- Windows x86_64: Installer und portables ZIP, per MXE-Cross-Build im Workflow
  `strawberrytag-windows.yaml` gebaut und an das GitHub-Release gehängt (erstmals für
  tag4.1.0). Eigener Installationsordner und Deinstallations-Eintrag „Strawberrytag“.
  Nicht signiert. Ab tag4.1.1 mit AVIF und JPEG XL (libavif 1.3.0 mit eigenem libaom und
  libjxl 0.11.1 werden im Workflow für MXE gebaut), ohne die Update-Prüfung von Strawberry
  (bot Strawberry als „Update“ an), Installer auf Deutsch und Englisch; fehlen die
  Cover-Bibliotheken nach dem Kopieren, erklärt der Installer die Schritte und bietet
  „Wiederholen“ an (Dialog lokal mit NSIS 3.13 gebaut und unter Windows 11 geprüft);
  unter Wine legt die portable Kopie alles in `portable` ab, ohne Registry oder AppData.
  Seit dem Merge von `improvements`: Build-Job nur mit Leserechten, Actions und MXE-Image
  fest gepinnt; Test-Build von `master` (inkl. URL-Prüfung) unter Windows erfolgreich.
- Build: `dist/scripts/strawberrytag_build_release.sh`; Strawberry-Build mit Qt 6, C++20.

### 4.5 Lizenz und Hinweise
GPLv3 wie Strawberry, ohne Gewährleistung. Inoffizieller Fork ohne Verbindung zu Strawberry.
MusicBrainz-Daten überwiegend CC0, Discogs
unterliegt den API-Nutzungsbedingungen; Cover gehören den Rechteinhabern, nur für die eigene
Sammlung. KDSingleApplication (MIT) liegt bei.

## 5. Bekannte Grenzen / bewusst nicht enthalten

- Keine volle Skriptsprache: Formatausdrücke mit Funktionen (3.2), aber ohne Schleifen,
  Variablen oder eigene Funktionen; die Aktionen haben feste Typen (3.4).
- Die Ordneransicht ist kein Ordnerbaum: Ein Ordner wird gewählt und als Ganzes geöffnet.
- Tag → Filename benennt nur im selben Ordner um; Verschieben bleibt Sache von „Organisieren“.
- Fingerabdruck-Suche (AcoustID) im Release nur mit einem eigenen API-Key nutzbar (Einstellungen → AcoustID).
- Windows-Build nicht signiert (SmartScreen-Warnung). tag4.1.0 bietet beim Start Strawberry als Update an („Diese Version überspringen“).
- Portable: eigene Bibliothek, keine Übernahme der installierten Bibliothek.
- Ohne Schlüsselbund speichert der Dialog den Discogs-Token verschleiert (Base64) in der
  Einstellungsdatei, ohne vorher nachzufragen; er zeigt es nur an.
- Der Abgleich zwischen Geräten umfasst die Hörpositionen samt Geschwindigkeit (seit tag4.7.0), Bewertungen und
  Zähler, nicht die Markierungen „Album behandeln als“ und die Ordner.
- Die Geschwindigkeit braucht das GStreamer-Element `scaletempo`; fehlt es, sind Knopf und Menü ausgegraut.
- Cover-Formate AVIF und JPEG XL werden nur mitgebaut, wenn `libavif` bzw. `libjxl` beim
  Kompilieren gefunden werden: im Linux-AppImage enthalten, im Windows-Build ab tag4.1.1.

## 6. Abgrenzung zu Strawberry

| Thema | Strawberry | Strawberrytag |
|---|---|---|
| Tag-Tabelle, Massenbearbeitung | nein | ja |
| Filename ↔ Tag, Tag → Tag | nein | ja |
| Aktionen / Skripte | nein | feste Aktionstypen, Formatausdrücke mit Funktionen |
| Album-Suche MusicBrainz/Discogs | nur Fingerabdruck | Text- und Titelsuche |
| Export CSV/HTML | nein | ja (mit Vorlagen) |
| Ordner ohne Bibliothek | – | ja |
| Playlist aus Tag-Auswahl | nein | ja (Strawberry-Liste, M3U8) |
| Player und Bibliothek | ja | ja |
| Portable-Modus | nein | ja |
| Import aus Strawberry/Clementine | nein | ja (in portable Kopie) |
| Lyrics beim Umwandeln erhalten | teilweise, keine synchronisierten | ja, auch synchronisierte |

## 7. Umsetzungsstand und Historie

Ursprünglich geplant in sechs PRs (`releases/KONZEPT.md`): Format-Parser, Tabelle, Feld-Panel,
Konverter, MusicBrainz, Discogs/Cover. Darüber hinaus umgesetzt: erweiterte Tags, Aktionen,
Export, Titelsuche, Keyring, Portable-Modus, Import aus Strawberry/Clementine, Sicherheitsbehebungen, Moodbar-Farben im Analyzer, Miniplayer, Hörpositionen. Releases: tag1, tag2, tag3,
tag4.1, tag4.1.0, tag4.1.1 (nur Windows), tag4.2, tag4.2.0, tag4.3.0, tag4.4.0, tag4.4.1, tag4.4.2, tag4.5.0, tag4.5.1, tag4.6.0, tag4.6.1, tag4.7.0, tag4.7.1, tag4.8.0, tag4.9.0, 4.10.0, 4.11.0, 4.11.1, 5.0.0 und 5.0.1 (Release-Notizen in `releases/` liegen für tag1, tag3,
tag4.1, tag4.1.0, tag4.2, tag4.2.0, tag4.3.0, tag4.4.0, tag4.4.1, tag4.4.2, tag4.5.0, tag4.5.1, tag4.6.0, tag4.6.1, tag4.7.0, tag4.7.1, tag4.8.0, tag4.9.0 und alle späteren vor, für tag2 nur das AppImage, für tag4.1.1 nur auf GitHub).

Upstream-Status (laut `releases/PR-TEXTE.md`): PR 1–9 liegen als Branches `pr/01-…` bis
`pr/09-…` auf `origin`. Für den Cover-Formate-PR A gibt es keinen eigenen Branch
`pr/cover-image-formats` mehr, sein Commit steckt nur in `pr/09-tagtable-cover-formats`. PR 1 ist bei Strawberry eingereicht und offen
(strawberrymusicplayer/strawberry#2778, Branch auf `github-fork`), die übrigen noch nicht.
Der Inhalt von PR A und PR 9 (Cover-Formate) ist in `master` und seit tag1 im Release. Nicht für Upstream: deutsche
Übersetzung (`src/translations/strawberry_de_DE.ts`), `STRAWBERRYTAG.md`, `dist/scripts/strawberrytag_*`.

## 8. Offene Punkte

### Desktop

- Intelligente Playlists abgleichen: Der Desktop könnte ihr Ergebnis als feste, auf dem Handy schreibgeschützte Liste weitergeben.
- Richtige Sortierung auch bei anderen Schriften wie Kyrillisch (Russisch): Russische Lieder, Alben
  und Interpreten stehen heute am Ende der Liste und fangen dort ohne Hinweis noch einmal bei „А“ an.
  Sie sollen in eine gemeinsame Liste einsortiert werden, zum Beispiel nach Umschrift, also „Кино“ unter K.
- Filter nach Land in der Bibliothek, etwa um nur russische oder deutsche Musik zu zeigen. Offen ist,
  woher das Land kommt (Tag, MusicBrainz-Land des Interpreten oder der Veröffentlichung, Schrift des Titels).
- Windows-Release auf einem Windows-Rechner testen (Installer und portables ZIP).
- Falls der Last.fm-Import zurückkommt: dessen Abgleich auch bei Umlauten ohne Groß-/Kleinschreibung (heute nur ASCII).
- Entscheiden, welche Teile als einzelne Upstream-PRs eingereicht werden (`releases/PR-TEXTE.md`).
- Windows-Installer signieren über SignPath Foundation (im Workflow vorbereitet, siehe `dist/windows/SIGNING.md`).
- Eine frei geformte Miniplayer-Oberfläche („Tropfen“) und ein vertikaler Analyzer („Spiegelsäule“)
  wurden gebaut, getestet und wieder verworfen. Vollständige Umsetzung als Patch, Erkenntnisse und
  Screenshots für einen späteren Neuanfang: `releases/idee-freie-miniplayer-form/` und Branch
  `idee/tropfen` auf `origin` (nicht zum Mergen gedacht).
- Idee, nicht eingeplant: eine minimierte Anzeige in der Taskleiste, als weitere Stufe neben dem
  Miniplayer (Abschnitt 3.11), etwa mit Titel, Wiedergabeknöpfen oder Mini-Analyzer.
- Eigene Server mit Subsonic-Schnittstelle über die vorhandene Subsonic-Anbindung (`src/subsonic/`): Der geprüfte Server
  setzt alle genutzten Endpunkte um (`getAlbumList2` mit `alphabeticalByName`, `getAlbum`, `getCoverArt`, `stream`,
  `scrobble`) und nimmt die Token-Anmeldung an. Anmelden mit dem eigenen „Subsonic API password“ aus den
  Einstellungen des Servers, nicht mit dem Kontopasswort. Das Passwort liegt im Schlüsselbund (Credentials-Manager).
  Mit einem echten Konto noch nicht durchgespielt.
- Der Test-Knopf fragt `getMusicFolders` statt `ping` ab: Manche Server beantworten `ping` ohne Benutzernamen mit „ok“.
- Cover-Adressen des Servers enthalten Token und Salt (bei „Hex“ das Passwort); sie werden nicht mehr in der
  Bibliothek gespeichert. Ohne „Cover herunterladen“ fehlt das Server-Cover dann, die übrigen Cover-Quellen greifen.
  Alte Einträge verschwinden beim nächsten Neuladen der Subsonic-Bibliothek.
- Die Subsonic-Seite warnt bei „Hex“ (Passwort steht praktisch im Klartext in jeder Anfrage, nur für Server ohne
  Token-Anmeldung) und wenn kein Schlüsselbund das Passwort speichert.
- Abgleich mit dem eigenen Server (`src/serversync/`, Android `server/sync/`): Hörpositionen, Bewertungen, Favoriten,
  Playlists und Warteschlange, je Inhalt ein Schalter, ab Werk aus. Die Entscheidungen stehen ohne Netz und Dateien in
  `serversyncplan.cpp` und sind in beiden Programmen gleich, der Zustand liegt je Server und Benutzer in einer eigenen
  Datei. Positionen: Die Hörzeit steht bei Subsonic im Kommentar des Lesezeichens, bei Jellyfin in `LastPlayedDate`.
  Jellyfin-Zähler werden nie geschrieben. Gegen nachgestellte Antworten geprüft, mit echten Servern noch nicht.

### Android (`android/`)

- Auf einem Pixel 7 Pro (Android 17) getestet: Bibliothek, Player, Tag-Editor, Dateiname → Tag, Aktionen,
  Speichern (MP3, FLAC), Umbenennen, Cover einbetten, synchronisierter Songtext (LRC in `USLT`),
  Warteschlange (springen, verschieben, entfernen), Sleep-Timer, MusicBrainz (Suche, Titelliste,
  Übernahme mit Cover), das Widget in allen drei Varianten und die Hörpositionen (Stelle bleibt nach
  Musik dazwischen erhalten).
- Songtext von LRCLIB (`android/…/lyrics/`): Suche auf Knopfdruck im Songtext-Panel des Players
  (danach auf Rückfrage auch für die nächsten Titel, solange das Panel offen ist), erst
  `/api/get` mit Länge, dann `/api/search`, bester Treffer ±5 s mit synchronisierten zuerst; Anzeige mit
  hervorgehobener Zeile; „In Tags speichern“ nur auf Wunsch, vorhandener Text nur nach Rückfrage. Ungetestet
  auf einem Gerät (nur Unit-Tests und Build).
- Android Auto (`android/…/auto/`): Medienbibliothek über `MediaLibraryService` mit den Reitern „Start“,
  „Musik“ und „Hörwerke“, Cover über einen eigenen `ContentProvider`. Mit 0.11.1 in der Desktop Head Unit geprüft: Menü,
  Cover, Titelstart aus Album, Genre und Ordner, Hörbuch fortsetzen, Zufall, Kaltstart, App wegwischen, Navigation im Vollbild
  und mit Player daneben. Offen: Test in einem Auto, mit Anruf und Navigationsansage, ohne Berechtigung; Zusatzknöpfe, Suche
  und Sprachbefehle, Reiter „Server“.
- Analyzer im Cover (`android/…/analyzer/`, `ui/AnalyzerOverlay.kt`, `ui/AnalyzerDrawing.kt`): Balken als Vorgabe, dazu die
  Arten vom Desktop, Unterschiede in `android/README.md`. Im Emulator geprüft: alle Arten, rundes Cover, Querformat, Pause,
  Songtext, „Animationen entfernen“. Auf einem Gerät offen: Gleichlauf mit dem Ton (Lautsprecher, Bluetooth, 0,25× bis 2×),
  flüssiger Lauf, Akkuverbrauch.
- Wiedergabelisten, Equalizer.
- Erweiterte Tags (beliebige Felder), Export CSV/HTML, Discogs.
- R8 im Release-Bau (jaudiotagger braucht dafür Keep-Regeln).
- Abgleich der Hörpositionen (`android/…/sync/`) auf dem Pixel getestet: verschlüsselten Ordner einrichten,
  mit einer unabhängigen age-Umsetzung (Python) entschlüsselt, Eintrag eines zweiten Geräts übernommen,
  Wiedergabe steigt an dessen Stelle ein. Erkennung per Fingerabdruck (AcoustID): nur Unit-Tests.
- Hörwerke (Reiter, „Weiterhören“, Rückfrage, Geschwindigkeit, Einstellungen) und Transkripte (Öffnen und
  Speichern über die Dateiauswahl des Systems, `SYLT`, Antippen springt): nur Unit-Tests und Build, noch nicht
  auf einem Gerät geprüft.
- Eigener Server (`android/…/server/`): Subsonic-API, damit verschiedene eigene Server gehen. Aus, bis man es
  über das Server-Symbol in der Bibliothek einrichtet; dann gibt es den Bereich „Server“ (Alben, Suche über `search3`,
  Album öffnen und abspielen). Sicherheit: nur HTTPS (auch per `network_security_config.xml` für die ganze App, nur
  System-Zertifikate), keine Weiterleitungen bei API-Abfragen, Token-Anmeldung mit neuem Salt je Anfrage. Adresse,
  Benutzer und Passwort nur im `SecretStore` (Android-Keystore), nicht gesichert, nicht übertragen; das gespeicherte
  Passwort wird nie angezeigt, gilt nur für denselben Server und Benutzer, Bildschirmfotos auf der Seite gesperrt,
  Autofill für Passwortmanager. Warteschlange, Widget und Medien-Sitzung kennen nur `strawberrytag-server://`-Adressen
  ohne Anmeldung; die Stream-Adresse entsteht erst im Player (`ResolvingDataSource`), gemeldete Adressen ohne Anfrage.
  Cover nur im Speicher. Titel vom Server lassen sich nicht taggen.
  Einstellungsseite (Zahnrad in der Bibliothek): Server, Streaming-Qualität getrennt für WLAN und mobile Daten
  (`maxBitRate`, getaktete Netze zählen als mobil, dafür `ACCESS_NETWORK_STATE`), Scrobbeln (aus; ab 30 s, nach der Hälfte
  oder 4 Minuten, fehlgeschlagene Meldungen nur im Speicher nachgereicht), Hörpositionen. Hörwerke vom Server bekommen
  dieselben Schlüssel wie lokale Dateien und kommen immer im Original, weil umgewandelte Ströme sich oft nicht durchsuchen
  lassen. Favoriten (Herz im Player, `star`/`getStarred2`) und Playlists (anzeigen, abspielen, Titel hinzufügen, neue
  anlegen). Kleines Wolken-Symbol bei Titeln vom Server in Listen, Player und Widgets, der Player nennt die Art des
  Servers. Gegen den Quellcode eines Servers und eine öffentliche
  Instanz geprüft (ohne Konto); auf dem Pixel installiert, Anmeldung mit eigenem Konto noch nicht durchgespielt.

### Konzepte für 5.0.0 (Punkte 2 und 3, noch kein Code)

Stand: 17.12.2026. Gilt für Desktop (`strawberry/`) und, wo angegeben, Android (`android/`). Kein Build,
keine neue Berechtigung, keine Cloud. Nur die Konzeptebene; Umsetzung erst nach Freigabe.

**Punkt 2: Die größte Lücke zu Tag-Programmen schließen** – umgesetzt in `master` (noch nicht veröffentlicht),
Beschreibung in 3.1, 3.2 und 3.6.

- *Formatausdrücke:* Die Konvertierung kennt schon Platzhalter (`%track3%`, `%track4%`), Felder gibt es
  in der Tag-Tabelle. Neu wäre eine kleine Auswertung für Ausdrücke wie `%artist% - %title%` mit
  `$if(%discnumber%,…)`, bewusst ohne Skriptsprache (Grenze siehe Abschnitt 5). Erster Schritt: nur
  `%feld%` und `$if(feld,…)`; alles andere bleibt Fehler mit Hinweis. Verwendung zuerst im
  Konverter, später in Aktionen.
- *Ordneransicht ohne Bibliothek:* Ein Ordner wird direkt geöffnet, die Dateien erscheinen in der
  Tag-Tabelle, Tags lassen sich bearbeiten. Keine Indizierung, kein Verschieben. Der Ordnerbaum
  bleibt auf den gewählten Ordner begrenzt.
- *Playlist aus der Tag-Tabelle:* Die markierten oder gefilterten Zeilen werden als Wiedergabeliste
  gespeichert (M3U8, relative Pfade). Keine Änderung an Dateien.
- *Export mit eigenen Vorlagen:* Der Export (3.6) bekommt Vorlagen mit denselben Platzhaltern wie
  der Konverter. Standardvorlagen bleiben erhalten. Android bekommt den Export später.

**Punkt 3: Server und Auto**

- *Subsonic (Android):* Umgesetzt über die Subsonic-Schnittstelle (siehe Abschnitt 8, Android).
  Dazu Anmeldung ohne Token, Android Auto und der Abgleich mit dem Server.
  Offen: Test mit eigenem Konto, Interpreten-Ansicht, Offline-Kopie.
- *Desktop-Prüfung:* Gegen den Quellcode eines Servers und eine öffentliche Instanz geprüft (siehe Abschnitt 8); der Test
  mit einem echten Konto steht noch aus.
- *Android Auto:* Medienbibliothek begonnen, Stand in Abschnitt 8, Android. Einen Analyzer gibt es im Auto
  nicht: Die Anzeige zeichnet Android Auto selbst, und die Richtlinien verbieten Medien-Apps Animationen.

## 9. Releases

### Quavel 5.7.0

Deadlock beim Aufbau des nächsten Titels in `playbin3` behoben (`gstenginepipeline.cpp`): Der Streaming-Thread nimmt die
Zustandssperre des neuen `parsebin` schon beim Hinzufügen, bevor ein Zustandswechsel auf einem anderen Thread es starten kann.
Test: `GstEnginePipelineTest.SourceParsebinIsOnlyStartedByStreamingThread`.

Der Sync-Ordner (`src/sync/`) gleicht auf Wunsch auch Bewertungen, Zähler, Playlists mit Stern und Tag-Änderungen ab, jeweils
einzeln zuschaltbar und mit Vorschau. Formate: `docs/sync-format-v1.md` und `docs/sync-tags-format-v1.md`. Tag-Änderungen anderer
Geräte gehen erst nach einer Entscheidung in die Tag-Tabelle und erst mit dem Speichern in die Dateien.

Abgleich mit dem eigenen Server (`src/serversync/`): Hörpositionen, Bewertungen und Playlists, mit Subsonic-Schnittstelle auch
Favoriten und Warteschlange, jeweils einzeln zuschaltbar und mit Vorschau. Test: `serversync_test`.

### Android (unveröffentlicht)

Laufband für lange Titel in allen Widgets (`android/…/widget/Marquee.kt`, `res/anim/widget_marquee_*.xml`). Das Marquee von
`TextView` braucht Fokus oder Auswahl und läuft in Widgets deshalb nicht verlässlich. Stattdessen verschiebt eine Animation
zwei Kopien des Titels, `layoutAnimation` startet sie beim ersten Zeichnen. Jeder Titel läuft nur einmal durch und steht dann am
Anfang: Solange das Band läuft, zeichnet der Launcher ständig neu, das kostet Akku. Fünf feste Dauern halten das Tempo bei rund 30 dp je
Sekunde oder darunter. Auch Teil-Updates führt der Launcher vollständig aus. Damit das Band dabei weiterläuft, steht es fest im Layout (je Länge ein
`ViewStub`); mit `addStableView` legen manche Launcher es bei jedem Update neu an. Für einen neuen Titel wechselt das Widget
zum gleichen Layout unter zweitem Namen, der Launcher baut es dann neu auf und das Band beginnt am Anfang.

Widgets mit Analyzer Boom in drei Varianten (`android/…/widget/WidgetAnalyzer.kt`, `res/layout/widget_boom_*.xml`). Der Dienst
zeichnet mit `drawAnalyzer` in ein Bitmap und schickt es als Teil-Update. Knöpfe und Ränder sind knapper als im Widget ohne
Analyzer, damit er in 4×2 Platz hat. Bei Pause, ausgeschaltetem oder gesperrtem Bildschirm und sichtbarer App ruht er; verdeckte Widgets
sind nicht erkennbar, auch der Launcher meldet sie der App nicht.

Widgets nur mit Analyzer in drei Varianten (`res/layout/widget_analyzer_*.xml`) in der Art aus den Einstellungen, bei „Aus“ mit
Hinweis. Widget für einen ganzen Bildschirm (`res/layout/widget_full.xml`): ohne feste
Zellenzahl und größer als jede Seite, der Launcher begrenzt es auf sein Raster (ab Android 12). Nur wenn es platziert ist, lädt der Dienst das Cover in 640 statt 192 Pixeln.

Player über dem Sperrbildschirm (`android/…/MainActivity.kt`, `ui/LockedPlayer.kt`): `setShowWhenLocked` gilt nur, solange der große
Player offen ist und der Schalter an ist. Gesperrt zeigt die Activity eine eigene, kleine Ansicht statt der App. „Zurück“ und Wischen
nach unten legen die App in den Hintergrund; nimmt die Activity nur `setShowWhenLocked` zurück, bleibt sie noch rund fünf Sekunden
stehen. Auf dem dauerhaft eingeschalteten Display (Always-on) erscheint der Player nicht.

Bilddateien im Albumordner (`android/…/data/AlbumFolder.kt`): Die Berechtigung für Musik umfasst keine Bilder, das System liefert
nur ein Standbild aus JPEG oder PNG. Nach einmaliger Freigabe des Musikordners (Ordnerauswahl des Systems, nur lesend) gelten die
Regeln der Bibliothek am Desktop: sieben Dateiendungen, „front“ vor „cover“ vor dem größten Bild, eingebettete Cover zuerst. Ob
ein Cover eingebettet ist, wird nur geprüft, wenn das System ein anderes Bild aus dem Ordner zeigen könnte.

Bewertungen, Zähler, Playlists und Tag-Änderungen im Sync-Ordner (`android/…/sync/`) nach denselben Formaten wie am Desktop.
Bewertungen und Zähler liegen in der App, nicht in den Musikdateien.

Webradio (`android/…/radio/`, `playback/RadioPlayback.kt`, `ui/RadioScreen.kt`, `auto/AutoRadio.kt`): Suche im Verzeichnis
Radio Browser, Favoriten und eigene Sender, Im- und Export als M3U, Sender des eigenen Servers über
`getInternetRadioStations`. Nur `https`, HLS über `media3-exoplayer-hls`. Warteschlange, Widget und Medien-Sitzung kennen nur
die Kennung eines Senders, nie seine Adresse. Ein Ende des Datenstroms gilt als Abriss und führt zu einer neuen Verbindung, nach
einer Pause beginnt die Wiedergabe live. Der Sendername steht im Feld `station`; den Titel ersetzt ICY oder ID3, sobald der
Sender ihn mitschickt. Im Emulator geprüft: MP3, AAC und HLS, laufender Titel, Pause, Netzausfall, Sender ohne verschlüsselte
Verbindung, Neustart der App, Im- und Export. Android Auto und Widgets mit Sendern: nur Unit-Tests und Build.

### Android 1.0.0 (31.12.2026)

Einstellungen exportieren und importieren (`android/…/data/SettingsTransfer.kt`): JSON-Datei mit einer festen Liste erlaubter
Schlüssel, jeder Wert wird geprüft. Zugangsdaten, AcoustID-Schlüssel, Sync-Ordner, Geräte-ID und Hörpositionen sind nicht dabei.
Das Format ist nicht das vom Desktop. Dazu Hinweise zum eigenen Server und zu Cloud-Diensten beim Abgleich: Ein Dienst erscheint
in der Ordnerauswahl nur, wenn seine App die Auswahl ganzer Ordner unterstützt.

Helles Farbschema (`android/…/ui/theme/Theme.kt`), wählbar sind hell, dunkel und wie das System (Vorgabe). Auch hell kommen die
Farben aus dem Cover, abgedunkelt auf einen Kontrast von mindestens 4,5:1.

Einstellungen neu geordnet (`android/…/ui/SettingsScreen.kt`): Übersicht mit dem jeweiligen Stand, dahinter je eine Seite für
Darstellung, Wiedergabe, Server, Sicherung und Berechtigungen, ganz unten das Changelog der App (`res/raw*/changelog.txt`). „Farben aus dem Cover“ und das runde Cover sind dort Schalter.

Lautstärkeangleich mit ReplayGain (`android/…/playback/ReplayGain.kt`): Titel oder Album, Vorverstärkung −6 bis +6 dB. Die Werte
kommen aus den Metadaten, die der Player beim Öffnen liest (ID3 `TXXX`, Vorbis Comments, MP4, bei Opus `R128_*`), und wirken als
Teil der Tonausgabe genau ab der Titelgrenze. Der Spitzenwert begrenzt die Verstärkung, ohne ihn wird nicht verstärkt. Die App
misst nicht selbst.

Playlists auf dem Gerät (`android/…/data/Playlists.kt`, `PlaylistStore.kt`, `ui/PlaylistScreens.kt`) mit den Favoriten als fester
erster Liste, gespeichert in `playlists.json`. Ein Eintrag merkt sich ID, Pfad, Titel, Interpret und Länge. Gesucht wird erst nach
dem Pfad, dann nach ID und Länge, dann nach Titel, Interpret und Länge; bei jedem Einlesen wird der gefundene Stand übernommen.
M3U (`data/M3u.kt`): Export in UTF-8, im gemeinsamen Speicher mit Pfaden relativ zur Datei. Der Import vergleicht die Pfade vom
Ende her und nutzt Länge und Titel, wenn der Dateiname nicht eindeutig ist. Verschieben wie in der Warteschlange (`ui/Reorder.kt`).

Android Auto: Suche und Sprachbefehle (`auto/AutoSearch.kt`), genaue Namen zuerst, bei gleichem Rang Hörwerk vor Playlist,
Album, Interpret, Titel und Genre. Interpreten und Genres laufen zufällig, ein Titel spielt sein Album weiter. Ohne Namen geht es
mit der Warteschlange weiter, ist sie leer, mit aller Musik zufällig. Zusätzliche Knöpfe (`auto/AutoButtons.kt`) gelten für alle
Gegenstellen und stehen deshalb auch in der Benachrichtigung. Der Sleep-Timer hält auf Wunsch am Ende des Titels an; er teilt sich
den Schalter des Players mit der A-B-Schleife (`playback/AbLoopPlayer.kt`).

Der Release-Bau lässt nicht benutzten Code weg (R8, `android/app/proguard-rules.pro`), ohne Namen zu ändern. Tag-Bibliothek,
MIDI-Klänge und Bilddecoder bleiben vollständig, weil sie Klassen über ihren Namen suchen. Unit-Tests und Release-Bau der App
laufen in der CI.

Fehler der Wiedergabe (`playback/PlaybackProblems.kt`): Defekte oder fehlende Dateien werden gemeldet und übersprungen, nach drei
in Folge hält die Wiedergabe an. Bei fehlender Verbindung zum Server wird das Laden bis zu 15-mal wiederholt, danach hält sie an der
Stelle an. Für Titel vom Server bleibt auch das WLAN wach.

### Android 0.11.3 (31.12.2026)

App-Kennung `quavel.android` statt `strawberrytag.android` (`applicationId`). Für Android ist das eine neue App, Einstellungen und
Berechtigungen der alten gehen nicht über. Die Pakete im Code (`namespace`) heißen weiter `strawberrytag.android`.

### Android 0.11.2 (31.12.2026)

Reihenfolge in Ordnern: CD- und Titelnummer, wenn der Ordner genau ein Album mit eindeutigen Nummern enthält, sonst Dateiname
(`sortedInFolder` in `Library.kt`). Die geöffnete Ordnerseite übernimmt sie, vorher war sie nach Titel sortiert (`groupSongs`
in `Pages.kt`).

### Android 0.11.1

Tag `android-v0.11.1`. Die Antwort auf die Menüwurzel (`AutoCallback.onGetLibraryRoot`) steht sofort fest: Media3 blockiert bei
Verbindungen über den `MediaBrowser` den Hauptthread, bis sie da ist. Die Suche ist für andere Apps nicht mehr als Befehl freigegeben,
solange es sie nicht gibt (`ForeignControllers.kt`).

### Android 0.11.0

Tag `android-v0.11.0`. Oberfläche mit Material 3 Expressive (`android/…/ui/Expressive.kt`), Restzeit des Sleep-Timers in der
Leiste des Players. Der Timer läuft im Wiedergabedienst (`android/…/playback/SleepTimer.kt`) und gilt auch bei geschlossener App.

### Android 0.10.0

Tag `android-v0.10.0`. Medienbibliothek für Android Auto (`android/…/auto/`) und Analyzer im Cover (`android/…/analyzer/`),
Stand und offene Punkte in Abschnitt 8.

### Quavel 5.6.4

Release-Notes: `releases/release-notes-5.6.4.md`. Changelog im Programm (`src/dialogs/changelogdialog.cpp`). Lassen sich
beschädigte WAV- und AIFF-Dateien nicht speichern, wird ein Fehler gemeldet (`TaggerTagLib::SaveFile`).

### Quavel 5.6.3

Release-Notes: `releases/release-notes-5.6.3.md`. WAV-Dateien nur mit INFO-Tags werden mit ihren Tags angezeigt.
Vervollständigen und Albumsuche fragen MusicBrainz bei Auslastung mehrmals, auch wenn schon eine Antwort im
Zwischenspeicher liegt. Discogs-Veröffentlichungen mit gruppierten Titeln vollständig, langer laufender Titel als Laufband.

### Android 0.9.1

Tag `android-v0.9.1`. Verschlüsselte Sync-Ordner wie in Quavel 5.6.2.

### Quavel 5.6.2

Release-Notes: `releases/release-notes-5.6.2.md`. Dateien in verschlüsselten Sync-Ordnern tragen einen Nachweis, dass sie
mit dem Schlüssel des Ordners geschrieben wurden (`src/sync/syncage.cpp`, `docs/sync-format-v1.md`), alle Geräte brauchen
dafür die neue Version. Beschädigte WMA-Dateien werden schnell übersprungen, einheitliche deutsche Begriffe.

### Quavel 5.6.1

Release-Notes: `releases/release-notes-5.6.1.md`. Fehlerbehebungen in der Tag-Tabelle: Mausrad und Pfeiltasten ändern
keine Felder mehr, kürzere Werte lassen sich eingeben, die Genre-Zelle ist auch in einer schmalen Spalte lesbar,
Zahlen wie „03“ gelten nicht mehr als Änderung. Einheitliche deutsche Begriffe.

### Quavel 5.6.0

Release-Notes: `releases/release-notes-5.6.0.md`. *Tags bearbeiten* steht im Rechtsklick-Menü unter *Tags*, das automatische
Vervollständigen (`TagTableEditor::IdentifySongs`) läuft nur noch in der Tag-Tabelle. Genre-Auswahl aus der Bibliothek
(`CollectionBackend::GetAllGenres`) und Anzeige des laufenden Titels.

### Quavel 5.5.1

Release-Notes: `releases/release-notes-5.5.1.md`. Das Spektrogramm bleibt scharf, wenn sich seine Höhe ändert, und hält
an, wenn kurz keine neuen Tondaten kommen (`src/analyzer/sonogramanalyzer.cpp`).

### Android 0.9.0

MIDI- und Karaoke-Dateien abspielen, siehe `android/README.md`.

### Quavel 5.5.0

Release-Notes: `releases/release-notes-5.5.0.md`. MIDI- und Karaoke-Dateien (`src/tagger/taggermidi.cpp`,
`src/engine/gstmidi.cpp`), „Noten öffnen“ startet das Zusatzprogramm Quavel Noten
(`src/utilities/sheetmusicutils.cpp`). Das Spektrogramm läuft bei Größenänderungen weiter, und die
Wiedergabe bleibt nach einem Sprung kurz vor das Titelende nicht mehr stehen. Siehe 3.14.

### Quavel 5.4.1

Release-Notes: `releases/release-notes-5.4.1.md`. Das Spektrogramm zeigt bei jeder Höhe das ganze Spektrum mit
gleichmäßigem Farbverlauf (`src/analyzer/sonogramanalyzer.cpp`), Erklärung mit Skala in
`docs/spektrogramm-und-moodbar.md`. Große animierte Cover und Tidal-Streams werden robuster behandelt.

### Quavel 5.4.0

Release-Notes: `releases/release-notes-5.4.0.md`. A-B-Schleife (F9, F10, F11) und „Warteschlange wiederholen“, siehe 3.13.
Tempo für Musik (Strg+-, Strg++, Strg+0), siehe 3.13.
Der Import der Einstellungen anderer Player ist robuster.

### Quavel 5.3.1

Release-Notes: `releases/release-notes-5.3.1.md`. Strg+Umschalt+M schließt den Miniplayer auch wieder. Die Suche in den
Einstellungen kennt weitere geläufige Wörter je Seite (`SettingsDialog::SearchKeywords()`) und wählt eine Seite mit
passendem Namen zuerst aus.

### Quavel 5.3.0

Release-Notes: `releases/release-notes-5.3.0.md`. Titel eines CUE-Sheets lassen sich bearbeiten
(`src/tagtable/cuesheet.cpp`, `src/tagtable/cuesheetdialog.cpp`). Tags von WMA-Dateien lassen sich zurücknehmen, dafür
werden die Attribute der Datei selbst gemerkt (`TaggerTagLib::ReadRawTags()`). Das Programm beendet sich auch, wenn
gerade ein Titel gestartet wurde.

### Quavel 5.2.0

Release-Notes: `releases/release-notes-5.2.0.md`. „Tags bearbeiten“ hat die Reiter Tags, Cover, Lyrics und Mehr statt
eigener Fenster, mit einem gemeinsamen Speichern (`src/tagtable/tagfilejob.cpp`). Das Zurücknehmen umfasst auch Cover,
Cover-Dateien und Songtexte. Titeldetails gibt es nur noch für Streams. Knopf „Tags bearbeiten“ in der Playlist-Leiste.

### Quavel 5.1.0

Release-Notes: `releases/release-notes-5.1.0.md`. Die Tag-Tabelle heißt „Tags bearbeiten“ (Strg+E), das letzte Speichern
lässt sich zurücknehmen (`src/tagtable/tagsaveundo.cpp`), Online-Suche, Cover und Lyrics gehen ohne vorheriges Speichern.
Neue Spalten, Klang-Erkennung und kompakte Ansicht. Untermenüs „Tags“ und „Datei“, Übersicht der Tastenkürzel, Startseite
bei leerem Profil, Namen für Screenreader.

### Android 0.6.0

Tag `android-v0.6.0`. Oberfläche auf Englisch und Deutsch, Titel und Alben sortieren, Warteschlange ordnen, Titel daraus
entfernen und sie leeren.

### Quavel 5.0.2

Release-Notes: `releases/release-notes-5.0.2.md`. Kleine Verbesserungen: Die Tag-Tabelle bietet beim Schließen das Speichern
an, die Einstellungen lassen sich durchsuchen (Strg+F), der Miniplayer hat einen Knopf neben den Wiedergabeknöpfen. Die
Position stimmt nach Sprüngen und Änderungen der Geschwindigkeit wieder.

### Android 0.5.2

Tag `android-v0.5.2`. „Rückgängig“ nach dem Einreihen, geöffnete Seite und Auswahl bleiben beim Drehen, Menü bei langem
Druck auf Alben und Gruppen, „Als Nächstes“ auch bei Zufallswiedergabe direkt nach dem laufenden Titel.

### Quavel 5.0.1

Release-Notes: `releases/release-notes-5.0.1.md`. Reiter „Hörwerke“ auf Deutsch richtig benannt (Englisch „Spoken word“)
und direkt unter der Bibliothek, neue Reiter ändern die Reihenfolge der übrigen nicht mehr. Der zuletzt gespielte Titel
startet pausiert. Angefangene Hörwerke, deren Dateien fehlen, stehen ausgegraut unter „Weiterhören“
(`MissingWork` in `src/resume/spokenworks.cpp`). Verbesserungen bei Sicherheit und Stabilität.

### Android 0.5.1

Tag `android-v0.5.1`. Hörwerke ohne Dateien wie am Desktop, Wegwischen beendet die App, wenn nichts läuft, lange
Warteschlangen blockieren die App beim Pausieren nicht mehr.

### Quavel 5.0.0

Release-Notes: `releases/release-notes-5.0.0.md`. Linux und Windows. Neuer Name, bisher Tonwerk.

- Bereich „Hörwerke“ mit „Weiterhören“, Rückfrage vor dem Fortsetzen, Geschwindigkeit je Werk, Einstellungsseite und
  „Album behandeln als“ (`src/resume/`). Überwiegend gesprochene Alben gehören ganz zum Hörwerk.
- Transkripte (SRT, WebVTT) als synchronisierte Lyrics lesen, Lyrics als SRT, WebVTT, LRC oder Text exportieren
  (`src/utilities/transcriptutils.cpp`).
- Verbesserungen bei Sicherheit und Stabilität.

### Android 0.5.0

Tag `android-v0.5.0`. Name Quavel, Hörwerke und Transkripte wie am Desktop, animierte Cover im Player.

### Tonwerk 4.11.1

Release-Notes: `releases/release-notes-4.11.1.md`. Linux und Windows. Neue Titel werden beim Einlesen der Bibliothek alle
10 Sekunden gespeichert und gehen beim Schließen nicht mehr verloren.

### Tonwerk 4.11.0

Release-Notes: `releases/release-notes-4.11.0.md`. Linux und Windows.

- Animierte Cover (GIF, APNG, WebP, AVIF, JPEG XL) laufen während der Wiedergabe (`AnimatedCover`, Plugins in
  `src/imageformats/`). Vor dem Einbetten in M4A fragt `AnimatedCoverDialog`, wenn die Animation verloren ginge.
- Tag-Tabelle: Spalte BPM und Dialog „Tempo schätzen“ (Abschnitt 3.4a).
- Anmeldungen und andere Geheimnisse der Einstellungen liegen im Schlüsselbund (`SecretSettings`), vorhandene werden
  beim ersten Start übernommen.
- Verbesserungen bei Sicherheit und Stabilität für Dateien, Netzantworten und den Abgleich der Hörpositionen.
- Wiedergabe startet auch mit neueren GStreamer-Versionen unter Last zuverlässig.
- Übernahme von Strawberry bis Dezember 2026.

### Android 0.4.0

Tag `android-v0.4.0`.

- Warteschlange, Titel und Position bleiben erhalten, wenn die App geschlossen wird.
- Verbesserungen beim Abgleich der Hörpositionen.

### Tonwerk 4.10.0

Release-Notes: `releases/release-notes-4.10.0.md`. Linux und Windows. Der Name Tonwerk gilt überall im Programm, kürzere
Versionsnummern (`vX.Y.Z`). Der Windows-Installer nutzt einen eigenen Ordner und ersetzt ein installiertes Strawberrytag.

### Tonwerk 1.2.31-tag4.9.0

Release-Notes: `releases/release-notes-1.2.31-tag4.9.0.md`. Linux und Windows. Neuer Name, bisher Strawberrytag.

- Tag-Tabelle: Formatfunktionen wie `$if` und `$num`, Ordner ohne Bibliothek öffnen, Wiedergabeliste oder M3U8 aus den
  Dateien, Export mit eigenen Vorlagen.
- MusicBrainz-Anfragen werden bei ausgelastetem Server wiederholt, klarere Meldungen zum Discogs-Token.
- Subsonic: verlässlicher Verbindungstest.

### 1.2.31-tag4.8.0

Release-Notes: `releases/release-notes-1.2.31-tag4.8.0.md`. Linux und Windows.

- Konvertieren nach Opus, FLAC, Ogg Vorbis und AAC/ALAC behält alle Tags, Bilder samt Typ und Beschreibung,
  Bewertung und Zähler (`TagReaderTagLib::CopyTags`); ReplayGain wird bei Opus nach R128 umgerechnet und bei der
  Wiedergabe ausgewertet.
- Lyrics bei Opus, FLAC und Ogg Vorbis: einfache in `LYRICS`, mit synchronisierten LRC in `LYRICS` und der Text
  zusätzlich in `UNSYNCEDLYRICS`.
- Speichern einzelner Tags behält bei MP3, Opus, Ogg Vorbis, FLAC und M4A Mehrfachwerte und volles Datum, auch bei
  ID3v2.2-Tags (gerenderte Frames werden mit dem Header ihrer eigenen Version neu angelegt).
- Tag-Tabelle und Export zeigen mehrere Werte mit `\\`; jede Datei wird beim Laden und Speichern nur einmal
  gelesen und geschrieben.
- Konvertieren: VBR als Standard (MP3 V2, Opus 128 kbps, Vorbis q6); Ogg-Formate heißen nach dem Codec.
- Sicherheitsprüfung vom 17.12.2026: ID3v2.2-Datenverlust, quadratischer Aufwand bei vielen FLAC-Bildern und
  ungültige Bildtypen behoben; `CopyTags` läuft weiter im GUI-Thread (offen, niedrig).

### 1.2.31-tag4.7.1

Release-Notes: `releases/release-notes-1.2.31-tag4.7.1.md`. Linux und Windows.

- Intelligente Playlists beachten die Groß- und Kleinschreibung auch bei Umlauten und anderen Nicht-ASCII-Zeichen
  nicht mehr, auch beim Dateipfad. SQLite vergleicht mit `LIKE` und `NOCASE` nur ASCII so, deshalb jetzt `REGEXP`
  des Qt-Treibers.
- Tag-Tabelle: „Titel = Dateiname“ findet auch Titel in anderer Schreibweise.
- Cover-Suche bei Discogs verwirft keine Treffer mehr, die nur anders geschrieben sind.
- Suchtexte mit `İ` werden in Bibliothek, Playlist und Cover-Manager gefunden.
- Android (noch ohne neue Version): „Titel = Dateiname“ in der Tag-Werkstatt ebenso.

### 1.2.31-tag4.7.0

Release-Notes: `releases/release-notes-1.2.31-tag4.7.0.md`. Linux und Windows.

- Hörpositionen zwischen Geräten abgleichen, optional und standardmäßig aus: über einen Ordner, den
  ein anderes Programm gleich hält, oder eine NAS-Freigabe; auf Wunsch Ende-zu-Ende mit einer
  Passphrase verschlüsselt (age-Format). Code: `src/sync/`, Format: `docs/sync-format-v1.md`.
- Konverter: Platzhalter `%track3%` und `%track4%` (drei- und vierstellig).
- Sonderzeichen in Dateinamen werden durch ähnlich aussehende ersetzt (`AC∕DC꞉ Back？`), wählbar sind auch
  einfache Zeichen oder Unterstriche.
- Konverter: Dateinamen ohne Ordner und unbekannte Platzhalter werden richtig behandelt.
- Tag-Tabelle: Menü „Lückenhafte Tags“ zeigt nur Dateien ohne Titel, Interpret, Album, Titelnummer, Jahr, Genre
  oder Cover, mit dem Dateinamen als Titel oder mit Unterstrichen.
- Der eigene AcoustID-Schlüssel wird verdeckt angezeigt und liegt im Schlüsselbund statt im Klartext in
  `strawberry.conf`; ein vorhandener wird beim ersten Gebrauch übernommen.

### Android 0.3.0

Tag `android-v0.3.0`.

- Hörpositionen mit dem Desktop und anderen Geräten abgleichen, optional, auf Wunsch Ende-zu-Ende verschlüsselt.
- Songtexte bei LRCLIB suchen und in die Tags speichern.
- Lieder am Fingerabdruck erkennen (AcoustID, eigener Schlüssel) oder einzeln bei MusicBrainz suchen; Dateien
  werden den Titeln eines Albums nach Fingerabdruck, Länge, Titel und Nummer zugeordnet.
- Platzhalter `%track3%` und `%track4%`; Sonderzeichen in Dateinamen werden wie am Desktop durch ähnliche
  Zeichen ersetzt, wählbar sind auch einfache Zeichen oder Unterstriche.
- Herausgegeben wird der Release-Build statt des Debug-Builds (schneller, App-Daten nicht über adb auslesbar).

### 1.2.31-tag4.6.1

Release-Notes: `releases/release-notes-1.2.31-tag4.6.1.md`. Linux und Windows.

- Miniplayer: Das runde Cover wird wie auf Android zugeschnitten, es füllt die Scheibe, der Kreis
  schneidet die Ecken ab (nimmt die Scheibe in der Randfarbe aus tag4.5.1 zurück).

### Android 0.2.0

Tag `android-v0.2.0`.

- Hörpositionen: Hörbücher, Hörspiele und Podcast-Folgen behalten ihre Stelle, auch wenn zwischendurch
  Musik läuft; greift auch beim Start über das Widget. Die Geräte-ID wird beim Gerätewechsel nicht mitgenommen.
- Bibliothek zeigt auch Podcasts und Hörbücher, die Android nicht als Musik einstuft.
- Abspielgeschwindigkeit aus gespeicherten Lesezeichen wird auf 0,25–4 begrenzt.

### Android 0.1.1

Tag `android-v0.1.1`.

- Sicherheitsprüfung, Befunde behoben (Abschnitt 4.1).
- Widget: Steuerknöpfe unter Titel und Interpret, Standardgröße 4×2.

### Android 0.1.0

Tag `android-v0.1.0`. Erste Version: Player mit Bibliothek, Warteschlange, Sleep-Timer und
synchronisierten Songtexten, Tag-Editor mit den Werkzeugen des Desktops, MusicBrainz, Widget in drei Varianten.

### 1.2.31-tag4.6.0

Release-Notes: `releases/release-notes-1.2.31-tag4.6.0.md`. Nur Linux.

- Hörpositionen: Hörbücher, Hörspiele und Podcast-Folgen behalten ihre Stelle, auch wenn zwischendurch
  Musik läuft (Abschnitt 3.12).

### 1.2.31-tag4.5.1

Release-Notes: `releases/release-notes-1.2.31-tag4.5.1.md`. Nur Linux.

- Miniplayer: Das runde Cover zeigt das ganze Bild, die Scheibe drumherum hat die Randfarbe des
  Covers; vorher schnitt der Kreis Ecken und Ränder ab.

### 1.2.31-tag4.5.0

Release-Notes: `releases/release-notes-1.2.31-tag4.5.0.md`. Nur Linux.

- Miniplayer: Cover bzw. Songtext, Titel, Interpret, Album und Wiedergabeknöpfe als fester Block, der
  Text so breit wie das Cover; Cover und Text überdecken sich nicht mehr.
- Miniplayer: Option „Rundes Titelbild, dreht sich wie eine CD“.
- Miniplayer: Rechtsklick auf den Analyzer öffnet dessen Menü mit allen Analyzern.

### 1.2.31-tag4.4.2

Release-Notes: `releases/release-notes-1.2.31-tag4.4.2.md`. Nur Linux.

- Miniplayer: Steht der Analyzer neben Cover und Text, ist die Textspalte nur so breit wie Titel und
  Knöpfe (höchstens zwei Fünftel), der Analyzer schließt direkt an und füllt den Rest.

### 1.2.31-tag4.4.1

Release-Notes: `releases/release-notes-1.2.31-tag4.4.1.md`. Nur Linux, wie tag4.4.0.

- Miniplayer: Hochformat stapelt alles untereinander auf voller Breite, statt dass sich Songtext,
  Text und Knöpfe überlappen; das Cover steht links bündig über dem Analyzer; die
  Wiedergabeknöpfe sitzen direkt unter Titel, Interpret und Album.

### 1.2.31-tag4.4.0

Release-Notes: `releases/release-notes-1.2.31-tag4.4.0.md`. Nur Linux: Der Windows-Workflow war beim
Veröffentlichen abgeschaltet, unter Windows bleibt 1.2.31-tag4.3.0 aktuell.

- Miniplayer mit eigenem Analyzer, Cover oder Songtext, Titel, Interpret, Album und
  Wiedergabeknöpfen; Analyzer daneben oder darunter, Hintergrund bis ganz transparent (Abschnitt 3.11).

### 1.2.31-tag4.3.0

Release-Notes: `releases/release-notes-1.2.31-tag4.3.0.md`.

- Analyzer-Farben aus der Moodbar für alle Analyzer, mit Verlauf und Leuchten (Abschnitt 3.10).
- Das Stimmungsbarometer in der Fortschrittsleiste zeigt den Fortschritt: gespielt in voller
  Farbe, der Rest mit 40 % Sättigung, die Position als helle Linie.
- Tag-Editor: Bei mehreren Songs mit verschiedenem Lyrics-Speicherort zeigt das Feld den Hinweis
  „(different across multiple songs)“.

### 1.2.31-tag4.2 und 1.2.31-tag4.2.0

Release-Notes: `releases/release-notes-1.2.31-tag4.2.md` und `releases/release-notes-1.2.31-tag4.2.0.md`.

tag4.2.0 bringt zusätzlich den Import aus Strawberry oder Clementine in eine portable Kopie und
Export, Import und Zurücksetzen aller Einstellungen (Abschnitt 3.9). Danke an Genki
([@Genki-jp0](https://github.com/Genki-jp0)), der Importer stammt aus seinem Fork Akousma.

Inhalt von tag4.2:

- Sicherheit: Wiedergabe, Cover, Wiedergabelisten und MPRIS nehmen nur noch passende
  Adressen an (z. B. Radiosender nur http/https, Cover nur aus dem Web oder lokal bis
  64 MiB, keine Netzwerkfreigaben aus Wiedergabelisten).
- Tag-Tabelle: Eine vorhandene `cover.<format>` im Albumordner wird nur nach Rückfrage ersetzt.
  „Musik umwandeln“ überschreibt eine vorhandene LRC-Datei neben der Ausgabe nie und meldet das im Log.
- Windows-Build mit schreibgeschütztem Token und fest gepinnten Actions und Build-Image (Test-Build von `master` erfolgreich).
- Danke an Genki ([@Genki-jp0](https://github.com/Genki-jp0)) für die Prüfung der
  Adressen (URL-Richtlinie) samt Tests.
