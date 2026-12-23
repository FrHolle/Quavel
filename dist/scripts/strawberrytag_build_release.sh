#!/bin/bash
# Builds a Strawberrytag release into a self-contained directory which can be started without installing,
# with its own settings and collection, so an installed Strawberry is not changed.
# Usage: dist/scripts/strawberrytag_build_release.sh [output directory, default: ../release]

set -euo pipefail

SRC="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$(realpath -m "${1:-$SRC/../release}")"
BUILD="$SRC/build/release"
PREFIX="$OUT/strawberrytag"

SOURCE_URL="https://github.com/FrHolle/Tonwerk"

# No API credentials are ever compiled into a release: all of them are forced empty, even if set in an earlier CMake cache.
# Personal credentials (like a Discogs token) are only entered by each user in the program and stay in their own settings.
API_CREDENTIALS=(ACOUSTID_API_KEY LASTFM_API_KEY LASTFM_SHARED_SECRET LISTENBRAINZ_CLIENT_ID LISTENBRAINZ_CLIENT_SECRET
  OPENTIDAL_CLIENT_ID OPENTIDAL_CLIENT_SECRET SPOTIFY_CLIENT_ID SPOTIFY_CLIENT_SECRET GENIUS_CLIENT_ID GENIUS_CLIENT_SECRET
  DISCOGS_CLIENT_ID DISCOGS_CLIENT_SECRET TIDAL_CLIENT_ID API_CREDENTIALS_ENCRYPTION_KEY)
EMPTY_CREDENTIALS=()
for var in "${API_CREDENTIALS[@]}"; do
  EMPTY_CREDENTIALS+=("-D$var=")
done

# With all credentials empty, CMake would use an existing src/apicredentials.h instead, which can hold credentials, for example from a source tarball.
if [ -e "$SRC/src/apicredentials.h" ]; then
  echo "Error: $SRC/src/apicredentials.h exists, it would be compiled into the release instead of empty credentials, remove it first." >&2
  exit 1
fi

cmake -S "$SRC" -B "$BUILD" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCREATE_SOURCE_API_CREDENTIALS=OFF \
  -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DCMAKE_PREFIX_PATH="$HOME/.local" \
  -DCMAKE_INSTALL_RPATH='$ORIGIN/../lib' \
  -DENABLE_LAYERSHELLQT=OFF \
  "${EMPTY_CREDENTIALS[@]}"

# Stop unless the header generated in the build directory is used and defines no credential, only its include guard.
CREDENTIALS_HEADER="$BUILD/apicredentials/apicredentials.h"
if [ ! -f "$CREDENTIALS_HEADER" ] || [ -e "$SRC/src/apicredentials.h" ]; then
  echo "Error: $CREDENTIALS_HEADER was not generated, other API credentials could be compiled into the release, aborting." >&2
  exit 1
fi
if grep -E '^[[:space:]]*#[[:space:]]*define[[:space:]]' "$CREDENTIALS_HEADER" | grep -vqE '^[[:space:]]*#[[:space:]]*define[[:space:]]+APICREDENTIALS_H_IN[[:space:]]*$'; then
  echo "Error: API credentials would be compiled into the release, aborting." >&2
  exit 1
fi

cmake --build "$BUILD" --parallel "$(nproc)"
rm -rf "$PREFIX"
cmake --install "$BUILD"

# KDSingleApplication is not new enough in some distributions, it's copied when it's built locally.
mkdir -p "$PREFIX/lib"
if compgen -G "$HOME/.local/lib/libkdsingleapplication-qt6.so*" > /dev/null; then
  cp -a "$HOME"/.local/lib/libkdsingleapplication-qt6.so* "$PREFIX/lib/"
fi

cat > "$OUT/strawberrytag-starten.sh" << 'EOF'
#!/bin/bash
# Starts Strawberrytag with its own settings, collection and cache in the directory "profil" next to this script.
# An installed Strawberry must be closed first, otherwise this only brings the running Strawberry to the front.
DIR="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
export XDG_CONFIG_HOME="$DIR/profil/config"
export XDG_DATA_HOME="$DIR/profil/data"
export XDG_CACHE_HOME="$DIR/profil/cache"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
export LD_LIBRARY_PATH="$DIR/strawberrytag/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$DIR/strawberrytag/bin/strawberry" "$@"
EOF
chmod +x "$OUT/strawberrytag-starten.sh"

cat > "$OUT/LIESMICH.txt" << EOF
Strawberrytag $(git -C "$SRC" describe --always --dirty) – gebaut am $(date '+%d.%m.%Y %H:%M')

Starten:  ./strawberrytag-starten.sh

- Eigene Einstellungen und eigene Bibliothek im Ordner "profil",
  das installierte Strawberry und seine Datenbank bleiben unverändert.
- Ein laufendes installiertes Strawberry vorher beenden, sonst wird nur
  dieses in den Vordergrund geholt.
- Tag-Tabelle: Rechtsklick in Bibliothek oder Playlist -> "In Tag-Tabelle bearbeiten …".
- Discogs: den eigenen persönlichen Token im Programm eintragen. Er wird im
  Schlüsselbund des Systems gespeichert (KWallet, GNOME-Schlüsselbund) und bleibt
  dort auch nach dem Löschen des Ordners "profil". Ohne Schlüsselbund liegt er nur
  verschleiert im Ordner "profil", das zeigt das Programm dann an. Entfernen: das
  Token-Feld leeren. Den Ordner "profil" nicht weitergeben.
- Vor dem Speichern von Tags eine Sicherung der Musikdateien anlegen.

Lizenz: GNU General Public License Version 3, siehe COPYING. Ohne jede Gewährleistung.
Strawberrytag ist ein inoffizieller Fork von Strawberry
(https://github.com/strawberrymusicplayer/strawberry) und steht in keiner
Verbindung zu Strawberry oder Mp3tag.
KDSingleApplication: MIT-Lizenz, siehe LICENSES/KDSingleApplication-MIT.txt.

Quellcode: $SOURCE_URL
Stand: Commit $(git -C "$SRC" rev-parse HEAD)
EOF

cp "$SRC/COPYING" "$OUT/COPYING"
mkdir -p "$OUT/LICENSES"
KDSA_LICENSE="$(find "$SRC/../kdsingleapplication/LICENSES" -iname 'MIT*' 2>/dev/null | head -n 1)"
if [ -n "$KDSA_LICENSE" ]; then
  cp "$KDSA_LICENSE" "$OUT/LICENSES/KDSingleApplication-MIT.txt"
else
  echo "Warning: KDSingleApplication license not found, add LICENSES/KDSingleApplication-MIT.txt by hand." >&2
fi

# The profile holds personal settings and tokens, it never belongs in a release package.
echo "Note: pack the release without the \"profil\" directory, e.g. tar --exclude=profil ..."

echo "Release: $OUT"
