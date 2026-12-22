#!/bin/bash
# I pacchetti .deb di Sol DAW.
# Per la famiglia (15/12: "per me, mio figlio e mio cugino, metti tutto"):
#   sol-daw          il programma (con Sol Voice e la voce dell'apertura), le voci di Piper, l'icona e il lanciatore
#   sol-daw-library  i campioni scaricati e i preset (i 127 kit), in /opt/sol-daw/library
#   Prima si compila (cmake --build build), poi:  packaging/linux/make-deb.sh  →  build/packages/*.deb
# Per tutti (il sito): solo il programma, senza Sol Voice, voci, campioni scaricati né FFmpeg
#   cmake -B build-public -DCMAKE_BUILD_TYPE=Release -DSOL_PERSONAL_VOICE=OFF && cmake --build build-public
#   packaging/linux/make-deb.sh public  →  build-public/packages/sol-daw_<versione>_amd64.deb
# Si installano con doppio clic, o con: sudo apt install ./sol-daw_<versione>_amd64.deb
set -euo pipefail
umask 022 # file 644 e cartelle 755 nel pacchetto

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
WHAT=${1:-all} # all, app, library o public
PUBLIC=0
[ "$WHAT" = public ] && PUBLIC=1
BUILD="$ROOT/build"
[ $PUBLIC = 1 ] && BUILD="$ROOT/build-public"
OUT="$BUILD/packages"
APP="$BUILD/SolDaw_artefacts/Release/Sol DAW"
MUSIC="$HOME/Musica/Sol DAW"
VERSION=$(sed -n 's/^project(SOL_DAW VERSION \([0-9.]*\)).*/\1/p' "$ROOT/CMakeLists.txt")
MAINTAINER=${SOL_MAINTAINER:-"Neon <neon.music.distribution@gmail.com>"}

if [ ! -s "$APP" ] || [ "$(stat -c %s "$APP")" -lt 5000000 ]; then
    echo "Manca Sol DAW compilato (o è vuoto): prima cmake --build $(basename "$BUILD")" >&2
    exit 1
fi

# Il pacchetto pubblico non deve avere Sol Voice dentro (va compilato con -DSOL_PERSONAL_VOICE=OFF)
if [ $PUBLIC = 1 ] && grep -q "SOL_PERSONAL_VOICE:BOOL=ON" "$BUILD/CMakeCache.txt"; then
    echo "build-public ha Sol Voice accesa: ricompila con -DSOL_PERSONAL_VOICE=OFF" >&2
    exit 1
fi

mkdir -p "$OUT"

make_app() {
    local stage="$OUT/stage-app"
    rm -rf "$stage"
    mkdir -p "$stage/DEBIAN" "$stage/opt/sol-daw" "$stage/usr/bin" "$stage/usr/share/applications"

    install -m 755 "$APP" "$stage/opt/sol-daw/sol-daw"
    strip --strip-unneeded "$stage/opt/sol-daw/sol-daw"
    ln -s /opt/sol-daw/sol-daw "$stage/usr/bin/sol-daw"
    install -D -m 644 "$ROOT/LICENSE" "$stage/usr/share/doc/sol-daw/copyright"

    if [ $PUBLIC = 0 ]; then
        # Le voci di Sol Voice: le 4 inglesi e Serena (copiata da SOL_UNIT_01, senza toccare niente là)
        mkdir -p "$stage/opt/sol-daw/voices"
        cp "$HOME/.config/SolDaw/voices/"*.onnx "$HOME/.config/SolDaw/voices/"*.json "$stage/opt/sol-daw/voices/"
        cp "$HOME/.config/SolDaw/voices/"*.MODEL_CARD.txt "$stage/opt/sol-daw/voices/" 2>/dev/null || true
        for file in "$HOME/SOL_UNIT_01/core/it_IT-serena-medium.onnx" "$HOME/SOL_UNIT_01/core/it_IT-serena-medium.onnx.json"; do
            [ -f "$file" ] && cp "$file" "$stage/opt/sol-daw/voices/"
        done
        chmod 644 "$stage/opt/sol-daw/voices/"*

        # Piper "pronto" (2023.11.14, scaricato con il permesso di Franco in build/piper-linux): Sol Voice lo trova qui
        if [ -x "$ROOT/build/piper-linux/piper/piper" ]; then
            cp -a "$ROOT/build/piper-linux/piper" "$stage/opt/sol-daw/piper"
        else
            echo "Attenzione: manca build/piper-linux (Sol Voice userà solo espeak-ng sugli altri computer)" >&2
        fi
    fi

    for size in 16 24 32 48 64 128 256 512; do
        install -D -m 644 "$ROOT/assets/icon/sol-daw-$size.png" "$stage/usr/share/icons/hicolor/${size}x${size}/apps/sol-daw.png"
    done

    cat > "$stage/usr/share/applications/sol-daw.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=Sol DAW
GenericName=Digital Audio Workstation
Comment=Make music: tracks, synths, drums, tracker and video
Exec=/opt/sol-daw/sol-daw
Icon=sol-daw
Terminal=false
Categories=AudioVideo;Audio;Midi;Music;
Keywords=music;daw;synth;drum;tracker;
StartupWMClass=Sol DAW
DESKTOP

    # Le librerie che servono, chieste al sistema (dpkg-shlibdeps), più espeak-ng per Sol Voice
    local work="$OUT/shlibs"
    rm -rf "$work"
    mkdir -p "$work/debian"
    printf 'Source: sol-daw\n\nPackage: sol-daw\nArchitecture: amd64\n' > "$work/debian/control"
    local depends
    depends=$(cd "$work" && dpkg-shlibdeps -O "$stage/opt/sol-daw/sol-daw" 2>/dev/null | sed -n 's/^shlibs:Depends=//p')
    rm -rf "$work"

    if [ $PUBLIC = 1 ]; then
        cat > "$stage/DEBIAN/control" <<CONTROL
Package: sol-daw
Version: $VERSION
Architecture: amd64
Maintainer: $MAINTAINER
Installed-Size: $(du -sk "$stage" | cut -f1)
Depends: $depends
Recommends: ffmpeg, lame
Section: sound
Priority: optional
Homepage: ${SOL_HOMEPAGE:-}
Description: Sol DAW, a free music studio
 Tracks and piano roll, a tracker, a step sequencer, Sol Synth, Sol Drum,
 Sol Pad and Sol Sampler, 23 effects, a mixer with automation, VST3 and LV2
 plugins, composing to video and an optional AI assistant. Free software
 (GNU AGPL v3), made by Neon.
CONTROL
        sed -i '/^Homepage: $/d' "$stage/DEBIAN/control"
    else
        cat > "$stage/DEBIAN/control" <<CONTROL
Package: sol-daw
Version: $VERSION
Architecture: amd64
Maintainer: $MAINTAINER
Installed-Size: $(du -sk "$stage" | cut -f1)
Depends: $depends, espeak-ng
Recommends: ffmpeg, lame, sol-daw-library
Section: sound
Priority: optional
Description: Sol DAW, the music workstation (family copy)
 Tracks, Sol Synth, Sol Drum, Sol Sampler, the Tracker, 22 effects, video
 scoring and Sol, the assistant. This copy also has Sol Voice and its voices.
CONTROL
    fi

    cat > "$stage/DEBIAN/postinst" <<'POSTINST'
#!/bin/sh
set -e
gtk-update-icon-cache -q -f -t /usr/share/icons/hicolor 2>/dev/null || true
update-desktop-database -q /usr/share/applications 2>/dev/null || true
POSTINST
    chmod 755 "$stage/DEBIAN/postinst"

    dpkg-deb --root-owner-group -Zxz --build "$stage" "$OUT/sol-daw_${VERSION}_amd64.deb"
    rm -rf "$stage"
}

make_library() {
    local stage="$OUT/stage-library"
    rm -rf "$stage"
    mkdir -p "$stage/DEBIAN" "$stage/opt/sol-daw/library/Samples" "$stage/opt/sol-daw/library/Preset"

    cp -r "$MUSIC/Samples/Downloaded" "$stage/opt/sol-daw/library/Samples/"
    cp -r "$MUSIC/Preset/." "$stage/opt/sol-daw/library/Preset/"
    find "$stage/opt" -type d -exec chmod 755 {} +
    find "$stage/opt" -type f -exec chmod 644 {} +

    cat > "$stage/DEBIAN/control" <<CONTROL
Package: sol-daw-library
Version: $VERSION
Architecture: all
Maintainer: $MAINTAINER
Installed-Size: $(du -sk "$stage" | cut -f1)
Section: sound
Priority: optional
Description: Sol DAW drum samples and kits (family copy, not for distribution)
 The downloaded drum sample packs and the 127 Sol Drum kits made from them.
 Sol DAW copies the kits into Music/Sol DAW/Preset the first time it starts.
CONTROL

    # I campioni sono già compressi male (WAV): zstd è veloce
    dpkg-deb --root-owner-group -Zzstd --build "$stage" "$OUT/sol-daw-library_${VERSION}_all.deb"
    rm -rf "$stage"
}

case "$WHAT" in
    app|public) make_app ;;
    library) make_library ;;
    *)       make_app; make_library ;;
esac

ls -la "$OUT"/*.deb
