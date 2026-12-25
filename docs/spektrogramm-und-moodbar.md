# Spektrogramm und Moodbar lesen

Beide zeigen, welche Tonhöhen wann wie laut sind, aber auf verschiedene Weise:

| | Spektrogramm | Moodbar |
|---|---|---|
| Wo | Analyzer im Hauptfenster und im Miniplayer | Fortschrittsleiste, Spalte der Wiedergabeliste |
| Zeigt | die letzten Sekunden, läuft mit | das ganze Lied auf einmal |
| Frequenzen | 256 Bänder, von unten nach oben | drei Bereiche, als Farbe gemischt |
| Feste Skala | ja, für Frequenz und Pegel | nein, jedes Lied wird für sich angepasst |
| Gut für | Bass, Höhen, Einsätze, Tempo im Groben | Aufbau eines Lieds |

Die Oberfläche nennt die Moodbar auf Deutsch „Stimmungsbarometer“.
Einschalten: Rechtsklick auf den Analyzer → **Spektrogramm**.

## Spektrogramm

Neue Töne erscheinen rechts und wandern nach links. Tiefe Töne stehen unten,
hohe oben, die Farbe zeigt den Pegel.

![Skala für Frequenz und Pegel](spektrogramm-skala.svg)

### Höhe: die Frequenz

Jede Pixelzeile steht für ein festes Band von 86 Hz (bei 44,1 kHz) oder 94 Hz
(bei 48 kHz). Die Skala ist linear, jede Oktave braucht also doppelt so viel
Platz wie die darunter. Das Bild wird **nicht** auf die Höhe des Analyzers
gestreckt: Ist er niedrig, fehlen die hohen Töne.

| Höhe des Analyzers | zeigt bei 44,1 kHz | zeigt bei 48 kHz |
|---|---|---|
| 36 Pixel (kleinste Höhe im Hauptfenster) | bis 3,0 kHz | bis 3,3 kHz |
| 60 Pixel | bis 5,1 kHz | bis 5,5 kHz |
| 100 Pixel | bis 8,5 kHz | bis 9,3 kHz |
| 200 Pixel | bis 17,1 kHz | bis 18,7 kHz |
| ab 257 Pixel | alles (22 kHz) | alles (24 kHz) |

Für das ganze Spektrum eignet sich deshalb der Miniplayer, groß gezogen. Gemeint
sind Pixel der Oberfläche; bei einer Skalierung von 200 % sind es doppelt so
viele Bildschirmpixel. Ist der Analyzer höher als 257 Pixel, bleibt der Rest
oben leer.

### Farbe: der Pegel

Ohne die Farben der Moodbar gehört zu jeder Farbe ein fester Pegel. Die Werte
gelten für einen reinen Ton, 0 dB ist die Vollaussteuerung.

| Farbe | Pegel im Band |
|---|---|
| Hintergrund | unter −50 dB |
| Grün, nach oben hin dunkler | −50 bis −40 dB |
| Hellgrün bis Gelbgrün | −40 bis −31 dB |
| Gelb bis Orange | −31 bis −27 dB |
| Rot | über −27 dB |

- Dunkelgrün ist also **lauter** als das kräftige Grün am unteren Ende.
- Rot heißt nicht übersteuert, sondern nur laut in diesem Band.
- Gemessen wird vor ReplayGain, Equalizer und Lautstärkeregler. Zwei Lieder
  lassen sich deshalb vergleichen, so wie sie in der Datei stehen.

### Breite: die Zeit

Je Bild kommt eine Spalte von einem Pixel dazu. Die Bildwiederholrate (Rechtsklick auf
den Analyzer) bestimmt also, wie weit das Bild zurückreicht:

| Einstellung | Spalten je Sekunde | 500 Pixel zeigen etwa |
|---|---|---|
| Niedrig (20 fps) | 20 | 25 s |
| Mittel (25 fps) | 25 | 20 s |
| Hoch (30 fps) | 30 | 17 s |
| Sehr hoch (60 fps) | 62 | 8 s |

Jede Spalte wertet nur rund 12 ms Ton aus. Bei 25 fps bleiben dazwischen etwa
28 ms unberücksichtigt, sehr kurze Klänge können fehlen. Für genaues Hinsehen
ist „Sehr hoch“ am besten.

### Mit den Farben der Moodbar

**Farben des Stimmungsbarometers** im selben Menü färbt das Spektrogramm nach
der Moodbar an der aktuellen Stelle. Dann bedeuten:

- **Höhe:** wie oben die Frequenz
- **Helligkeit:** der Pegel, leise Stellen verlaufen in den Hintergrund, laute
  werden heller
- **Farbton:** die Klangfarbe der ganzen Spalte, er wechselt weich mit dem Lied

Man sieht so Abschnitte und Einzelheiten zugleich: Wechselt der Farbton,
beginnt oft ein neuer Teil. Dafür fällt die feste Pegelskala weg. Für Vergleiche
von Pegeln schaltet man die Farben besser aus.

### Typische Muster

| Muster | Meist |
|---|---|
| Kurze Säulen ganz unten, regelmäßig | Bassdrum |
| Senkrechte Striche über viele Zeilen | Schläge wie Snare, Klatschen |
| Kurze Striche nur weit oben | Becken, Hi-Hat, Zischlaute |
| Mehrere waagerechte Linien in gleichem Abstand | ein gehaltener Ton mit Obertönen |
| Wellige Linien | Vibrato, Gesang |
| Scharfe Kante oben, darüber nichts | Höhen abgeschnitten, oft durch verlustbehaftete Kompression |

Die scharfe Kante ist nur ein Hinweis: Auch alte oder dumpfe Aufnahmen haben
wenig Höhen, und unter 200 Pixeln Höhe ist der Bereich gar nicht zu sehen.

Sehr laute Töne ziehen einen senkrechten Schleier über benachbarte Zeilen. Der
kommt von der Auswertung und ist nicht in der Musik.

## Moodbar

Zehnmal je Sekunde wird die Lautstärke in drei Bereichen gemessen und als Rot,
Grün und Blau gemischt. Das ganze Lied wird zu 1000 Farben zusammengefasst, bei
vier Minuten steht jede für etwa eine Viertelsekunde.

| Farbanteil | Bereich bei 44,1 kHz | Typisch |
|---|---|---|
| Rot | bis etwa 1,4 kHz | Bass, Bassdrum, Grundtöne |
| Grün | etwa 1,4 bis 3,1 kHz | Präsenz von Stimme und Gitarre |
| Blau | ab etwa 3,1 kHz | Becken, Zischlaute, Obertöne |

Die Tabelle erklärt, **woraus** die Farbe entsteht. Zum Ablesen taugt sie nicht:

- Jeder der drei Anteile wird für jedes Lied auf dessen eigenen Bereich
  gestreckt. Ein leises Lied kann so kräftig aussehen wie ein lautes.
- Jeder Stil, auch „Normal“, verteilt die Farbtöne danach je Lied neu. Rot in
  der Anzeige muss also nicht Bass heißen.
- Zwei Lieder lassen sich deshalb nicht nach ihrer Farbe vergleichen.

Gleiche Farben **innerhalb** eines Lieds bedeuten dagegen ähnlichen Klang.
Strophe und Refrain, Pausen, ein Break oder ein ruhiger Schluss sind gut zu
erkennen, und man kann gezielt dorthin springen.

Eine Moodbar gibt es nur für lokale Dateien, nicht für Streams und nicht für
Titel aus einem CUE-Sheet. Stil und das Speichern als `.mood`-Datei stehen in
den Einstellungen unter **Stimmungsbarometer**.

## Was Musiker daraus lesen können

| Frage | Möglich? | Womit |
|---|---|---|
| Aufbau, Einsätze, Pausen | ja | Moodbar, Spektrogramm |
| Tempo | grob von Hand | Spektrogramm, genauer: **Tempo schätzen** |
| Taktart | nein | die Schläge sind zu sehen, die Eins muss man hören |
| Einzelne Töne, Akkorde, Tonart | nein | dafür sind die Bänder zu breit |

### Tempo von Hand

Den Abstand von einer Säule der Bassdrum zur nächsten in Pixeln messen, am
besten über acht Schläge, und teilen:

> BPM = 60 × Spalten je Sekunde × Schläge ÷ Pixel

Beispiel: „Mittel“ (25 Spalten), acht Schläge auf 100 Pixeln:
60 × 25 × 8 ÷ 100 = 120 BPM. Das bleibt eine Schätzung, weil die Bilder
nicht ganz gleichmäßig kommen und nicht jeder Schlag eine Bassdrum hat. Genauer
ist [Tempo schätzen](../STRAWBERRYTAG.md#tempo-schätzen-alt7) in der Tag-Tabelle, dort
gibt es auch das Mitklopfen.

### Warum keine Töne

Ein Band ist 86 Hz breit. Um den Kammerton (440 Hz) liegen Halbtöne nur etwa
26 Hz auseinander, drei bis vier Halbtöne fallen also in dieselbe Zeile. Erst ab
etwa 1,5 kHz liegen benachbarte Halbtöne ein Band auseinander, dort klingen aber
überwiegend Obertöne.
