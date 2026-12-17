#!/usr/bin/env python3
# Adds the German translations of the Strawberrytag strings to src/translations/strawberry_de_DE.ts,
# without reformatting the file like lupdate does, so the diff stays small.
# Usage: lupdate -locations none -no-obsolete src/tagtable src/transcoder/transcoder.cpp src/collection/collectionview.cpp src/core/mainwindow.cpp src/import src/core/settingstransfer.cpp src/main.cpp src/core/commandlineoptions.cpp src/settings/behavioursettingspage.cpp src/settings/behavioursettingspage.ui src/widgets/miniplayer.cpp src/widgets/miniplayerlyrics.cpp -ts /tmp/new.ts
#        python3 dist/scripts/strawberrytag_translations_de.py /tmp/new.ts

import sys
import re
import xml.etree.ElementTree as ET
from html import escape

TS_FILE = 'src/translations/strawberry_de_DE.ts'

# The contexts of the Strawberrytag code, all their strings are added.
OWN_CONTEXTS = {'PlayerImporter', 'ImportDialog', 'ClementineSmartPlaylist', 'SettingsTransfer', 'TagTableModel', 'TagTableEditor', 'TagTableFilterModel', 'TagConverterDialog', 'ExtendedTagsDialog', 'TagSourceDialog', 'TagSourceSearch', 'TagActions', 'TagActionEditDialog', 'TagActionsDialog', 'MiniPlayer', 'MiniPlayerLyrics'}
# Strings of Strawberrytag in shared contexts.
SHARED_STRINGS = {
  'Transcoder': {'Could not copy all tags to %1: %2',
                 'These fields can\'t be saved in %1: %2'},
  'QObject': {'<keep>', '<blank>',
              '%1 settings exported to %2, %3 passwords and logins left out.',
              'All settings were reset to the defaults.',
              '%1 settings imported from %2.',
              'These connection settings were not imported, the current ones were kept: %1. Import the file in Strawberrytag to review and accept them.',
              'These parts of the file are unknown to this version of Strawberrytag and were not imported: %1',
              'The previous settings were backed up to %1.',
              'Import options',
              'Import from strawberry, clementine or auto before starting, Strawberrytag must not be running',
              'Comma separated list of settings, collection, covers or all (the default)',
              'Import without asking and exit, for installers',
              'Settings options',
              'Export the settings to a file, without passwords and logins, and exit',
              'Back up the settings, replace them with an exported file and exit, Strawberrytag must not be running',
              'Back up the settings, reset them to the defaults and exit, Strawberrytag must not be running'},
  'CollectionView': {'Edit in tag table...'},
  'TranscoderOptionsMP3': {'0 is the best quality and the largest file, 9.99 the worst quality and the smallest file.', 'Smaller file', 'Better quality'},
  'MainWindow': {'Mini player', 'Edit in tag table...', '&Import from Strawberry / Clementine...', 'All settings', '&Export settings...', '&Import settings...', '&Reset all settings to defaults...'},
  'BehaviourSettingsPage': {'All settings', 'Export settings...', 'Import settings...', 'Reset all settings to defaults...',
                            'Export saves all settings to a file, without passwords and logins. Import and reset only work in a portable copy of Strawberrytag, they back up the current settings first and restart it; the collection, playlists, album covers and saved passwords are not changed.'},
}

DE = {
  # Shared
  '<keep>': '<beibehalten>',
  '<blank>': '<leer>',
  'Edit in tag table...': 'In Tag-Tabelle bearbeiten …',
  # Fields
  'Filename': 'Dateiname',
  'Title': 'Titel',
  'Artist': 'Interpret',
  'Album': 'Album',
  'Album artist': 'Album-Interpret',
  'Track': 'Titel-Nr.',
  'Disc': 'CD-Nr.',
  'Year': 'Jahr',
  'Genre': 'Genre',
  'Composer': 'Komponist',
  'Performer': 'Besetzung',
  'Grouping': 'Sortierung',
  'Comment': 'Kommentar',
  'Lyrics': 'Songtexte',
  'Cover': 'Cover',
  'Length': 'Länge',
  'Bit rate': 'Bitrate',
  'Sample rate': 'Abtastrate',
  'File type': 'Dateityp',
  'Path': 'Pfad',
  'Extension': 'Erweiterung',
  'Text': 'Text',
  'Synced': 'Synchronisiert',
  'Embedded': 'Eingebettet',
  'Edit %1': '%1 bearbeiten',
  # Extended tags
  'Add field...': 'Feld hinzufügen...',
  'Remove field': 'Feld entfernen',
  'Extended tags': 'Erweiterte Tags',
  'Field': 'Feld',
  'Value': 'Wert',
  'Multiple values of a field are separated by %1. Embedded covers and synchronized lyrics are not shown here, they are kept.':
    'Mehrere Werte eines Feldes werden durch %1 getrennt. Eingebettete Cover und synchronisierte Songtexte werden hier nicht angezeigt, sie bleiben erhalten.',
  'Reading tags...': 'Tags werden gelesen...',
  'Cancel': 'Abbrechen',
  '%1 files selected': '%1 Dateien ausgewählt',
  'Could not read: %1': 'Konnte nicht gelesen werden: %1',
  'Add field': 'Feld hinzufügen',
  'Field name (any name can be entered):': 'Feldname (beliebiger Name möglich):',
  'Writing tags...': 'Tags werden geschrieben...',
  'Could not write the tags of these files:': 'Die Tags dieser Dateien konnten nicht geschrieben werden:',
  'These fields are not supported by the tag format of some files and were not saved: %1':
    'Diese Felder werden vom Tag-Format einiger Dateien nicht unterstützt und wurden nicht gespeichert: %1',
  # Transcoder
  'Could not copy all tags to %1: %2': 'Es konnten nicht alle Tags nach %1 kopiert werden: %2',
  "These fields can't be saved in %1: %2": 'Diese Felder können in %1 nicht gespeichert werden: %2',
  # Converters
  'Converter: Filename - Tag': 'Konverter: Dateiname - Tag',
  'Converter: Tag - Filename': 'Konverter: Tag - Dateiname',
  'Converter: Tag - Tag': 'Konverter: Tag - Tag',
  'Field:': 'Feld:',
  'Format string:': 'Formatstring:',
  'Placeholders: %1': 'Platzhalter: %1',
  '%dummy% ignores a part of the file name, "/" matches directories like %artist%/%album%/%title%.':
    '%dummy% überspringt einen Teil des Dateinamens, "/" greift auf Ordner zu, z. B. %artist%/%album%/%title%.',
  '%track2%, %track3% and %track4% are zero-padded to two, three or four digits, %disc2% to two digits, %% is a percent sign.':
    '%track2%, %track3% und %track4% werden zwei-, drei- bzw. vierstellig mit führenden Nullen ausgegeben, %disc2% zweistellig, %% ist ein Prozentzeichen.',
  'Similar characters (꞉ ？ ∕)': 'Ähnliche Zeichen (꞉ ？ ∕)',
  'Simple characters (- instead of : and /, ? is dropped)': 'Einfache Zeichen (- statt : und /, ? entfällt)',
  'Underscores (_)': 'Unterstriche (_)',
  'Replace special characters with:': 'Sonderzeichen ersetzen durch:',
  'Older car radios and simple MP3 players may not display the similar characters, use the simple characters for them. The selection is also used for file names edited in the tag table.': 'Ältere Autoradios und einfache MP3-Player können die ähnlichen Zeichen evtl. nicht anzeigen, dafür gibt es die einfachen Zeichen. Die Auswahl gilt auch für Dateinamen, die in der Tag-Tabelle bearbeitet werden.',
  'Old': 'Alt',
  'New': 'Neu',
  '(no match)': '(keine Übereinstimmung)',
  'The format string needs at least one known placeholder like %title%.': 'Der Formatstring braucht mindestens einen bekannten Platzhalter wie %title%.',
  'Enter a format string.': 'Bitte einen Formatstring eingeben.',
  '%1 of %2 files will be changed.': '%1 von %2 Dateien werden geändert.',
  # Tag table
  'Tag table': 'Tag-Tabelle',
  'Save': 'Speichern',
  'Undo': 'Rückgängig',
  'Redo': 'Wiederherstellen',
  'Reload': 'Neu laden',
  'Filename - Tag...': 'Dateiname - Tag...',
  'Tag - Filename...': 'Tag - Dateiname...',
  'Tag - Tag...': 'Tag - Tag...',
  'Converters': 'Konverter',
  'Extended tags...': 'Erweiterte Tags...',
  'Lyrics...': 'Songtexte …',
  'Cover and details...': 'Cover und Details...',
  'Columns': 'Spalten',
  'Close': 'Schließen',
  'Apply to selected files': 'Auf ausgewählte Dateien anwenden',
  'Applies the fields which were changed above to all selected files, press Save to write them.':
    'Überträgt die oben geänderten Felder auf alle ausgewählten Dateien, mit Speichern werden sie geschrieben.',
  'The tag table has unsaved changes. Save them before opening other files?':
    'Die Tag-Tabelle hat ungespeicherte Änderungen. Vor dem Öffnen anderer Dateien speichern?',
  "The same file name can't be set for several files, use the converter Tag - Filename instead.":
    'Derselbe Dateiname kann nicht für mehrere Dateien gesetzt werden, bitte den Konverter Tag - Dateiname verwenden.',
  'No embedded cover': 'Kein eingebettetes Cover',
  '%1 of %2 selected files have an embedded cover': '%1 von %2 ausgewählten Dateien haben ein eingebettetes Cover',
  'The tag table has unsaved changes. They need to be saved before editing the extended tags. Save them now?':
    'Die Tag-Tabelle hat ungespeicherte Änderungen. Sie müssen vor dem Bearbeiten der erweiterten Tags gespeichert werden. Jetzt speichern?',
  'The tag table has unsaved changes. They need to be saved before editing the lyrics. Save them now?':
    'Die Tag-Tabelle hat ungespeicherte Änderungen. Sie müssen vor dem Bearbeiten der Songtexte gespeichert werden. Jetzt speichern?',
  'The tag table has unsaved changes. They need to be saved before editing the cover. Save them now?':
    'Die Tag-Tabelle hat ungespeicherte Änderungen. Sie müssen vor dem Bearbeiten des Covers gespeichert werden. Jetzt speichern?',
  'The tag table has unsaved changes. They need to be saved before searching online. Save them now?':
    'Die Tag-Tabelle hat ungespeicherte Änderungen. Sie müssen vor der Online-Suche gespeichert werden. Jetzt speichern?',
  'Discard the unsaved changes and read the files again?': 'Ungespeicherte Änderungen verwerfen und die Dateien neu einlesen?',
  "The file %1 can't be renamed to %2, the file exists already.": 'Die Datei %1 kann nicht in %2 umbenannt werden, die Datei existiert bereits.',
  'Could not rename %1 to %2': '%1 konnte nicht in %2 umbenannt werden',
  'The tag table has unsaved changes. Discard them?': 'Die Tag-Tabelle hat ungespeicherte Änderungen. Verwerfen?',
  'Could not write metadata to %1: %2': 'Metadaten konnten nicht nach %1 geschrieben werden: %2',
  # Online tag sources
  'Tag sources': 'Tag-Quellen',
  'Online tag sources...': 'Online-Tag-Quellen...',
  'Source:': 'Quelle:',
  'Artist:': 'Interpret:',
  'Album:': 'Album:',
  'Search': 'Suchen',
  'Searching...': 'Suche läuft...',
  'Release': 'Veröffentlichung',
  'Country': 'Land',
  'Format': 'Format',
  'Tracks': 'Titel',
  'Label': 'Label',
  'Loading the tracks...': 'Titel werden geladen...',
  'File': 'Datei',
  'Fields to apply:': 'Zu übernehmende Felder:',
  'Apply the cover': 'Cover übernehmen',
  'Embed the cover in the files': 'Cover in die Dateien einbetten',
  'Save the cover as cover.jpg in the album directory': 'Cover als cover.jpg im Albumordner speichern',
  'Move up': 'Nach oben',
  'Move down': 'Nach unten',
  'Match by track number': 'Nach Titelnummer zuordnen',
  'Match in order': 'Der Reihe nach zuordnen',
  'Match by length': 'Nach Länge zuordnen',
  'Double click or right click a line to choose its file or track, or drag a file onto another track to swap their files.':
    'Doppelklick oder Rechtsklick auf eine Zeile, um ihre Datei oder ihren Titel zu wählen, oder eine Datei auf einen anderen Titel ziehen, um die Dateien zu tauschen.',
  'Match by title': 'Nach Titel zuordnen',
  'Assigns each file the track whose title is the title of the file or is contained in its file name, the other files get no track.':
    'Ordnet jeder Datei den Titel zu, der ihrem Titel-Tag entspricht oder in ihrem Dateinamen vorkommt, die anderen Dateien bekommen keinen Titel.',
  'Matched by title:': 'Nach Titel zugeordnet:',
  'File for this track': 'Datei für diesen Titel',
  'No file': 'Keine Datei',
  'Track for this file': 'Titel für diese Datei',
  'No track': 'Kein Titel',
  'Tracks of:': 'Titel von:',
  'All discs': 'Alle CDs',
  'Disc %1': 'CD %1',
  'Swaps the file of the selected line with the line above, also with a track without a file.':
    'Tauscht die Datei der ausgewählten Zeile mit der Zeile darüber, auch mit einem Titel ohne Datei.',
  'Swaps the file of the selected line with the line below, also with a track without a file.':
    'Tauscht die Datei der ausgewählten Zeile mit der Zeile darunter, auch mit einem Titel ohne Datei.',
  'Assigns each file the track with the same disc and track number.': 'Ordnet jeder Datei den Titel mit derselben CD- und Titelnummer zu.',
  'Assigns the files sorted by file name to the shown tracks in order.': 'Ordnet die nach Dateinamen sortierten Dateien der Reihe nach den angezeigten Titeln zu.',
  'Assigns the files to the shown tracks with the closest lengths.': 'Ordnet die Dateien den angezeigten Titeln mit der ähnlichsten Länge zu.',
  'Only the tracks of this disc are shown and assigned, for example when only the files of the second disc are selected.':
    'Nur die Titel dieser CD werden angezeigt und zugeordnet, zum Beispiel wenn nur die Dateien der zweiten CD ausgewählt sind.',
  'The selected files belong to disc %1, only its tracks are shown.': 'Die ausgewählten Dateien gehören zu CD %1, nur deren Titel werden angezeigt.',
  'Select a release first.': 'Bitte zuerst eine Veröffentlichung auswählen.',
  'Matched by track number:': 'Nach Titelnummer zugeordnet:',
  'Matched in order:': 'Der Reihe nach zugeordnet:',
  'Matched by length:': 'Nach Länge zugeordnet:',
  '%1 of %2 files have a track.': '%1 von %2 Dateien haben einen Titel.',
  'The files without a track are not changed.': 'Dateien ohne Titel werden nicht geändert.',
  'Enter an artist, an album or a title.': 'Bitte einen Interpreten, ein Album oder einen Titel eingeben.',
  'Title:': 'Titel:',
  'optional': 'optional',
  'Finds the releases containing a track with this title, for example when the release has more tracks than files are selected.':
    'Findet die Veröffentlichungen mit einem Titel dieses Namens, zum Beispiel wenn die Veröffentlichung mehr Titel hat, als Dateien ausgewählt sind.',
  'Found track': 'Gefundener Titel',
  'The file got the found track "%1".': 'Die Datei hat den gefundenen Titel „%1“ bekommen.',
  'The track with the searched title': 'Der Titel mit dem gesuchten Namen',
  'No releases found.': 'Keine Veröffentlichungen gefunden.',
  '%1 releases found.': '%1 Veröffentlichungen gefunden.',
  'Search failed: %1': 'Suche fehlgeschlagen: %1',
  'The token is stored in the system keyring.': 'Der Token wird im Schlüsselbund des Systems gespeichert.',
  'The Discogs token could not be read from the keyring: %1': 'Der Discogs-Token konnte nicht aus dem Schlüsselbund gelesen werden: %1',
  'The Discogs token could not be saved in the keyring: %1': 'Der Discogs-Token konnte nicht im Schlüsselbund gespeichert werden: %1',
  'No system keyring is available, so the Discogs token is only stored obfuscated in the settings file, not securely.': 'Kein Schlüsselbund des Systems verfügbar, der Discogs-Token wird daher nur verschleiert in der Einstellungsdatei gespeichert, nicht sicher.',
  'No system keyring is available, the token is stored obfuscated in the settings file.': 'Kein Schlüsselbund des Systems verfügbar, der Token wird verschleiert in der Einstellungsdatei gespeichert.',
  '%1 is not an image file which can be used, it must be a regular file of at most %2 MB.': '%1 ist keine verwendbare Bilddatei, es muss eine normale Datei mit höchstens %2 MB sein.',
  'Select a release.': 'Bitte eine Veröffentlichung auswählen.',
  'A Discogs personal access token is needed, it can be created on discogs.com under Settings - Developers.':
    'Ein persönlicher Discogs-Zugangstoken wird benötigt, er kann auf discogs.com unter Settings - Developers erstellt werden.',
  'Discogs token:': 'Discogs-Token:',
  'Loading the cover...': 'Cover wird geladen...',
  'Could not load the cover: %1': 'Cover konnte nicht geladen werden: %1',
  'Could not save the cover to %1': 'Cover konnte nicht nach %1 gespeichert werden',
  'Could not embed the cover in %1: %2': 'Cover konnte nicht in %1 eingebettet werden: %2',
  'The tags were applied to the tag table, press Save to write them to the files.':
    'Die Tags wurden in die Tag-Tabelle übernommen, mit Speichern werden sie in die Dateien geschrieben.',
  'No cover': 'Kein Cover',
  'Apply': 'Übernehmen',
  # Actions and export
  'Actions...': 'Aktionen...',
  'Quick action...': 'Schnellaktion...',
  'Actions': 'Aktionen',
  'Quick action': 'Schnellaktion',
  'Export as CSV...': 'Als CSV exportieren...',
  'Export as HTML...': 'Als HTML exportieren...',
  'Export': 'Export',
  'Export as CSV': 'Als CSV exportieren',
  'Export as HTML': 'Als HTML exportieren',
  'CSV, separated by semicolons (*.csv)': 'CSV, durch Semikolon getrennt (*.csv)',
  'CSV, separated by commas (*.csv)': 'CSV, durch Komma getrennt (*.csv)',
  'Tab separated (*.tsv *.txt)': 'Tabulator-getrennt (*.tsv *.txt)',
  'HTML (*.html *.htm)': 'HTML (*.html *.htm)',
  'Could not write %1: %2': '%1 konnte nicht geschrieben werden: %2',
  'Replace': 'Ersetzen',
  'Replace with regular expression': 'Ersetzen mit regulärem Ausdruck',
  'Case conversion': 'Groß-/Kleinschreibung',
  'Format value': 'Wert formatieren',
  'Remove field': 'Feld entfernen',
  'Remove extra whitespace': 'Überflüssige Leerzeichen entfernen',
  'lower case': 'kleinschreibung',
  'UPPER CASE': 'GROSSSCHREIBUNG',
  'First letter upper case': 'Erster Buchstabe groß',
  'Sentence case': 'Satzanfang groß',
  'Title Case (Each Word)': 'Jedes Wort Groß',
  'all fields': 'allen Feldern',
  'Replace "%1" with "%2" in %3': '„%1“ durch „%2“ ersetzen in %3',
  'Replace regular expression "%1" with "%2" in %3': 'Regulären Ausdruck „%1“ durch „%2“ ersetzen in %3',
  '%1: %2': '%1: %2',
  'Format %1 as "%2"': '%1 formatieren als „%2“',
  'Remove %1': '%1 entfernen',
  'Remove extra whitespace in %1': 'Überflüssige Leerzeichen entfernen in %1',
  'Artist: "feat." for featuring': 'Interpret: „feat.“ für Gastmusiker',
  'Clean up: whitespace and title case': 'Aufräumen: Leerzeichen und Groß-/Kleinschreibung',
  'Underscores to spaces': 'Unterstriche zu Leerzeichen',
  'Search:': 'Suchen:',
  'Replace with:': 'Ersetzen durch:',
  'Case sensitive': 'Groß-/Kleinschreibung beachten',
  'Case:': 'Schreibweise:',
  'Action': 'Aktion',
  'All text fields': 'Alle Textfelder',
  'Action:': 'Aktion:',
  'The regular expression is not valid: %1': 'Der reguläre Ausdruck ist ungültig: %1',
  'Groups in brackets can be used in the replacement as $1 or \\1.': 'Gruppen in Klammern können in der Ersetzung als $1 oder \\1 verwendet werden.',
  'Placeholders like %artist%, %title% and %track2% can be used.': 'Platzhalter wie %artist%, %title% und %track2% können verwendet werden.',
  'Select the field to format.': 'Bitte das zu formatierende Feld auswählen.',
  'Select the field to remove.': 'Bitte das zu entfernende Feld auswählen.',
  'Action groups (the checked groups are run in this order):': 'Aktionsgruppen (die angehakten Gruppen werden in dieser Reihenfolge ausgeführt):',
  'Actions of the group:': 'Aktionen der Gruppe:',
  'New...': 'Neu...',
  'Rename...': 'Umbenennen...',
  'Delete': 'Löschen',
  'Add...': 'Hinzufügen...',
  'Edit...': 'Bearbeiten...',
  'Run checked groups': 'Angehakte Gruppen ausführen',
  'New action group': 'Neue Aktionsgruppe',
  'Name:': 'Name:',
  'Rename action group': 'Aktionsgruppe umbenennen',
  'Delete the action group "%1"?': 'Aktionsgruppe „%1“ löschen?',
  '%1 values in %2 of %3 files will be changed.': '%1 Werte in %2 von %3 Dateien werden geändert.',
}

# Numerus forms: (singular, plural).
DE_NUMERUS = {
  'Edit %n file(s)': ('%n Datei bearbeiten', '%n Dateien bearbeiten'),
  '%n file(s)': ('%n Datei', '%n Dateien'),
  '%n of them not shown': ('%n davon nicht angezeigt', '%n davon nicht angezeigt'),
  '%n selected': ('%n ausgewählt', '%n ausgewählt'),
  '%n modified, not saved yet': ('%n geändert, noch nicht gespeichert', '%n geändert, noch nicht gespeichert'),
  'Apply to %n file(s)': ('Auf %n Datei anwenden', 'Auf %n Dateien anwenden'),
  '%n file(s) exported to %1': ('%n Datei exportiert nach %1', '%n Dateien exportiert nach %1'),
  'Check the action groups to run on %n file(s).': ('Die Aktionsgruppen anhaken, die auf %n Datei ausgeführt werden sollen.', 'Die Aktionsgruppen anhaken, die auf %n Dateien ausgeführt werden sollen.'),
}


# MP3 quality in the transcoder options
DE.update({
  '0 is the best quality and the largest file, 9.99 the worst quality and the smallest file.': '0 ist die beste Qualität und die größte Datei, 9,99 die schlechteste Qualität und die kleinste Datei.',
  'Smaller file': 'Kleinere Datei',
  'Better quality': 'Bessere Qualität',
})

# Checks for incomplete tags in the tag table
DE.update({
  'Incomplete tags': 'Lückenhafte Tags',
  'Shows only the files found by at least one of the selected checks.': 'Zeigt nur die Dateien, auf die mindestens eine der gewählten Prüfungen zutrifft.',
  'Show all files': 'Alle Dateien anzeigen',
  'Check again': 'Erneut prüfen',
  'Edited files stay in the table until the files are checked again.': 'Bearbeitete Dateien bleiben in der Tabelle, bis erneut geprüft wird.',
  '%1 of %2 files shown: %3': '%1 von %2 Dateien angezeigt: %3',
  'Without title': 'Ohne Titel',
  'Without artist': 'Ohne Interpret',
  'Without album': 'Ohne Album',
  'Without track number': 'Ohne Titelnummer',
  'Without year': 'Ohne Jahr',
  'Without genre': 'Ohne Genre',
  'Without embedded cover': 'Ohne eingebettetes Cover',
  'Cover files in the album folder are not taken into account.': 'Cover-Dateien im Albumordner werden nicht berücksichtigt.',
  'Title is the file name': 'Titel = Dateiname',
  'Underscores in title or artist': 'Unterstriche im Titel oder Interpreten',
  'Underscores in file name': 'Unterstriche im Dateinamen',
  'Underscores can be intended, for example as replacement for characters which are not allowed in file names.': 'Unterstriche können gewollt sein, zum Beispiel als Ersatz für Zeichen, die in Dateinamen nicht erlaubt sind.',
})

# Import from Strawberry / Clementine and the settings export, import and reset, from Akousma.
DE.update({
  # ImportDialog
  '&Settings': '&Einstellungen',
  '&Collection (songs, play counts, ratings and playlists)': '&Sammlung (Titel, Wiedergabezähler, Bewertungen und Wiedergabelisten)',
  '&Album covers cache': '&Album-Cover-Zwischenspeicher',
  'Import from Strawberry / Clementine': 'Aus Strawberry / Clementine importieren',
  'Welcome to this portable copy of Strawberrytag. It found the settings and music collection of an installed music player on this computer. Do you want to import them into the portable copy?':
    'Willkommen in dieser portablen Kopie von Strawberrytag. Sie hat die Einstellungen und die Musiksammlung eines installierten Musikspielers auf diesem Computer gefunden. Sollen sie in die portable Kopie importiert werden?',
  'This portable copy of Strawberrytag can copy the settings, the music collection and the album covers of an installed Strawberry, Strawberrytag or Clementine on this computer into its portable folder. Passwords and logins are not copied.':
    'Diese portable Kopie von Strawberrytag kann die Einstellungen, die Musiksammlung und die Album-Cover eines installierten Strawberry, Strawberrytag oder Clementine auf diesem Computer in ihren portablen Ordner kopieren. Passwörter und Anmeldungen werden nicht kopiert.',
  'Import &from:': 'Importieren &aus:',
  'Import': 'Importieren',
  '&Import': '&Importieren',
  '&Not now': '&Nicht jetzt',
  'No Strawberry or Clementine installation was found': 'Keine Installation von Strawberry oder Clementine gefunden',
  "The selected parts replace Strawberrytag's current settings and collection. They are backed up to %1 first.": 'Die ausgewählten Teile ersetzen die aktuellen Einstellungen und die Sammlung von Strawberrytag. Diese werden vorher nach %1 gesichert.',
  'Strawberrytag restarts to do the import.': 'Strawberrytag startet für den Import neu.',
  'Settings: %1': 'Einstellungen: %1',
  'not found': 'nicht gefunden',
  'Collection: %1': 'Sammlung: %1',
  'Album covers: %1': 'Album-Cover: %1',
  '&Library (songs, play counts, ratings and playlists)': '&Bibliothek (Titel, Wiedergabezähler, Bewertungen und Wiedergabelisten)',
  'Strawberrytag has to restart to import from %1. Restart Strawberrytag now?': 'Strawberrytag muss für den Import aus %1 neu starten. Strawberrytag jetzt neu starten?',
  '&Restart now': 'Jetzt &neu starten',
  '&Later': '&Später',
  'The import from %1 is done the next time Strawberrytag starts.': 'Der Import aus %1 erfolgt beim nächsten Start von Strawberrytag.',
  'The import from %1 is finished.': 'Der Import aus %1 ist abgeschlossen.',
  'The import from %1 did not finish.': 'Der Import aus %1 wurde nicht abgeschlossen.',
  'Errors': 'Fehler',
  'Imported': 'Importiert',
  'Skipped': 'Ausgelassen',
  'Dropped from smart playlists': 'Aus intelligenten Wiedergabelisten entfernt',
  # ClementineSmartPlaylist
  'Score': 'Punktzahl',
  'Unknown field %1': 'Unbekanntes Feld %1',
  'The smart playlist "%1" could not be read.': 'Die intelligente Wiedergabeliste „%1“ konnte nicht gelesen werden.',
  'Smart playlist "%1": dropped the condition "%2", Strawberrytag has no %3 field.': 'Intelligente Wiedergabeliste „%1“: Bedingung „%2“ entfernt, Strawberrytag hat kein Feld %3.',
  'Smart playlist "%1": dropped the condition "%2", Strawberrytag doesn\'t support this comparison for %3.': 'Intelligente Wiedergabeliste „%1“: Bedingung „%2“ entfernt, Strawberrytag unterstützt diesen Vergleich für %3 nicht.',
  'Smart playlist "%1" was not imported: none of its conditions exist in Strawberrytag.': 'Intelligente Wiedergabeliste „%1“ wurde nicht importiert: keine ihrer Bedingungen gibt es in Strawberrytag.',
  'Smart playlist "%1": sorted by %2 instead of %3, Strawberrytag has no %3 field.': 'Intelligente Wiedergabeliste „%1“: nach %2 statt %3 sortiert, Strawberrytag hat kein Feld %3.',
  # PlayerImporter
  'Importing from Strawberry or Clementine only works in a portable copy of Strawberrytag, with a folder named "%1" next to the program. An installed Strawberrytag uses the same settings and collection as Strawberry.':
    'Der Import aus Strawberry oder Clementine funktioniert nur in einer portablen Kopie von Strawberrytag, mit einem Ordner „%1“ neben dem Programm. Ein installiertes Strawberrytag nutzt dieselben Einstellungen und dieselbe Sammlung wie Strawberry.',
  'The settings of %1 are the settings of this Strawberrytag (%2), nothing was imported.': 'Die Einstellungen von %1 sind die Einstellungen dieses Strawberrytag (%2), es wurde nichts importiert.',
  "%1 reads from %2, which is or contains this Strawberrytag's %3, nothing was imported.": '%1 liest aus %2, das gleich %3 dieses Strawberrytag ist oder es enthält, es wurde nichts importiert.',
  'Could not create the backup directory %1.': 'Der Sicherungsordner %1 konnte nicht angelegt werden.',
  'Could not write the settings backup to %1.': 'Die Sicherung der Einstellungen konnte nicht nach %1 geschrieben werden.',
  'Could not back up the collection database %1.': 'Die Sammlungsdatenbank %1 konnte nicht gesichert werden.',
  'There is nothing to import from %1.': 'Aus %1 gibt es nichts zu importieren.',
  'The previous Strawberrytag settings and collection were backed up to %1.': 'Die bisherigen Einstellungen und die Sammlung von Strawberrytag wurden nach %1 gesichert.',
  'Could not read the Strawberry settings from %1.': 'Die Strawberry-Einstellungen aus %1 konnten nicht gelesen werden.',
  'Could not write the Strawberrytag settings to %1.': 'Die Strawberrytag-Einstellungen konnten nicht nach %1 geschrieben werden.',
  'Imported %1 settings from %2, including the smart playlists and the settings of the streaming services.': '%1 Einstellungen aus %2 importiert, einschließlich der intelligenten Wiedergabelisten und der Einstellungen der Streaming-Dienste.',
  "Changed %1 paths in the settings from Strawberry's directories to Strawberrytag's.": '%1 Pfade in den Einstellungen von den Ordnern von Strawberry auf die von Strawberrytag geändert.',
  '%1 saved passwords and login tokens in the settings (%2): passwords are not imported, log in again.': '%1 gespeicherte Passwörter und Anmelde-Tokens in den Einstellungen (%2): Passwörter werden nicht importiert, bitte erneut anmelden.',
  'Passwords Strawberry kept in the system keyring: passwords are not imported, enter them again in the settings.': 'Passwörter, die Strawberry im Schlüsselbund des Systems hat: Passwörter werden nicht importiert, bitte in den Einstellungen erneut eingeben.',
  'Could not read the Clementine settings from %1.': 'Die Clementine-Einstellungen aus %1 konnten nicht gelesen werden.',
  'The network proxy password: passwords are not imported.': 'Das Passwort des Netzwerk-Proxys: Passwörter werden nicht importiert.',
  'Imported %1 settings from %2.': '%1 Einstellungen aus %2 importiert.',
  'Clementine settings without an equivalent in Strawberrytag: appearance, equalizer, transcoder, global search and the other settings listed in the documentation.': 'Clementine-Einstellungen ohne Entsprechung in Strawberrytag: Erscheinungsbild, Equalizer, Umwandler, globale Suche und die übrigen in der Dokumentation genannten Einstellungen.',
  'Subsonic: imported the server and the user name.': 'Subsonic: Server und Benutzername importiert.',
  'Plex: imported the server, log in again in the Plex settings.': 'Plex: Server importiert, bitte in den Plex-Einstellungen erneut anmelden.',
  "Last.fm login: Clementine's session key only works with Clementine's Last.fm API key. Log in again under Settings > Scrobbler.": 'Last.fm-Anmeldung: Der Sitzungsschlüssel von Clementine funktioniert nur mit dem Last.fm-API-Schlüssel von Clementine. Bitte unter Einstellungen > Scrobbler erneut anmelden.',
  'Subsonic password: passwords are not imported, enter it again in the Subsonic settings.': 'Subsonic-Passwort: Passwörter werden nicht importiert, bitte in den Subsonic-Einstellungen erneut eingeben.',
  'Plex login: login tokens are not imported, log in again in the Plex settings.': 'Plex-Anmeldung: Anmelde-Tokens werden nicht importiert, bitte in den Plex-Einstellungen erneut anmelden.',
  "Clementine services Strawberrytag doesn't have: %1. Their accounts, settings and libraries are not imported.": 'Clementine-Dienste, die Strawberrytag nicht hat: %1. Deren Konten, Einstellungen und Bibliotheken werden nicht importiert.',
  'Imported %1 smart playlists.': '%1 intelligente Wiedergabelisten importiert.',
  'Smart playlist "%1": unknown type "%2".': 'Intelligente Wiedergabeliste „%1“: unbekannter Typ „%2“.',
  'Could not write the smart playlists to %1.': 'Die intelligenten Wiedergabelisten konnten nicht nach %1 geschrieben werden.',
  'Imported %1 of %2 smart playlists.': '%1 von %2 intelligenten Wiedergabelisten importiert.',
  'Could not replace the collection database %1.': 'Die Sammlungsdatenbank %1 konnte nicht ersetzt werden.',
  'Could not write the collection database %1.': 'Die Sammlungsdatenbank %1 konnte nicht geschrieben werden.',
  'Could not create the directory for the collection database %1.': 'Der Ordner für die Sammlungsdatenbank %1 konnte nicht angelegt werden.',
  '%1 is not a Strawberry collection database.': '%1 ist keine Sammlungsdatenbank von Strawberry.',
  'The Strawberry collection database has schema version %1, which is newer than the version %2 this Strawberrytag supports. Update Strawberrytag and import again.': 'Die Sammlungsdatenbank von Strawberry hat die Schemaversion %1, die neuer ist als die von diesem Strawberrytag unterstützte Version %2. Bitte Strawberrytag aktualisieren und erneut importieren.',
  'Could not copy the Strawberry collection database %1.': 'Die Sammlungsdatenbank %1 von Strawberry konnte nicht kopiert werden.',
  'Could not open the Strawberry collection database %1: %2': 'Die Sammlungsdatenbank %1 von Strawberry konnte nicht geöffnet werden: %2',
  'The copy of the Strawberry collection database %1 is damaged.': 'Die Kopie der Sammlungsdatenbank %1 von Strawberry ist beschädigt.',
  'Could not open the copied collection database: %1': 'Die kopierte Sammlungsdatenbank konnte nicht geöffnet werden: %1',
  'Imported the Strawberry collection with %1 songs and %2 playlists, including play counts, ratings and the collection folders.': 'Die Strawberry-Sammlung mit %1 Titeln und %2 Wiedergabelisten importiert, einschließlich Wiedergabezählern, Bewertungen und der Sammlungsordner.',
  "Pointed %1 album covers in the collection to Strawberrytag's cover cache.": '%1 Album-Cover in der Sammlung auf den Cover-Zwischenspeicher von Strawberrytag umgestellt.',
  'The dynamic smart playlist of the playlist "%1", it is imported as a normal playlist.': 'Die dynamische intelligente Wiedergabeliste der Wiedergabeliste „%1“, sie wird als normale Wiedergabeliste importiert.',
  'The playlist is imported as a normal playlist.': 'Die Wiedergabeliste wird als normale Wiedergabeliste importiert.',
  "Converted %1 Subsonic playlist entries to Strawberrytag's Subsonic addresses.": '%1 Subsonic-Einträge in Wiedergabelisten auf die Subsonic-Adressen von Strawberrytag umgestellt.',
  '%1 is not a Clementine collection database.': '%1 ist keine Sammlungsdatenbank von Clementine.',
  'unknown service': 'unbekannter Dienst',
  'Kept the playlist entries of internet radio streams and podcast episodes with plain web addresses as streams: %1.': 'Einträge von Internetradio-Streams und Podcast-Folgen mit einfachen Webadressen als Streams behalten: %1.',
  "Playlist entries from internet services Strawberrytag can't play or with different addresses (re-add them from Strawberrytag's own Plex, SomaFM or Radio-Browser views where they exist): %1.": 'Einträge von Internetdiensten, die Strawberrytag nicht abspielen kann oder die andere Adressen haben (wo vorhanden, über die Plex-, SomaFM- oder Radio-Browser-Ansicht von Strawberrytag neu hinzufügen): %1.',
  'Could not open the Clementine collection database %1: %2': 'Die Sammlungsdatenbank %1 von Clementine konnte nicht geöffnet werden: %2',
  'Could not create the collection database: %1': 'Die Sammlungsdatenbank konnte nicht angelegt werden: %1',
  'Imported the Clementine library with %1 songs, %2 playlists and %3 playlist entries, including play counts, ratings and the library folders.': 'Die Clementine-Bibliothek mit %1 Titeln, %2 Wiedergabelisten und %3 Einträgen importiert, einschließlich Wiedergabezählern, Bewertungen und der Bibliotheksordner.',
  'Converted the album covers of %1 songs and playlist entries.': 'Die Album-Cover von %1 Titeln und Einträgen umgewandelt.',
  'Could not create the directory %1.': 'Der Ordner %1 konnte nicht angelegt werden.',
  'The album cover directory %1 is a link or outside of %2, it was not copied.': 'Der Album-Cover-Ordner %1 ist eine Verknüpfung oder liegt außerhalb von %2, er wurde nicht kopiert.',
  'Copied %1 album covers from %2.': '%1 Album-Cover aus %2 kopiert.',
  '%1 files in the album cover directories of %2 are links or larger than %3 MB, they were not copied.': '%1 Dateien in den Album-Cover-Ordnern von %2 sind Verknüpfungen oder größer als %3 MB, sie wurden nicht kopiert.',
  'No Strawberry or Clementine settings or collection were found.': 'Es wurden keine Einstellungen oder Sammlung von Strawberry oder Clementine gefunden.',
  'Unknown player "%1", use strawberry, clementine or auto.': 'Unbekannter Spieler „%1“, bitte strawberry, clementine oder auto verwenden.',
  'No %1 settings or collection were found.': 'Es wurden keine Einstellungen oder Sammlung von %1 gefunden.',
  # QObject, main.cpp and the command line
  '%1 settings exported to %2, %3 passwords and logins left out.': '%1 Einstellungen nach %2 exportiert, %3 Passwörter und Anmeldungen ausgelassen.',
  'All settings were reset to the defaults.': 'Alle Einstellungen wurden auf die Standardwerte zurückgesetzt.',
  '%1 settings imported from %2.': '%1 Einstellungen aus %2 importiert.',
  'These connection settings were not imported, the current ones were kept: %1. Import the file in Strawberrytag to review and accept them.': 'Diese Verbindungseinstellungen wurden nicht importiert, die aktuellen wurden behalten: %1. Die Datei in Strawberrytag importieren, um sie zu prüfen und zu übernehmen.',
  'These parts of the file are unknown to this version of Strawberrytag and were not imported: %1': 'Diese Teile der Datei kennt diese Version von Strawberrytag nicht, sie wurden nicht importiert: %1',
  'The previous settings were backed up to %1.': 'Die bisherigen Einstellungen wurden nach %1 gesichert.',
  'Import options': 'Import-Optionen',
  'Import from strawberry, clementine or auto before starting, Strawberrytag must not be running': 'Vor dem Start aus strawberry, clementine oder auto importieren, Strawberrytag darf nicht laufen',
  'Comma separated list of settings, collection, covers or all (the default)': 'Kommagetrennte Liste aus settings, collection, covers oder all (Standard)',
  'Import without asking and exit, for installers': 'Ohne Rückfrage importieren und beenden, für Installationsprogramme',
  'Settings options': 'Einstellungs-Optionen',
  'Export the settings to a file, without passwords and logins, and exit': 'Die Einstellungen ohne Passwörter und Anmeldungen in eine Datei exportieren und beenden',
  'Back up the settings, replace them with an exported file and exit, Strawberrytag must not be running': 'Die Einstellungen sichern, durch eine exportierte Datei ersetzen und beenden, Strawberrytag darf nicht laufen',
  'Back up the settings, reset them to the defaults and exit, Strawberrytag must not be running': 'Die Einstellungen sichern, auf die Standardwerte zurücksetzen und beenden, Strawberrytag darf nicht laufen',
  # MainWindow and BehaviourSettingsPage
  '&Import from Strawberry / Clementine...': 'Aus Strawberry / Clementine &importieren …',
  'All settings': 'Alle Einstellungen',
  '&Export settings...': 'Einstellungen &exportieren …',
  '&Import settings...': 'Einstellungen &importieren …',
  '&Reset all settings to defaults...': 'Alle Einstellungen auf Standard &zurücksetzen …',
  'Export settings...': 'Einstellungen exportieren …',
  'Import settings...': 'Einstellungen importieren …',
  'Reset all settings to defaults...': 'Alle Einstellungen auf Standard zurücksetzen …',
  'Export saves all settings to a file, without passwords and logins. Import and reset only work in a portable copy of Strawberrytag, they back up the current settings first and restart it; the collection, playlists, album covers and saved passwords are not changed.':
    'Der Export speichert alle Einstellungen ohne Passwörter und Anmeldungen in eine Datei. Import und Zurücksetzen funktionieren nur in einer portablen Kopie von Strawberrytag, sie sichern vorher die aktuellen Einstellungen und starten neu; Sammlung, Wiedergabelisten, Album-Cover und gespeicherte Passwörter bleiben unverändert.',
  # SettingsTransfer
  'Importing and resetting all settings only works in a portable copy of Strawberrytag, with a folder named "%1" next to the program. An installed Strawberrytag uses the same settings as Strawberry. Exporting the settings works everywhere.':
    'Import und Zurücksetzen aller Einstellungen funktionieren nur in einer portablen Kopie von Strawberrytag, mit einem Ordner „%1“ neben dem Programm. Ein installiertes Strawberrytag nutzt dieselben Einstellungen wie Strawberry. Der Export der Einstellungen funktioniert überall.',
  '(not set)': '(nicht gesetzt)',
  '(%1 value)': '(%1-Wert)',
  '(empty)': '(leer)',
  '%1: %2 → %3': '%1: %2 → %3',
  'No file name given.': 'Kein Dateiname angegeben.',
  'Could not create the folder %1.': 'Der Ordner %1 konnte nicht angelegt werden.',
  'Could not replace %1.': '%1 konnte nicht ersetzt werden.',
  'Could not write %1.': '%1 konnte nicht geschrieben werden.',
  '%1 does not exist.': '%1 existiert nicht.',
  '%1 is too large for a settings export.': '%1 ist zu groß für einen Einstellungsexport.',
  '%1 could not be read.': '%1 konnte nicht gelesen werden.',
  '%1 is not a Strawberrytag settings export.': '%1 ist kein Einstellungsexport von Strawberrytag.',
  "%1 was exported by a newer Strawberrytag, it can't be imported.": '%1 wurde von einem neueren Strawberrytag exportiert und kann nicht importiert werden.',
  'Could not write the settings.': 'Die Einstellungen konnten nicht geschrieben werden.',
  'Reset all settings': 'Alle Einstellungen zurücksetzen',
  'Import settings': 'Einstellungen importieren',
  'The settings from %1 were imported.': 'Die Einstellungen aus %1 wurden importiert.',
  'These connection settings were not imported, the current ones were kept: %1': 'Diese Verbindungseinstellungen wurden nicht importiert, die aktuellen wurden behalten: %1',
  'The settings were not changed.': 'Die Einstellungen wurden nicht geändert.',
  'Strawberrytag has to restart for this. Restart Strawberrytag now?': 'Strawberrytag muss dafür neu starten. Strawberrytag jetzt neu starten?',
  'This is done the next time Strawberrytag starts.': 'Das erfolgt beim nächsten Start von Strawberrytag.',
  'Export settings': 'Einstellungen exportieren',
  'Strawberrytag settings (*.ini)': 'Strawberrytag-Einstellungen (*.ini)',
  '%1 settings were exported to %2.': '%1 Einstellungen wurden nach %2 exportiert.',
  'Passwords and logins are not in the file, they stay in the keyring and in this installation.': 'Passwörter und Anmeldungen sind nicht in der Datei, sie bleiben im Schlüsselbund und in dieser Installation.',
  'Replace the current settings with the settings in %1 (exported from Strawberrytag %2)?': 'Die aktuellen Einstellungen durch die Einstellungen in %1 ersetzen (exportiert aus Strawberrytag %2)?',
  'The current settings are backed up first. The collection, playlists, album covers and saved passwords are not changed.': 'Die aktuellen Einstellungen werden vorher gesichert. Sammlung, Wiedergabelisten, Album-Cover und gespeicherte Passwörter bleiben unverändert.',
  'These parts of the file are unknown to this version of Strawberrytag and are not imported: %1': 'Diese Teile der Datei kennt diese Version von Strawberrytag nicht, sie werden nicht importiert: %1',
  'The file changes how Strawberrytag connects to servers and logs in.': 'Die Datei ändert, wie sich Strawberrytag mit Servern verbindet und anmeldet.',
  'Your saved passwords and logins would be sent to the servers in the file. Only import these changes if you trust the file and know the servers:': 'Ihre gespeicherten Passwörter und Anmeldungen würden an die Server in der Datei gesendet. Diese Änderungen nur importieren, wenn Sie der Datei vertrauen und die Server kennen:',
  'If you keep your connection settings, everything else in the file is imported.': 'Wenn Sie Ihre Verbindungseinstellungen behalten, wird alles andere aus der Datei importiert.',
  '&Keep my connection settings': 'Meine Verbindungseinstellungen &behalten',
  '&Import the connection settings too': 'Die Verbindungseinstellungen auch &importieren',
  'The settings are imported when Strawberrytag starts again.': 'Die Einstellungen werden beim nächsten Start von Strawberrytag importiert.',
  'Reset all settings to the defaults?': 'Alle Einstellungen auf die Standardwerte zurücksetzen?',
  "All settings, including the layout, are set back to Strawberrytag's defaults. The current settings are backed up first.": 'Alle Einstellungen, auch die Anordnung, werden auf die Standardwerte von Strawberrytag zurückgesetzt. Die aktuellen Einstellungen werden vorher gesichert.',
  'The collection, playlists, smart playlists, album covers and saved passwords and logins are not changed.': 'Sammlung, Wiedergabelisten, intelligente Wiedergabelisten, Album-Cover sowie gespeicherte Passwörter und Anmeldungen bleiben unverändert.',
  'Export my current settings first': 'Meine aktuellen Einstellungen vorher exportieren',
  'The settings were not reset.': 'Die Einstellungen wurden nicht zurückgesetzt.',
  'Your current settings were exported to %1.': 'Ihre aktuellen Einstellungen wurden nach %1 exportiert.',
  'The settings are reset when Strawberrytag starts again.': 'Die Einstellungen werden beim nächsten Start von Strawberrytag zurückgesetzt.',
  # Mini player
  'Mini player': 'Miniplayer',
  'Show main window': 'Hauptfenster anzeigen',
  'Show cover': 'Cover anzeigen',
  'Show title': 'Titel anzeigen',
  'Show artist': 'Interpret anzeigen',
  'Show album': 'Album anzeigen',
  'Show playback buttons': 'Wiedergabeknöpfe anzeigen',
  'Show analyzer': 'Analyzer anzeigen',
  'Always on top': 'Immer im Vordergrund',
  'Show when the main window is minimized': 'Anzeigen, wenn das Hauptfenster minimiert ist',
  'Opacity': 'Deckkraft',
  '%1 %': '%1 %',
  'Close mini player': 'Miniplayer schließen',
  'Not playing': 'Keine Wiedergabe',
  'Analyzer position': 'Position des Analyzers',
  'Round cover spinning like a CD': 'Rundes Cover, dreht sich wie eine CD',
  'Beside the other elements': 'Neben den anderen Anzeigen',
  'Below the other elements': 'Unter den anderen Anzeigen',
  'Background': 'Hintergrund',
  'Opaque': 'Deckend',
  'Semi-transparent': 'Halbtransparent',
  'Transparent': 'Transparent',
  'Show lyrics instead of the cover': 'Songtext statt Cover anzeigen',
  'Click to show the lyrics': 'Klicken, um den Songtext anzuzeigen',
  'Click to show the cover': 'Klicken, um das Cover anzuzeigen',
  'No lyrics': 'Kein Songtext',
})

def xml_escape(text):
  return escape(text, quote=False).replace('"', '&quot;').replace("'", '&apos;')


def main():
  new_ts = ET.parse(sys.argv[1]).getroot()
  ts = open(TS_FILE, encoding='utf-8').read()
  missing = []

  for context in new_ts.findall('context'):
    name = context.find('name').text
    if name not in OWN_CONTEXTS and name not in SHARED_STRINGS:
      continue
    messages = []
    for message in context.findall('message'):
      source = message.find('source').text
      if name in SHARED_STRINGS and source not in SHARED_STRINGS[name]:
        continue
      numerus = message.get('numerus') == 'yes'
      if numerus:
        if source not in DE_NUMERUS:
          missing.append((name, source))
          continue
        forms = ''.join(f'\n        <numerusform>{xml_escape(f)}</numerusform>' for f in DE_NUMERUS[source])
        messages.append(f'    <message numerus="yes">\n      <source>{xml_escape(source)}</source>\n      <translation>{forms}\n      </translation>\n    </message>\n')
      else:
        if source not in DE:
          missing.append((name, source))
          continue
        messages.append(f'    <message>\n      <source>{xml_escape(source)}</source>\n      <translation>{xml_escape(DE[source])}</translation>\n    </message>\n')

    context_match = re.search(r'  <context>\n    <name>' + re.escape(name) + r'</name>\n(.*?)  </context>\n', ts, re.S)
    if context_match:
      body = context_match.group(1)
      new_messages = [m for m in messages if re.search(r'<source>(.*?)</source>', m).group(0) not in body]
      if not new_messages:
        continue
      insert_at = context_match.end() - len('  </context>\n')
      ts = ts[:insert_at] + ''.join(new_messages) + ts[insert_at:]
    elif messages:
      block = f'  <context>\n    <name>{name}</name>\n' + ''.join(messages) + '  </context>\n'
      insert_at = ts.rindex('</TS>')
      ts = ts[:insert_at] + block + ts[insert_at:]

  open(TS_FILE, 'w', encoding='utf-8').write(ts)

  if missing:
    print('Missing translations:')
    for name, source in missing:
      print(f'  {name}: {source!r}')
    sys.exit(1)


if __name__ == '__main__':
  main()
