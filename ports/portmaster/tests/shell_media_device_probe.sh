#!/bin/bash
set -eu

case "$1" in
  rg353v)
    read -r pid _ < <(pidof emulationstation)
    [[ $pid =~ ^[0-9]+$ && -r /proc/$pid/environ ]]
    while IFS= read -r -d '' variable; do
      case "$variable" in
        SDL_VIDEODRIVER=*|WAYLAND_DISPLAY=*|DISPLAY=*|XDG_RUNTIME_DIR=*|EGL_PLATFORM=*)
          export "$variable"
          ;;
      esac
    done < "/proc/$pid/environ"
    export SDL_AUDIODRIVER=pulseaudio
    ;;
  rg353vs) ;;
  rgcubexx) export XDG_RUNTIME_DIR=/var/run ;;
  *) exit 2 ;;
esac

wrapper="$PWD/gl4es.aarch64"
if [[ ":${LD_LIBRARY_PATH:-}:" == *":$wrapper:"* ]]; then
  export SDL_VIDEO_GL_DRIVER="$wrapper/libGL.so.1"
  export SDL_VIDEO_EGL_DRIVER="$wrapper/libEGL.so.1"
fi
export LD_LIBRARY_PATH="$PWD:${LD_LIBRARY_PATH:-}"
case "${2:-media}" in
  media) binary=native-shell-media-probe; set -- gamedata ;;
  palette) binary=native-shell-media-probe; set -- gamedata --palette-only ;;
  transition) binary=native-shell-media-probe; set -- gamedata --transition-only ;;
  map) binary=native-map-view-probe; set -- gamedata ;;
  ap) binary=native-ap-startup-probe; set -- gamedata ;;
  sound-reload) binary=native-sound-reload-probe; set -- gamedata ;;
  game-message-trigger) binary=native-game-message-trigger-probe; set -- gamedata ;;
  shell) binary=native-stock-shell-probe; set -- gamedata "${3:-menu}" ;;
  *) exit 2 ;;
esac
chmod u+x "./$binary"
exec "./$binary" "$@"
