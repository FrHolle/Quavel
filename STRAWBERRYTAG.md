# Quavel

Ein Fork von [Strawberry](https://github.com/strawberrymusicplayer/strawberry)
mit Werkzeugen zum Bearbeiten vieler Tags direkt in der Musikverwaltung.

## Erster Start

Bei einem neuen, leeren Profil zeigt Quavel einmal eine kurze Startseite:
Musikordner für die Bibliothek wählen, einen Ordner nur in „Tags bearbeiten“
öffnen, dazu ein Hinweis auf die Hörwerke. Alles lässt sich überspringen.
Musikordner stehen später unter Werkzeuge → Einstellungen → Bibliothek. Wer
schon Einstellungen oder eine Bibliothek hat, sieht die Seite nicht, auch
nicht nach einem Update.

## Tastenkürzel

**Hilfe → Tastenkürzel …** zeigt alle Kürzel des Hauptfensters, der
Warteschlange, von „Tags bearbeiten“ und die globalen. Das Suchfeld findet
Befehle und Tasten.

**Hilfe → Changelog …** zeigt die Änderungen aller Versionen, die neueste
zuerst (auf Englisch).

Knöpfe, die nur ein Symbol zeigen, und die Listen und Suchfelder haben Namen
für Screenreader.

## Tag-Tabelle

Rechtsklick in der Bibliothek oder Playlist → **Tags** → **Tags bearbeiten …**, für die
markierten Titel der Playlist auch Strg+E. Sind nur Streams markiert, öffnet
Strg+E die Titeldetails. Titel eines CUE-Sheets teilen sich eine
Datei, ihre Tags stehen im CUE-Sheet: Sind nur solche Titel markiert, öffnet
sich ein Fenster für das CUE-Sheet. Oben stehen die Angaben zum Album, darunter
Titel, Interpret, Komponist, Genre und Jahr jedes Titels. Die Audiodatei bleibt
unverändert.

Beim Genre stehen im Feld links und in der Zelle (Pfeil am rechten Rand) alle
Genres der Bibliothek und der geöffneten Dateien zur Auswahl. Beim Tippen
erscheinen passende Vorschläge, ein neues Genre lässt sich weiterhin eingeben.

Unten rechts steht der gerade laufende Titel. Ein Klick darauf markiert seine
Datei, wenn sie in der Tabelle geöffnet ist.

Im Rechtsklick-Menü sammelt **Datei**, was die Datei selbst betrifft: in der
Dateiverwaltung anzeigen, organisieren, kopieren, umwandeln, neu einlesen und
von der Festplatte löschen.

**Ordner öffnen** (Strg+O, auch im Menü Werkzeuge) lädt die Audiodateien eines
Ordners direkt in die Tabelle, ohne Bibliothek: Ordner wählen, Tags
bearbeiten, speichern, fertig. Unterordner werden einbezogen, abschaltbar im
Menü neben der Schaltfläche. Höchstens 10.000 Dateien; Dateien, die sich
nicht lesen lassen, bleiben weg.

- Eine Zeile pro Datei, Zellen direkt editierbar (Doppelklick oder F2),
  Spalten sortierbar, ein- und ausblendbar, verschiebbar.
- Feld-Panel links für alle markierten Dateien: unterschiedliche Werte stehen
  als `<keep>`, `<blank>` leert ein Feld. Mit Enter oder beim Verlassen des
  Feldes landet der Wert in allen markierten Dateien, als ein Schritt, der
  sich mit Strg+Z zurücknehmen lässt. Esc verwirft die Eingabe.
- Ein einzelner Titel öffnet kompakt, nur mit Feldern und Cover, mehrere als
  Tabelle. **Kompakt**/**Tabelle** oben rechts wechselt jederzeit, auch mit
  offenen Änderungen. Kompakt blättern **Voriger** und **Nächster** (Alt+Links,
  Alt+Rechts) durch die geöffneten Dateien.
- Geänderte Felder sind fett und rot, geänderte Zeilen haben ein `*`.
- Neben den Feldern gibt es die Reiter **Tags**, **Titelbild**, **Songtexte** und
  **Mehr**. Ein `*` am Reiter zeigt ungespeicherte Änderungen der markierten
  Dateien.
- **Save** (Strg+S) schreibt alles zusammen: je Datei erst die Tags, dann
  Cover, Songtexte und den Dateinamen. Nur die geänderten Felder werden
  geschrieben, alle anderen Tags bleiben unverändert. Schlägt ein Teil fehl,
  bleibt nur dieser als Änderung stehen. Rückgängig/Wiederherstellen (Strg+Z / Strg+Umschalt+Z)
  bis zum Speichern.
- **Letztes Speichern zurücknehmen** schreibt die vorherigen Tags wieder in die
  Dateien und gibt ihnen die vorherigen Namen, solange die Dateien geöffnet
  sind. Auch Cover, ersetzte oder gelöschte Cover-Dateien, Songtexte und
  LRC-Dateien kommen zurück. Was inzwischen anderswo geändert wurde, bleibt
  stehen.
- Sortierfelder, Zusammenstellung und Bewertung stehen unter **Mehr** und als
  Spalten, die anfangs ausgeblendet sind. Dort stehen auch alle übrigen Tags,
  die ID3v2-Version, Dateidetails und die Wiedergabestatistik, die sich
  zurücksetzen lässt.
- **Incomplete tags** über der Tabelle zeigt nur Dateien mit Lücken: ohne
  Titel, Interpret, Album, Titelnummer, Jahr, Genre oder eingebettetes Cover,
  Titel = Dateiname (Groß- und Kleinschreibung egal), Unterstriche im Titel/Interpreten oder im Dateinamen,
  jeweils mit Trefferzahl. Mehrere Prüfungen lassen sich kombinieren (eine
  muss zutreffen). Bearbeitete Dateien bleiben stehen, bis **Check again**
  gedrückt wird. Ohne Markierung wirken Konverter und Aktionen nur auf die
  angezeigten Dateien, **Save** schreibt alle geänderten.

## Konverter (mit Vorschau)

- **Filename - Tag** (Alt+1): z. B. `%track% - %artist% - %title%`,
  `%dummy%` überspringt Teile, `/` greift auf Ordner zu
  (`%artist%/%album%/%track% %title%`).
- **Tag - Filename** (Alt+2): z. B. `%track2% - %artist% - %title%`;
  `%track2%`/`%disc2%` sind zweistellig, `%track3%` und `%track4%` drei- bzw.
  vierstellig (z. B. für lange Hörbücher). Umbenannt wird beim Speichern.
  Zeichen, die unter Windows und Android in Dateinamen nicht erlaubt sind,
  werden durch ähnlich aussehende ersetzt (`AC∕DC꞉ Back？`). Ältere
  Autoradios und einfache MP3-Player können diese evtl. nicht anzeigen; dafür
  lassen sich im Dialog einfache Zeichen (`AC-DC - Back`) oder Unterstriche
  wählen. Die Auswahl gilt auch für direkt bearbeitete Dateinamen und Aktionen.
- **Tag - Tag** (Alt+3): Zielfeld + Formatstring, z. B. `%title% (%year%)`.
- Zuletzt verwendete Formatstrings werden gemerkt.

### Formatausdrücke

In Tag - Filename, Tag - Tag, der Aktion „Format-Zeichenkette“ und den
Export-Vorlagen gibt es Funktionen, z. B.
`$if(%disc%,%disc%-)$num(%track%,2) - %title%` → `2-07 - Titel` bei einer
Mehr-CD-Box, `07 - Titel` sonst.

| Funktion | Ergebnis |
|---|---|
| `$if(x,dann,sonst)` | `dann`, wenn `x` nicht leer ist, sonst `sonst` |
| `$if2(a,b,…)` | der erste nicht leere Wert |
| `$ifgreater(n1,n2,dann,sonst)` | Zahlenvergleich |
| `$not(x)`, `$and(x,y,…)`, `$or(x,y,…)`, `$eql(x,y)` | Bedingungen (`1` = wahr, leer = falsch) |
| `$upper(x)`, `$lower(x)`, `$caps(x)`, `$caps2(x)` | Groß-/Kleinschreibung, `$caps2` lässt die übrigen Buchstaben |
| `$num(x,n)` | Zahl mit führenden Nullen, `3/12` → `03` |
| `$left(x,n)`, `$right(x,n)`, `$mid(x,pos,n)`, `$len(x)`, `$trim(x)` | Textteile (Position ab 1), Länge, Leerzeichen am Rand entfernen |
| `$replace(x,suche,ersatz,…)` | Ersetzen, auch mehrere Paare |
| `$regexp(x,ausdruck,ersatz)` | Ersetzen mit regulärem Ausdruck, `$1` für Gruppen |
| `$add(x,y)`, `$sub(x,y)` | Rechnen mit ganzen Zahlen |

In Funktionen ist Text in einfachen Anführungszeichen wörtlich (`'(live, 1969)'`,
`''` für ein Anführungszeichen), ein unbekannter Platzhalter ist leer. `$$` ist
ein Dollarzeichen; `$` ohne Funktion, unbekannte Funktionen und Text außerhalb
von Funktionen bleiben unverändert. Eine volle Skriptsprache
ist es bewusst nicht.

## Erweiterte Tags (Alt+T)

Im Reiter **Mehr**: alle Textfelder der Dateien (ID3v2, Vorbis Comments, MP4, APE, ASF) über
TagLibs PropertyMap: z. B. `ISRC`, `BPM`, `LABEL`, `MUSICBRAINZ_*`,
`REPLAYGAIN_*` oder beliebige eigene Felder. Felder hinzufügen, bearbeiten,
löschen – auch für mehrere Dateien gleichzeitig (`<keep>`), gespeichert wird
mit allen anderen Änderungen. Zum Entfernen vorgemerkte Felder sind
durchgestrichen. Mehrere Werte
werden mit `\\` getrennt. Eingebettete Cover und synchronisierte Lyrics
bleiben erhalten.

## Mehrere Werte in einem Feld

Interpret, Album-Interpret, Genre, Komponist und Mitwirkende können in der
Datei mehrere Werte haben (Vorbis Comments wiederholen das Feld, ID3v2.4 und
APE trennen mit einem Nullzeichen, MP4 hat eine Liste). Ein Trennzeichen
steht dabei nicht in der Datei. Die Tag-Tabelle zeigt solche Werte wie
die erweiterten Tags mit `\\` getrennt, z. B. `Rock\\Pop`.
Eine Eingabe mit `\\` wird beim Speichern wieder als einzelne Werte
geschrieben, eine Eingabe ohne `\\` als ein Wert. Felder mit mehreren
Werten, die nicht geändert wurden, behalten beim Speichern ihre Werte.
Bei WMA (ASF) und für die Mitwirkenden in MP4 geht das nicht; dort wird der
Text so geschrieben, wie er eingegeben wurde. In ID3v2.3-Tags schreibt
TagLib die Werte ebenfalls mit Nullzeichen getrennt; der Standard sieht das
erst ab ID3v2.4 vor, gängige Programme lesen es trotzdem. Die Bibliothek
bekommt die Werte weiterhin mit Leerzeichen verbunden, wie TagLib sie liefert.

## Online suchen (Alt+S)

**Tags automatisch vervollständigen (Fingerabdruck)** (Strg+T, auch als eigener
Knopf in der Leiste) erkennt die markierten Dateien
an ihrem Klang, auch ohne Tags (AcoustID und MusicBrainz). Gesendet werden nur
ein Fingerabdruck und die Länge. Das gewählte Ergebnis landet als offene
Änderung in der Tabelle, was nicht gefunden wurde, bleibt stehen. Ist nach dem
Öffnen noch nichts markiert worden, gilt die Suche für alle geöffneten Dateien.
In der Playlist öffnet Strg+T die markierten Titel in der Tabelle und startet
die Suche sofort.
Nötig ist ein eigener, kostenloser AcoustID-Schlüssel
(acoustid.org → „Register your application“), einzutragen in den Einstellungen
unter „AcoustID“. Ist MusicBrainz ausgelastet, wird die Anfrage mehrmals
wiederholt, der Dialog zeigt den Versuch an.

**Album suchen**: Textsuche nach Interpret + Album bei **MusicBrainz** (ohne Anmeldung) oder
**Discogs** (persönlicher Token von discogs.com → Settings → Developers).

- Release-Liste mit Jahr, Land, Format, Titelanzahl und Label.
- Zuordnung der markierten Dateien zu den Titeln: nach Länge (Standard, wenn
  Dateien und Titel eine Länge haben), nach Titelnummer, nach Dateiname, mit
  Nach oben/unten oder per Drag & Drop.
- Auswahl der zu übernehmenden Felder (Titel, Interpret, Album,
  Album-Interpret, Titel-Nr., CD-Nr. bei mehreren CDs, Jahr, Genre).
- Cover der Release: in alle Dateien einbetten und/oder als `cover.jpg` im
  Albumordner speichern. Cover und Tags landen in der Tabelle und
  werden mit **Speichern** geschrieben.
- MusicBrainz wird auf eine Anfrage pro Sekunde gedrosselt.

## Aktionen (Alt+6) und Schnellaktion (Alt+5)

Aktionsgruppen, gespeichert in den Einstellungen:

- Aktionstypen: Ersetzen, Ersetzen mit regulärem Ausdruck (`$1`/`\1` für
  Gruppen), Groß-/Kleinschreibung (klein, GROSS, erster Buchstabe, Satz,
  Jedes Wort Groß), Format-Zeichenkette (`%artist% - %title%`, `%track2%`),
  Feld leeren, Leerzeichen bereinigen.
- Jede Aktion wirkt auf ein Feld, alle Textfelder oder den Dateinamen.
- Angehakte Gruppen laufen nacheinander auf den markierten Dateien, mit
  Vorschau der Anzahl geänderter Werte. Gruppen stehen auch direkt im
  Menü **Aktionen**. Alles landet rückgängig machbar in der Tabelle.
- Vorgaben: „feat.“ vereinheitlichen, Aufräumen, Unterstriche zu Leerzeichen.

## Tempo schätzen (Alt+7)

**Aktionen → Tempo schätzen (BPM) …** schätzt das Tempo der markierten
Dateien aus dem Ton, ohne Internet: Gesucht werden Schläge, die sich
regelmäßig wiederholen. Die Dateien werden dabei nur gelesen.

- **Sicher** heißt, dass das Lied einen deutlichen, gleichmäßigen Takt hat.
  **Unsicher** heißt, dass kaum einer zu erkennen ist, der Wert ist dann oft
  falsch. Angehakt sind nur sichere Werte für Dateien ohne BPM, ein
  vorhandener Wert bleibt, solange man die Datei nicht selbst anhakt.
- Halbes und doppeltes Tempo lassen sich nicht sicher unterscheiden, dafür
  gibt es **Halb (½)** und **Doppelt (×2)**. Werte lassen sich auch eintippen.
- **Mitklopfen**: Lied im Hauptfenster abspielen, Datei im Dialog markieren
  und bei jedem Schlag den Knopf oder die Leertaste drücken (ab vier
  Schlägen). Nach einer Pause von 2,5 Sekunden wird neu gezählt.
- Ruhige Stücke ohne klaren Takt, Chöre und schwankendes Tempo werden oft
  nicht erkannt, Dreiertakte manchmal falsch. Von langen Dateien werden die
  ersten zehn Minuten benutzt.
- Die Werte landen rückgängig machbar in der Spalte **BPM** der Tabelle und
  werden mit **Speichern** geschrieben.

### Spektrogramm und Moodbar lesen

Das **Spektrogramm** (Rechtsklick auf den Analyzer) hat eine feste Skala: Es
zeigt bei jeder Höhe das ganze Spektrum, tiefe Töne unten, in der Mitte stehen
3,3 kHz (bei 44,1 kHz). Die Farbe zeigt den Pegel: Je stärker sie sich vom
Hintergrund abhebt, desto lauter.

Die Moodbar mischt ihre Farben aus der Lautstärke in drei Bereichen (bei
44,1 kHz): Rot bis etwa 1,4 kHz (Bass, Grundtöne), Grün bis etwa 3,1 kHz
(Stimme, Gitarre), Blau darüber (Becken, Zischlaute). Jedes Lied wird für sich
angepasst und die Farbtöne werden neu verteilt, auch im Stil „Normal“. Die
Farben sind deshalb keine Skala, und zwei Lieder lassen sich damit nicht
vergleichen. Gut zu sehen ist der Aufbau eines Lieds. Tempo und Töne lassen
sich daraus nicht ablesen, dafür ist die Moodbar zu grob.

Skala, typische Muster und was Musiker daraus lesen können:
[Spektrogramm und Moodbar lesen](docs/spektrogramm-und-moodbar.md)

## Export (CSV/HTML, Vorlagen) und Wiedergabelisten

**Export** schreibt die markierten Dateien (oder alle) in der aktuellen
Sortierung mit den sichtbaren Spalten als CSV (Semikolon, Komma oder Tab,
UTF-8 mit BOM für Excel/LibreOffice) oder als HTML-Tabelle.

**Mit Vorlage exportieren** schreibt beliebige Textformate: Der Text vor
`$loop()` steht einmal am Anfang, der zwischen `$loop()` und `$loopend()`
einmal je Datei, der nach `$loopend()` am Ende. Platzhalter und Funktionen wie
in den Konvertern, dazu `%_counter%`, `%_path%`, `%_directory%`,
`%_filename%`, `%_total%`, `%_date%` und `%_title%`. Die Werte der Tags werden
auf Wunsch für HTML/XML, CSV oder JSON maskiert, der Vorlagentext nie.
Mitgeliefert sind eine Textliste, eine HTML-Liste und JSON; eigene Vorlagen
lassen sich anlegen, ändern und löschen, mit Vorschau der ersten Dateien.

**Neue Wiedergabeliste aus den Dateien** legt in Strawberry eine
Wiedergabeliste mit den markierten (oder allen) Dateien in der Reihenfolge der
Tabelle an, bei einem geöffneten Ordner mit dessen Namen. **Wiedergabeliste
als M3U-Datei speichern** schreibt eine M3U8-Datei (UTF-8) mit Pfaden relativ
zur Wiedergabeliste.
Mehrere Werte eines Feldes stehen wie in der Tabelle mit `\\` getrennt in
der Zelle. Der Backslash ist in CSV kein Sonderzeichen und kollidiert mit
keinem der Trennzeichen; Excel und LibreOffice übernehmen ihn unverändert.

## Lyrics und Cover

- Der Reiter **Songtexte** bearbeitet normale und synchronisierte Lyrics
  (LRC/SYLT) der markierten Dateien, mit Suche bei Lyrics-Anbietern und
  wählbarem Speicherort. „Songtexte bearbeiten“ in Kontextansicht und Menüs
  öffnet diesen Reiter. Synchronisierte Lyrics ohne gültige Zeiten werden
  nicht gespeichert.
- **Transkripte:** „Importieren …“ im Reiter Songtexte (bei einem
  einzelnen Titel) liest SRT-, WebVTT- und LRC-Dateien; Transkripte werden in
  synchronisierte Lyrics umgewandelt, Sprecher stehen als „Name: “ davor.
  „Exportieren …“ schreibt SRT, WebVTT, LRC oder reinen Text. Liegt eine
  `.srt`- oder `.vtt`-Datei mit gleichem Namen neben dem Titel, liest die
  Bibliothek sie wie eine LRC-Datei (diese hat Vorrang) und ändert sie nie.
  Eine Spracherkennung ist nicht eingebaut; die SRT-Ausgabe eines anderen
  Programms, etwa whisper.cpp, lässt sich importieren.
- Der Reiter **Titelbild** zeigt das Titelbild groß und lädt ein neues aus Datei, URL,
  Zwischenablage oder der Online-Suche. Es wird eingebettet, als `cover.*` im
  Albumordner gespeichert oder beides. Für Titel der Bibliothek lässt es sich
  auch ausblenden und zurücksetzen. Vor dem Ersetzen oder Löschen von
  Cover-Dateien fragt Quavel nach.
- **Titeldetails bearbeiten** gibt es nur noch für Streams.
- **Bildformate:** Neben JPEG, PNG und WebP (über Qt) lesen und schreiben
  Cover auch **AVIF** und **JPEG XL**. Beide sind als eingebaute
  Bildformat-Plugins enthalten (`src/imageformats/`), da Qt sie nicht selbst
  unterstützt. Sie werden nur mitgebaut, wenn beim Kompilieren `libavif`
  (≥ 1.0) bzw. `libjxl` (≥ 0.7) gefunden werden. Mit den CMake-Optionen
  `-DENABLE_AVIF=ON/OFF` und `-DENABLE_JXL=ON/OFF` lassen sie sich ein- oder
  ausschalten. Im Linux-AppImage und ab 1.2.31-tag4.1.1 auch im
  Windows-Installer und im portablen ZIP sind beide enthalten.
  Ab Werk werden Cover als JPEG gespeichert, das jeder Player anzeigt. Player
  ohne Unterstützung für AVIF oder JPEG XL zeigen Cover in diesen Formaten
  nicht an, die Musik ist davon nicht betroffen. In MP4-Dateien werden sie
  immer als JPEG eingebettet. JPEG-Cover werden beim Speichern als JPEG XL neu
  komprimiert. Das verlustfreie Umpacken, das JPEG XL dafür bietet, ist
  zurückgestellt, bis das Format weiter verbreitet ist.
- **Animierte Cover:** Fertig animierte GIF-, PNG- (APNG), WebP-, AVIF- und
  JPEG-XL-Dateien laufen in der Wiedergabe-Anzeige, in der Kontextansicht und
  im eckigen Cover des Miniplayers, solange der Titel spielt. Das runde Cover
  im Miniplayer und alle Listen zeigen ein Standbild, ebenso Bilder mit mehr
  als 2048 × 2048 Pixeln. Beim Einbetten und Speichern bleibt eine animierte
  Datei unverändert, auch wenn ein anderes Bildformat eingestellt ist.
  Ausnahme ist M4A: Dort sind nur GIF und PNG als animiertes Cover möglich,
  die übrigen Formate werden zu einem JPEG-Standbild. Quavel fragt vorher,
  ob das Standbild eingebettet oder die Animation als Datei im Albumordner
  gespeichert werden soll. Nur beim Umwandeln von Dateien nach M4A wird ohne
  Rückfrage das Standbild eingebettet.

## Suche: Groß- und Kleinschreibung

Beim Suchen und Filtern spielt die Schreibweise keine Rolle, auch nicht bei
Umlauten und anderen Schriften: „ärzte“ findet „Die Ärzte“. Das gilt für
Bibliothek, Playlist, Cover-Manager, die Zuordnung der Online-Tag-Quellen und
intelligente Playlists (auch beim Dateipfad). Akzente zählen weiterhin,
„arzte“ findet „Ärzte“ nicht. Nur die Aktionen „Ersetzen“ und „Regex“ können
die Schreibweise auf Wunsch beachten.

## Opus, FLAC und AAC: Tags, Lyrics und Konvertierung

- **Konvertieren nach Opus, FLAC, Ogg Vorbis und AAC/ALAC (M4A)** übernimmt
  alle Textfelder der Quelldatei (auch Texter, Dirigent, BPM, mehrfache Werte,
  volles Datum und eigene Felder), Bewertung und Wiedergabezähler sowie alle
  Bilder. GStreamer allein verliert dabei vieles: bei FLAC Bildbeschreibungen
  und richtige Bildtypen, aus M4A-Quellen Mehrfachwerte und Bilder, bei AAC
  sogar alle Tags, weil es sie an die Tonspur hängt, wo TagLib und die meisten
  Player sie nicht lesen. Angaben zur Kodierung der Quelldatei (`ENCODER`,
  `iTunSMPB` usw.) werden weggelassen.
- **Bilder:** Opus und Ogg Vorbis bekommen alle Bilder mit Bildtyp und
  Beschreibung (Front- und Backcover, Booklet-Seiten usw.), FLAC als eigene
  Bildblöcke. M4A kennt keine Bildtypen und Beschreibungen: beim Konvertieren
  nach M4A kommt das Frontcover zuerst, die übrigen Bilder folgen ohne Typ und
  Beschreibung. Aus einer M4A-Quelle wird das erste Bild Frontcover, weitere
  werden „Andere“.
- **M4A-Felder ohne eigenes Atom** (Dirigent, Stimmung, eigene Felder,
  ReplayGain usw.) werden als Freiform-Atom
  `----:com.apple.iTunes:<NAME>` gespeichert, mehrfache Werte als mehrere
  Werte im selben Atom. Die erweiterten Tags lesen und schreiben diese Felder
  jetzt auch bei M4A.
- **Lyrics bei Opus, FLAC und Ogg Vorbis:** Gibt es nur einfache Lyrics,
  stehen sie in `LYRICS`, weil die meisten Player
  dieses Feld lesen. Gibt es synchronisierte Lyrics
  (auch aus SYLT oder einer LRC-Datei), steht der LRC-Text in `LYRICS` und der
  einfache Text zusätzlich in `UNSYNCEDLYRICS`. Ein eigenes Feld
  `SYNCEDLYRICS` wird nicht geschrieben. Vorhandene FLAC- und Vorbis-Dateien
  mit einfachen Lyrics in `UNSYNCEDLYRICS` werden beim nächsten Speichern
  entsprechend umgestellt.
  M4A hat nur ein Lyrics-Atom (`©lyr`) für einfache Lyrics; synchronisierte
  Lyrics landen dort in einer LRC-Datei neben der Ausgabedatei.
- **ReplayGain** wird bei Opus in `R128_TRACK_GAIN`/`R128_ALBUM_GAIN`
  umgerechnet (RFC 7845, −23 statt −18 LUFS), `REPLAYGAIN_*` samt
  Spitzenwerten entfällt bei Opus. Die ReplayGain-Wiedergabe wertet die
  R128-Felder aus. FLAC, Ogg Vorbis und M4A behalten `REPLAYGAIN_*` (bei M4A
  als `replaygain_*`); aus einer Opus-Quelle werden die R128-Felder in
  ReplayGain zurückgerechnet (ohne Spitzenwerte).
- Beim Speichern einzelner Tags bleiben bei Opus, Ogg Vorbis, FLAC, M4A und
  MP3 (auch WAV und AIFF mit ID3v2) mehrfache Werte und das volle Datum
  unveränderter Felder erhalten, ebenso Bilder und eigene Felder. Bei MP3
  bleiben außerdem Lyrics in mehreren Sprachen und alle Kommentare erhalten,
  solange sie nicht geändert werden.

- WAV-Dateien, die nur INFO-Tags haben, werden mit diesen angezeigt. Hat die
  Datei auch ein ID3v2-Tag, gilt dessen Wert, INFO ergänzt nur, was dort fehlt.
  Beim Speichern bekommen beide dieselben Werte.

## MIDI-Dateien

Quavel nimmt MIDI- und Karaoke-Dateien (`.mid`, `.midi`, `.kar`) in die Sammlung
auf und spielt sie ab. Springen, Tempo und A-B-Schleife gehen wie bei anderer
Musik.

- **Klang:** Eine MIDI-Datei enthält nur die Noten. Die Klänge der Instrumente
  kommen aus einer SoundFont (SF2 oder SF3), davon hängt der Klang ab. Quavel
  bringt keine mit und nimmt die des Systems. Eine andere lässt sich unter
  **Einstellungen → Backend → SoundFont für MIDI-Dateien** wählen, sie gilt ab
  dem nächsten Titel.
- **Voraussetzung:** Die GStreamer-Plugins für MIDI und FluidSynth, sie gehören
  zu den „Bad“-Plugins von GStreamer. Fehlen sie oder eine SoundFont, sagt die
  Fehlermeldung, was zu tun ist. Unter Windows sind sie voraussichtlich nicht
  dabei, dann lassen sich MIDI-Dateien dort aufnehmen, aber nicht abspielen.
- **Tags:** MIDI kennt keine Tags. Titel und Länge liest Quavel aus der Datei,
  bei Karaoke-Dateien auch den Interpreten, sonst gilt der Dateiname. Beim Umwandeln kommen sie mit.
  Geschrieben wird in MIDI-Dateien nie, geänderte Tags lassen sich daher nicht
  speichern.
- **Grenzen:** Dateien über 8 MB oder mit mehr als 24 Stunden Musik werden
  nicht abgespielt. Moodbar, Wellenform und Lautheit gibt es bis 30 Minuten
  Länge. Der Karaoke-Text wird nicht angezeigt.

## Wiederholen, A-B-Schleife und Tempo

### A-B-Schleife zum Üben

**Wiedergabe → A-B-Schleife** wiederholt einen Abschnitt des laufenden Titels, bis
er entfernt wird. Dieselben Befehle stehen im Rechtsklick-Menü der
Positionsleiste, die Tasten gelten auch im Miniplayer.

- **F9** setzt den Anfang (A), **F10** das Ende (B), jeweils an der aktuellen
  Stelle. Mit B springt die Wiedergabe sofort zurück zu A. **F11** entfernt die
  Schleife.
- Der Abschnitt ist auf der Positionsleiste markiert. A und B lassen sich
  jederzeit neu setzen. Ohne A beginnt die Schleife am Anfang des Titels,
  kürzer als eine halbe Sekunde kann sie nicht sein.
- Wer hinter B springt, verlässt die Schleife: Der Titel läuft normal weiter.
  Springt man wieder vor B, gilt sie wieder.
- Beim nächsten Titel ist die Schleife weg, beim Wiederholen desselben Titels
  bleibt sie. Dateien werden nicht geändert, und die Wiederholungen zählen
  beim Scrobbeln nicht mehrfach.
- Der Sprung zurück ist nicht völlig nahtlos, je nach Format ist eine kurze
  Lücke zu hören.

### Langsamer und schneller abspielen

Musik lässt sich mit 0,25×, 0,5×, 0,6×, 0,7×, 0,8×, 0,9×, 1×, 1,25×, 1,5× und 2×
abspielen, die Tonhöhe bleibt gleich. Das hilft beim Üben und beim Mitschreiben
von Noten oder Text, besonders zusammen mit der A-B-Schleife.

- Das Tempo steht als Knopf neben den Wiedergabeknöpfen, dieselben Stufen sind
  unter **Wiedergabe → Tempo**. **Strg+-** schaltet eine Stufe langsamer,
  **Strg++** eine schneller, **Strg+0** zurück auf 1×. Die Tasten gelten auch im
  Miniplayer.
- Ist das Tempo nicht normal, ist der Knopf hervorgehoben. Ein Klick darauf
  stellt auf 1× zurück, der Pfeil daneben öffnet die Stufen.
- Das Tempo gilt auch für die nächsten Titel, bis man es zurückstellt oder das
  Programm beendet. Es wird nicht gespeichert.
- Hörwerke haben ihr eigenes Tempo, siehe
  [Hörbücher, Hörspiele und Podcasts](#hörbücher-hörspiele-und-podcasts). Es geht nicht auf Musik über
  und umgekehrt.
- Bei Radio geht es nicht, weil live gesendet wird. Knopf und Menü sind dann
  grau, der Hinweis nennt den Grund.
- Bei 1× wird Musik wie bisher unverändert ausgegeben. Beim ersten Wechsel des
  Tempos ist kurz nichts zu hören. Bei verändertem Tempo gibt es keinen
  lückenlosen Übergang, zwischen zwei Titeln ist etwa eine halbe Sekunde Pause.
- Fürs Scrobbeln zählt die Stelle im Titel, nicht die Zeit auf der Uhr.

### Titel, Album, Wiedergabeliste oder Warteschlange wiederholen

Der Knopf **Wiederholen** unter der Wiedergabeliste erklärt jeden Modus, wenn
der Mauszeiger darauf stehen bleibt. Der Hinweis am Knopf nennt den
eingestellten Modus.

- **Titel wiederholen**: Der laufende Titel beginnt immer wieder von vorn.
  Titel in der Warteschlange kommen trotzdem zuerst dran.
- **Album wiederholen**: Die Titel des laufenden Albums laufen im Kreis.
- **Wiedergabeliste wiederholen**: Alle Titel der Liste laufen durch, danach
  geht es oben wieder los. Titel in der Warteschlange kommen nur einmal
  dazwischen.
- **Warteschlange wiederholen**: Nur die Titel, die in der Warteschlange stehen
  (markieren, Strg+D), laufen im Kreis, nicht die ganze Liste. Ohne Warteschlange läuft die
  Wiedergabeliste einmal durch.

### Noten zum laufenden Titel (Linux)

*Werkzeuge → Noten öffnen* startet das Zusatzprogramm
[Quavel Noten](https://github.com/FrHolle/Quavel-Noten/releases). Es zeigt die Noten
zum laufenden Titel und wechselt beim nächsten Titel mit.

Quavel findet es, wenn es installiert ist oder als ausführbares AppImage im Ordner
`Applications` im persönlichen Ordner liegt. Der Dateiname muss mit `quavel-noten` beginnen.
Sonst ist der Menüpunkt ausgegraut.

Auch für Android gibt es Quavel Noten als eigene App, siehe
[Anleitung](https://github.com/FrHolle/Quavel-Noten#android). Eine fertige APK gibt es noch nicht zum Herunterladen.

## Miniplayer

**Werkzeuge → Miniplayer** (Strg+Umschalt+M) blendet das Hauptfenster aus
(in den Infobereich bzw. minimiert) und zeigt ein kleines, rahmenloses Fenster
mit dem Analyzer und wahlweise Cover, Titel, Interpret, Album und den
Wiedergabeknöpfen.

- Rechtsklick (auch auf den Analyzer) öffnet das Menü: Elemente ein- und
  ausblenden, **Songtext statt Titelbild anzeigen**, **Position des Analyzers**
  (neben oder unter den anderen Anzeigen), **Hintergrund** (deckend,
  halbtransparent, transparent), **Immer im Vordergrund**, **Deckkraft** des
  ganzen Fensters (100 bis 40 %) und **Anzeigen, wenn das Hauptfenster
  minimiert ist** (dann erscheint der Miniplayer beim Minimieren von selbst).
- Ein Klick auf Cover oder Songtext wechselt zwischen beiden. Synchronisierte
  Songtexte zeigen die aktuelle Zeile hervorgehoben in der Mitte, einfache
  Songtexte laufen mit der Position im Song mit. Der Songtext kommt aus der
  Kontextansicht, dort muss im Rechtsklick-Menü „Zeige Liedtexte“ eingeschaltet sein. Das
  Songtext-Feld bleibt auch bei transparentem Hintergrund gut deckend.
- Bei transparentem Hintergrund ist der Rand nur zu sehen, solange die Maus
  über dem Miniplayer ist; Titel, Interpret und Album bekommen einen Schatten.
  Dafür braucht der Desktop einen Compositor (unter Cinnamon, KDE und GNOME
  immer an).
- Verschieben mit gedrückter linker Maustaste, Größe über die rechte untere
  Ecke, Mausrad ändert die Lautstärke.
- Cover oder Songtext bilden mit Titel, Interpret, Album und den
  Wiedergabeknöpfen darunter einen festen Block, der Text ist so breit wie
  das Cover: bündig unter einem eckigen, mittig unter einem runden Cover.
  Cover und Text teilen sich die Höhe, sie überdecken sich nie. Im
  Querformat steht der Block links, der Analyzer füllt den Rest (der Block
  nimmt höchstens die halbe Breite). Ist der Miniplayer höher als breit oder
  steht der Analyzer unten, steht der Block mittig über dem Analyzer. Ohne
  Cover ist der Text neben dem Analyzer nur so breit wie nötig (höchstens
  zwei Fünftel der Breite).
- Doppelklick oder noch einmal Strg+Umschalt+M holt das Hauptfenster zurück, der
  Miniplayer verschwindet dann.
- Der Analyzer des Miniplayers hat einen eigenen Typ und eine eigene
  Bildrate; „Colors from moodbar“ gilt für beide Analyzer. Der Nyan-Cat-
  Analyzer behält seinen blauen Hintergrund.
- Rechtsklick auf den Analyzer öffnet dessen Menü mit allen Analyzern
  (Blöcke, Boom, Turbine, Spektrogramm, WaveRubber, Rainbow Dash, Nyan Cat),
  der Bildrate und „Colors from moodbar“; das Miniplayer-Menü steht dort
  oben als Untermenü.
- **Rundes Titelbild, dreht sich wie eine CD**: Das Titelbild liegt ganz auf einer
  runden Scheibe mit Mittelloch, nichts wird abgeschnitten; die Scheibe um
  das Cover hat die häufigste Randfarbe des Covers, wie ein Druck mit
  Anschnitt. Sie dreht sich während der Wiedergabe langsam (eine Umdrehung
  in 6 Sekunden). Bei Pause bleibt sie stehen, bei Stopp springt sie zurück.

## Hörbücher, Hörspiele und Podcasts

Quavel merkt sich bei Hörbüchern, Hörspielen und Podcast-Folgen die
Stelle, an der man aufgehört hat, und zwar für jedes Werk einzeln. Wer
zwischendurch Musik hört, verliert die Stelle nicht.

- **Hörwerke** in der Seitenleiste zeigt oben „Weiterhören“ mit dem
  Fortschritt, darunter alle Hörbücher, Hörspiele und Podcasts der
  Bibliothek, auch noch nicht angefangene. Das Rechtsklickmenü bietet
  „Weiter“, „Von vorn“, „Zurück zu Kapitel …“, „Als gehört markieren“ und
  „Anheften“. Die Alben bleiben auch in der normalen Bibliothek.
  Angefangene Werke von anderen Geräten, deren Dateien hier fehlen, stehen
  ausgegraut dabei.
- **Erkannt** wird ein Hörwerk am Genre (enthält z. B. „Hörbuch“, „Hörspiel“,
  „Podcast“, „Audiobook“, „Spoken Word“, „Lesung“) oder an der Dateiendung
  `.m4b`. Alles andere gilt als Musik und wird wie bisher gespielt.
- **Gemischte Alben:** Ist mehr als die Hälfte der Spielzeit eines Albums
  gesprochen, gehört das ganze Album zum Hörwerk. Lieder darin zählen wie
  Kapitel, auch wenn ihr Genre Musik ist.
- **Von Hand festlegen:** „Album behandeln als“ im Rechtsklickmenü von
  Bibliothek und Wiedergabeliste, oder ganze Ordner in den Einstellungen.
  Das hat Vorrang vor der Erkennung, das Album vor dem Ordner.
- **Ein Werk** ist ein Album (alle Kapitel teilen sich eine Stelle: Kapitel
  und Zeit), ohne Album-Tag der Ordner. Jede Podcast-Folge und jede
  `.m4b`-Datei ist ein Werk für sich.
- **Gemerkt** wird erst nach mehr als 2 Minuten Hören in einem Werk, kurzes
  Reinhören hinterlässt nichts. Gespeichert wird bei Pause, Stopp, beim
  Wechsel zu anderer Musik, beim Beenden und alle 15 Sekunden.
- **Fortsetzen:** Startet man das Album von vorn (Doppelklick auf das erste
  Kapitel oder das Album), geht es beim gemerkten Kapitel an der gemerkten
  Stelle weiter. Wählt man bewusst ein anderes Kapitel, spielt dieses. Beim
  Fortsetzen wird ein Stück zurückgespult: 3 Sekunden nach einer kurzen
  Pause, 10 Sekunden bis zu einer Stunde, 30 Sekunden nach längerer Pause.
- **Rückfrage:** Vorher fragt eine Leiste „Weiter bei 1:23:45?“ mit „Weiter“
  und „Von vorn“. Ohne Antwort geht es nach 5 Sekunden weiter. Abschaltbar.
- **Zurück zur vorigen Stelle:** Nach einem Sprung zu einem anderen Kapitel
  bleibt die vorige Stelle gemerkt, das Menü im Bereich „Hörwerke“ führt
  dorthin zurück.
- **Geschwindigkeit:** Läuft ein Hörwerk, steht neben den Wiedergabeknöpfen
  die Geschwindigkeit (0,25× bis 4×, die Tonhöhe bleibt). Sie wird für jedes
  Werk gemerkt. Lieder in Hörwerken laufen auf Wunsch immer in 1×. Musik
  hat ihr eigenes Tempo, siehe [oben](#langsamer-und-schneller-abspielen).
- **Kein Zufall:** Kapitel werden immer der Reihe nach gespielt, auch bei
  eingeschalteter Zufallswiedergabe.
- **Lyrics** werden für Hörwerke nicht von selbst im Netz gesucht.
- **Zu Ende gehört** (letztes Kapitel bis auf 30 Sekunden bzw. 97 %): Das
  Lesezeichen wird gelöscht, beim nächsten Mal beginnt das Werk von vorn.
- **Aufräumen:** Ein Lesezeichen, das lange nicht angefasst wurde, läuft ab:
  Podcast-Folgen nach 90 Tagen, Hörspiele nach 180, Hörbücher nach 365
  Tagen (einstellbar, auch „Nie“). Es gibt höchstens 500 offene Lesezeichen, die ältesten fallen
  zuerst weg.
- **Speicherort:** `hoerpositionen.json` im Datenordner (unter Linux
  `~/.local/share/strawberry/strawberry/`, im Portable-Modus im Ordner
  `portable`), nicht in der Datenbank, die ein installiertes Quavel
  mit Strawberry teilt. Alles bleibt auf dem Rechner, nichts geht ins Netz.
- **Einstellungen → Hörwerke:** Funktion und Rückfrage an- und abschalten,
  Fristen, Genres, Ordner und markierte Alben. Diese Einstellungen gelten nur
  auf diesem Gerät, abgeglichen werden nur die Hörpositionen selbst.

### Hörpositionen zwischen Geräten abgleichen

Optional, standardmäßig aus: **Einstellungen → Synchronisation**.

- Abgeglichen wird über einen **Ordner**, den ein anderes Programm auf allen
  Geräten gleich hält, oder über eine NAS-Freigabe. Quavel liest und schreibt nur Dateien in diesem
  Ordner (Unterordner `Strawberrytag-Sync`) und spricht mit keinem Server.
- Auf dem ersten Gerät den Ordner wählen und **Sync-Ordner einrichten**, auf
  den anderen Geräten denselben (abgeglichenen) Ordner wählen und **Diesem
  Sync-Ordner beitreten**.
- Jedes Gerät schreibt nur seine eigene Datei, deshalb entstehen keine
  Konfliktkopien. Es gewinnt die zuletzt gespeicherte Stelle.
- Abgeglichen wird beim Start, kurz nach Pause oder Stopp, wenn sich der
  Ordner ändert, alle 5 Minuten und beim Beenden.
- **Verschlüsselung (optional):** Beim Einrichten „Ende-zu-Ende mit einer
  Passphrase verschlüsseln“ wählen. Die Dateien sind dann im age-Format
  verschlüsselt, der Speicher sieht nur Datenmüll. Jedes Gerät braucht beim
  Beitreten die Passphrase einmal, danach liegt der Schlüssel im
  Schlüsselbund des Systems (ohne sicheren Schlüsselbund nur bis zum
  Beenden). **Ohne Passphrase gibt es keine Wiederherstellung.** Übernommen
  werden nur Dateien, die mit dem Schlüssel des Ordners geschrieben wurden.
  Dafür müssen alle Geräte mindestens Quavel 5.6.2 oder die Android-App 0.9.1
  haben; meldet Quavel einen fehlenden Nachweis, dieses Gerät aktualisieren.
- Einstellungen werden nicht abgeglichen: dafür den Export der Einstellungen
  nutzen.
- Die Android-App kann denselben Ordner nutzen (Sync-Symbol oben in der
  Bibliothek), auch verschlüsselt.
- Format für andere Programme: `docs/sync-format-v1.md`.

### Bewertungen und Zähler abgleichen

Optional, unter **Einstellungen → Synchronisation → Was abgeglichen wird**,
auf jedem Gerät einzeln.

- **Bewertungen:** Es gilt die neueste Bewertung aller Geräte. Bei Bewertungen
  aus der Zeit vor dem Einschalten gilt die höhere.
- **Zähler:** Gehörte und übersprungene Titel aller Geräte werden
  zusammengezählt, dazu kommt der höchste Stand aus der Zeit vor dem
  Einschalten. Zurücksetzen gilt für alle Geräte.
- **Vorschau:** Nach dem Einschalten steht dort, wie viele Titel sich ändern.
  Geändert und geschrieben wird erst nach **Abgleich starten**.
- **Gleiche Titel** werden an Tags, Länge und Dateiname erkannt, auch nach
  einer Umbenennung. Was nicht eindeutig passt, wird ausgelassen und gezählt.
- **Bewertungen anderer Geräte auch in den Dateien speichern** ist ab Werk
  aus. Nur auf einem Computer einschalten, sonst schreiben mehrere dieselben
  Dateien. In den Einstellungen der Bibliothek muss dafür das Speichern der
  Bewertungen eingeschaltet sein.
- Abgeglichene Werte gehen vor: Andere Werte aus den Dateien ersetzen sie beim
  Einlesen nicht.
- Wird der Abgleich ausgeschaltet, bleibt das bisher Geschriebene für die
  anderen Geräte erhalten.
- Ohne Verschlüsselung stehen Titelnamen, Bewertungen und Zähler lesbar im
  Ordner.

### Playlists abgleichen

Optional, am selben Ort wie Bewertungen und Zähler, mit derselben Vorschau.

- Am Computer werden die **Playlists mit Stern** abgeglichen, in der
  Android-App die Favoriten und alle eigenen Playlists. Neue Playlists anderer
  Geräte erscheinen in der Seitenleiste unter **Wiedergabelisten**.
- **Änderungen mehrerer Geräte** kommen zusammen: Hinzugefügte Titel bleiben
  alle, beim Verschieben oder Entfernen desselben Titels gilt das Letzte.
- Eine offene Playlist ändert sich ohne Unterbrechung, der laufende Titel
  spielt weiter. Rückgängig geht danach nur noch für neue Änderungen.
- **Fehlende Titel:** Was nur auf anderen Geräten liegt, steht am Computer
  nicht in der Playlist, wird aber gezählt und behält seinen Platz. Kommt die
  Datei dazu, erscheint der Titel an seiner Stelle.
- **Löschen:** Beim Löschen oder Entfernen des Sterns fragt Quavel, ob die
  Playlist **nur hier** oder **auf allen Geräten** verschwinden soll. Beides
  lässt sich in den Einstellungen unter **Synchronisation** zurückholen, nach
  dem Löschen auf allen Geräten 30 Tage lang.
- Gleichnamige Playlists mit denselben Titeln werden beim Einschalten
  zusammengelegt, andere bleiben beide.
- Nicht abgeglichen werden intelligente und dynamische Playlists, Radiosender
  und Titel von Streaming-Diensten. Solche Einträge bleiben auf dem Gerät.

### Tag-Änderungen abgleichen

Optional, am selben Ort wie Bewertungen und Zähler, auf jedem Gerät einzeln.
Übertragen werden nur die geänderten Felder, keine Musikdateien. Die Musik muss
also auf beiden Geräten liegen.

- **Angeboten** werden Änderungen, die nach dem Einschalten in Quavel
  gespeichert wurden, am Computer und am Handy. Änderungen aus anderen
  Programmen gehören nicht dazu.
- **Werkzeuge → Tag-Änderungen anderer Geräte** zeigt je Datei und Feld den
  Wert hier, den bisherigen und den neuen. Ohne Entscheidung ändert sich nichts.
- **Entscheidungen anwenden** legt die Werte am Computer in die Tag-Tabelle,
  geschrieben wird erst mit **Speichern**. In der Android-App geht es auf der
  Seite des Abgleichs, nach der Schreibfreigabe von Android.
- **Vorausgewählt** ist ein Wert nur, wenn er sicher auf den hiesigen folgt.
- **Konflikte** entstehen, wenn ein Feld auf mehreren Geräten oder mit einem
  anderen Programm geändert wurde. Die Wahl gilt dann für alle Geräte und wird
  ihnen wieder als Änderung angeboten.
- **Nicht auf diesem Gerät** (am Computer: **Nicht auf diesem Computer**) lehnt
  eine Änderung nur hier ab, **Später** lässt sie offen.
- **Zurücknehmen:** Eine übernommene Änderung ist danach wieder offen.
- **Dateinamen** werden mit abgeglichen, Ordner nicht.
- **Cover** werden nicht übertragen. Quavel zeigt nur, dass ein Cover auf einem
  anderen Gerät geändert wurde.
- Passen mehrere Dateien zu einer Änderung, wird gefragt, welche gemeint ist.
- Ohne Verschlüsselung stehen die geänderten Tags mit ihren alten Werten lesbar
  im Ordner.
- Format für andere Programme: `docs/sync-tags-format-v1.md`.

### Mit dem eigenen Server abgleichen

Titel von einem Server mit Subsonic-Schnittstelle oder von Jellyfin lassen sich
mit diesem Server abgleichen. Das ist unabhängig vom Sync-Ordner und gilt nur für
Titel vom Server. In den Einstellungen des Servers hat jeder Inhalt einen eigenen
Schalter, ab Werk sind alle aus. Jeder Schalter zeigt zuerst eine Vorschau und
wirkt nach der Bestätigung sofort. Ausschalten lässt auf beiden Seiten alles, wie
es ist.

| Inhalt | Subsonic | Jellyfin |
|---|---|---|
| Hörpositionen | ja, als Lesezeichen | ja |
| Bewertungen | ganze Sterne | auch halbe Sterne |
| Favoriten | ja | ohne Schalter, wie bisher in der eigenen Ansicht |
| Playlists | ja | ja |
| Warteschlange | ja | nein |

Nicht jeder Server kann alles, das zeigt die Vorschau.

- **Hörpositionen:** nur für Hörbücher, Hörspiele und Podcasts. Sind beide Seiten
  verschieden, gilt die später gehörte Stelle. Ist ein Hörwerk zu Ende, verschwindet
  nur das eigene Lesezeichen.
- **Bewertungen:** Titel des Servers bekommen in der Wiedergabeliste Sterne wie die
  eigenen Dateien. Kennt der Server nur ganze Sterne, bekommt er halbe aufgerundet,
  hier bleibt der genaue Wert stehen.
- **Favoriten (Subsonic):** über das Kontextmenü der Bibliothek und der
  Wiedergabeliste hinzufügen und entfernen.
- **Playlists:** Im Menü der Serverbibliothek öffnet *Playlists und Favoriten auf
  dem Server…* die Übersicht, dort lässt sich auch umbenennen und löschen. Eine
  geöffnete Playlist bleibt verbunden: Änderungen gehen nach einigen Sekunden zum
  Server, Änderungen anderer Geräte bleiben dabei erhalten. Eigene Dateien darin
  bleiben auf diesem Gerät. Wird der ganze Inhalt ersetzt oder geleert, bleibt die
  Playlist auf dem Server unverändert und die Verbindung endet. Listen anderer
  Benutzer und intelligente Listen werden als Kopie geöffnet. Eine gelöschte Playlist
  lässt sich 30 Tage lang wiederherstellen.
- **Warteschlange (Subsonic):** Hat ein anderes Gerät eine hinterlassen, erscheint
  über der Wiedergabeliste die Frage, ob es dort weitergehen soll. Von selbst wird
  nichts ersetzt.
- **Zähler:** Wie oft und wann zuletzt ein Titel des Servers gehört wurde, zeigt
  Quavel so an, wie es der Server meldet. Gibt der Server gehörte Titel selbst an
  einen Scrobbel-Dienst weiter und ist dieser auch in Quavel eingerichtet, zählen sie
  dort doppelt.

Ohne Verbindung warten Änderungen und werden später gesendet, nach dem Beenden beim
nächsten Start. Ein anderer Server oder Benutzer beginnt mit ausgeschalteten
Schaltern.

## Webradio in der Android-App

Die Android-App hat in der Bibliothek den Reiter **Radio**:

- **Sender suchen** fragt das freie Verzeichnis radio-browser.info nach Name,
  Land und Stichwort. Gesucht wird erst nach der Eingabe.
- **Eigene Adresse** nimmt die Adresse eines Datenstroms oder einer `.m3u`- oder
  `.pls`-Datei. Es geht nur mit verschlüsselter Verbindung (`https`).
- Das Herz merkt einen Sender als Favoriten. Favoriten erscheinen auch in
  Android Auto.
- Im- und Export als M3U stehen im Menü des Reiters. Eigene Adressen können
  Zugangsschlüssel enthalten, die dann lesbar in der Datei stehen.
- Ist ein eigener Server eingerichtet, stehen dessen Sender ebenfalls dort.

Weitere Einzelheiten stehen in der [Beschreibung der App](android/README.md).

## Windows

- **Installer:** Deutsch oder Englisch je nach Windows-Sprache, Installationsordner
  frei wählbar (Vorgabe `C:\Program Files\Quavel`). Ein installiertes
  Strawberry bleibt unberührt.
- Fehlen nach dem Kopieren die Dateien für AVIF- und JPEG-XL-Cover
  (`libavif.dll`, `libjxl*.dll`), sagt der Installer Schritt für Schritt, was zu
  tun ist, und bietet „Wiederholen“ an. Ohne diese Dateien startet das Programm nicht.
- **Keine Update-Prüfung:** Ab 1.2.31-tag4.1.1 fragt Quavel nicht mehr bei
  Strawberry nach Updates. Die Version 1.2.31-tag4.1.0 bietet beim Start das
  offizielle Strawberry als „Update“ an; das ist kein Update von Quavel,
  dort „Diese Version überspringen“ wählen.
- Nicht digital signiert, daher warnt Windows SmartScreen beim ersten Start des Setups.

## Portable-Modus

Liegt neben dem Programm ein Ordner namens `portable`, speichert
Quavel Einstellungen, Bibliotheks-Datenbank und Cache dort statt im
Benutzerprofil, z. B. für einen USB-Stick.

- **Linux (AppImage):** den Ordner `portable` neben die AppImage-Datei legen.
- **Windows:** den Ordner `portable` neben `strawberry.exe` legen. Die
  Einstellungen liegen dann als INI-Datei im Ordner statt in der Registry.
- Aufteilung: `portable/config` (Einstellungen), `portable/data`
  (Datenbank), `portable/cache` (Cache).
- Eine portable Kopie läuft unabhängig von einem installierten Strawberry
  oder Quavel und von portablen Kopien in anderen Ordnern, auch
  gleichzeitig. Deshalb hat sie eigene Bibliothek, Wiedergabelisten und
  Einstellungen und kann die Bibliothek der installierten Version nicht
  nutzen. Für dieselbe Musik die Musikordner in der portablen Kopie neu
  hinzufügen (Einstellungen → Bibliothek).
- Ist der Ordner nicht beschreibbar, startet das Programm normal mit dem
  Benutzerprofil.
- Nicht portabel: der Discogs-Token liegt im Schlüsselbund des jeweiligen
  Systems, er muss auf jedem Rechner neu eingetragen werden.
- Die Bibliothek speichert absolute Pfade. Liegt die Musik selbst auf dem
  Stick, muss sie auf jedem Rechner unter demselben Pfad bzw.
  Laufwerksbuchstaben erreichbar sein (unter Windows z. B. über
  Datenträgerverwaltung einen festen Laufwerksbuchstaben vergeben), sonst
  die Bibliothek neu einlesen.
- Den Ordner `portable` nicht weitergeben, er enthält persönliche
  Einstellungen.

### Import in eine portable Kopie

Eine portable Kopie kann Einstellungen, Bibliothek und Album-Cover eines
installierten Strawberry oder Quavel (gemeinsames Profil, auch
Flatpak) oder von Clementine übernehmen. Der Importer stammt aus dem Fork
Akousma von Genki (GPLv3).

- **Werkzeuge → Aus Strawberry / Clementine importieren …**, Quelle und Teile
  wählen. Quavel startet neu und importiert vor dem Öffnen der
  Bibliothek. Beim ersten Start einer leeren portablen Kopie wird der
  Import einmal angeboten.
- Kommandozeile: `--import-from=strawberry|clementine|auto`,
  `--import-items=settings,collection,covers`, mit `--import-quiet` ohne
  Oberfläche.
- Nur im Portable-Modus: Ein installiertes Quavel teilt sein Profil
  mit Strawberry, dort ist der Menüeintrag ausgeblendet und die
  Kommandozeile lehnt den Import ab. Sind Quelle und Ziel derselbe Ordner,
  dieselbe Datei oder liegt einer im anderen (auch über Verknüpfungen),
  bricht der Import ab, ohne etwas zu überschreiben.
- Gelesen wird nur aus dem echten Benutzerprofil, z. B.
  `~/.config/strawberry`, `~/.local/share/strawberry/strawberry`, unter
  Windows Registry und `%LOCALAPPDATA%\Strawberry`, bzw. `~/.config/Clementine`.
- Passwörter, Tokens und Schlüsselbund-Einträge werden nie kopiert, auch
  nicht der Discogs-Token. Nach dem Import bei den Diensten neu anmelden.
- Die bisherigen Einstellungen und die Datenbank der portablen Kopie
  werden vorher nach `portable/data/import-backup-<Datum>` gesichert.
- **Einstellungen → Verhalten → Alle Einstellungen** (auch im Menü Werkzeuge):
  Export in eine INI-Datei (ohne Passwörter) geht überall, Import und
  Zurücksetzen nur in einer portablen Kopie. Beim Import werden nur
  bekannte Gruppen übernommen. Änderungen an Servern, Benutzernamen, Proxy
  und Zertifikatsprüfung werden nur nach Bestätigung übernommen.

## Rechtliches und Hinweise

- **Lizenz:** GNU General Public License Version 3 (siehe `COPYING`), wie
  Strawberry. Ohne jede Gewährleistung (GPLv3 §§ 15–16).
- **Kein offizielles Projekt:** Quavel ist ein inoffizieller Fork und
  steht in keiner Verbindung zu Strawberry.
- **Datensicherung:** Quavel schreibt direkt in die Musikdateien. Vor
  dem Speichern eine Sicherung anlegen.
- **Zugangsdaten:** In Quavel sind keine API-Schlüssel fest eingebaut
  (das Release-Skript und der AppImage-Build brechen ab, wenn doch welche
  eingebaut würden). Den Discogs-Token trägt jeder selbst im Programm ein. Er
  wird im Schlüsselbund des Systems gespeichert (KWallet, GNOME-Schlüsselbund,
  libsecret) und nur per HTTPS an `api.discogs.com` gesendet, nie an andere
  Server, auch nicht bei Weiterleitungen. Ist kein Schlüsselbund verfügbar,
  liegt er nur verschleiert in der Einstellungsdatei; das zeigt der Dialog an.
  Entfernen: das Token-Feld leeren. Einstellungen und den Ordner `profil`
  nicht weitergeben.
- **Online-Daten:** Metadaten von MusicBrainz stehen größtenteils unter CC0,
  Discogs-Daten unterliegen den Discogs-API-Nutzungsbedingungen. Cover-Bilder
  gehören ihren Rechteinhabern und sind nur für die eigene Musiksammlung
  gedacht, nicht zur Weitergabe.

## Bauen

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DENABLE_LAYERSHELLQT=OFF
cmake --build build -j$(nproc)
./build/strawberry
```

Bringt die Distribution nur KDSingleApplication 1.0 mit, wird ≥ 1.1.0 selbst gebaut
(`-DCMAKE_PREFIX_PATH=$HOME/.local` nach eigenem Build).

Tests: `cmake --build build --target tagformatparser_test tagtableeditor_test tagsourcesearch_test tagactions_test tagreader_test`

Release zum Testen (eigenes Profil, ohne Installation):
`dist/scripts/strawberrytag_build_release.sh` → `../release/quavel-starten.sh`
