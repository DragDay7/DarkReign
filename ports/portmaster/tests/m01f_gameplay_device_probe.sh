#!/bin/bash
set -euo pipefail

stock=/roms/ports/darkreign/gamedata
mkdir -p darkreign/gamedata
while IFS=$'\t' read -r digest source; do
    mkdir -p -- "darkreign/gamedata/$(dirname -- "$source")"
    cp -- "$stock/$source" "darkreign/gamedata/$source"
    printf '%s  %s\n' "$digest" "darkreign/gamedata/$source"
done < stock-inputs.tsv > checksums
sha256sum -c checksums > /dev/null

read -r pid _ < <(pidof emulationstation)
[[ $pid =~ ^[0-9]+$ && -r /proc/$pid/environ ]]
while IFS= read -r -d '' variable; do
    case "$variable" in
        SDL_VIDEODRIVER=*|WAYLAND_DISPLAY=*|DISPLAY=*|XDG_RUNTIME_DIR=*|EGL_PLATFORM=*)
            export "$variable" ;;
    esac
done < "/proc/$pid/environ"
export SDL_AUDIODRIVER=pulseaudio
export SDL_VIDEO_GL_DRIVER="$PWD/gl4es.aarch64/libGL.so.1"
export SDL_VIDEO_EGL_DRIVER="$PWD/gl4es.aarch64/libEGL.so.1"
export LD_LIBRARY_PATH="$PWD:${LD_LIBRARY_PATH:-}"

sha256sum native-m01f-gameplay-probe
chmod u+x native-m01f-gameplay-probe
exec ./native-m01f-gameplay-probe "$PWD/darkreign/gamedata" "$@"
