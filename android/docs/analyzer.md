# Analyzer im Cover

Der Analyzer liegt am unteren Rand des Covers im Vollbild-Player, sonst ist die Ebene durchsichtig.
Unter „Darstellung“ in den Einstellungen stehen „Aus“, Balken (Vorgabe) und die Arten vom Desktop zur Wahl.

## Arten

| Art | Darstellung | Anders als am Desktop |
|---|---|---|
| Balken | 28 helle Balken | nur auf Android |
| Blöcke | Säulen aus Blöcken, die nachleuchten | 32 Säulen mit 12 Blöcken |
| Boom | Balken mit Spitzen, die immer schneller fallen | 40 Balken |
| Turbine | wie Boom, von der Mitte nach oben und unten | 40 Balken |
| Spektrogramm | läuft durch, neueste Töne rechts, Tiefen unten | leise Stellen sind durchsichtig, das Bild zeigt gut 4 Sekunden |
| WaveRubber | die Tonwelle | kräftigere Linie mit dunklem Rand |
| Regenbogen mit Katze, mit Komet | sechs Farbbänder hinter einer Figur | eigene, selbst gezeichnete Figuren, kein Hintergrund |

## Was die Anzeige zeigt

Die Anzeige ist eine Auswertung des laufenden Tons, keine Zufallsanimation.

- Balken, Blöcke, Boom, Turbine, Spektrogramm und Regenbogen rechnen eine FFT über 4096 Abtastwerte
  (Hann-Fenster) des zu Mono gemischten Signals, vor dem Angleichen der Lautstärke.
- Die Frequenzbänder reichen von 50 Hz bis 16 kHz in gleichen Tonabständen, der Desktop teilt meist
  gleichmäßig nach Hertz.
- WaveRubber zeigt die Tonwelle ohne Frequenzberechnung.
- Beim Regenbogen folgen die Bänder dem Ton, nur die Figur bewegt sich in festem Takt.

Für die Darstellung sind hohe Töne um 3 dB je Oktave angehoben, und die Ausschläge steigen und fallen
geglättet. Die Anzeige ist damit kein Messgerät.

## Verhalten

- Farben aus der Moodbar gibt es nicht, Blöcke, Boom, Turbine und WaveRubber nehmen die Farbe aus dem Cover auf.
- Beim runden Cover dreht sich die Anzeige nicht mit: Balken und Boom stehen auf dem Rand der Scheibe,
  die anderen Arten etwas weiter oben.
- Bei Pause klingt die Anzeige aus, bei „Animationen entfernen“ in den Systemeinstellungen gibt es keine.

## Im Widget

Die Widgets mit Titel und Knöpfen zeigen immer Boom, das Widget nur mit Analyzer die Art aus den Einstellungen; eine andere
Auswahl gilt dort nach dem Verlassen der App. Gezeichnet wird mit demselben Code wie im Cover. Widgets haben keine eigene
Zeichenfläche: Die App zeichnet etwa 15 Bilder in der Sekunde und schickt sie an den Launcher, mit höchstens zwei Pixeln je dp.
Gerechnet wird nur, solange

- ein solches Widget platziert ist,
- Musik läuft (danach klingt die Anzeige aus),
- der Bildschirm an und nicht gesperrt ist,
- die App nicht selbst im Vordergrund steht und
- „Animationen entfernen“ aus ist.

Ob eine andere App oder eine andere Seite des Startbildschirms das Widget verdeckt, teilt Android nicht mit.

## Technik

Die Töne kommen aus der eigenen Wiedergabe, ohne zusätzliche Berechtigung: `AnalyzerSink` liest an der
Tonausgabe mit, die Anzeige nimmt davon die gerade hörbare Stelle, auch bei anderer Geschwindigkeit.
Mitgelesen und gerechnet wird nur, solange das Cover oder ein Widget mit Analyzer zu sehen sein kann.

Code unter `app/src/main/java/strawberrytag/android/`: `analyzer/`, `ui/AnalyzerOverlay.kt`,
`ui/AnalyzerDrawing.kt`, `widget/WidgetAnalyzer.kt`.
