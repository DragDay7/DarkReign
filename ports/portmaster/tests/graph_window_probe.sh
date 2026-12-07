#!/bin/bash
set -eu

if [[ ${1:-} == --frontend-environment ]]; then
  shift
  read -r pid _ < <(pidof emulationstation)
  [[ $pid =~ ^[0-9]+$ && -r /proc/$pid/environ ]]
  while IFS= read -r -d '' variable; do
    case "$variable" in
      SDL_VIDEODRIVER=*|WAYLAND_DISPLAY=*|DISPLAY=*|XDG_RUNTIME_DIR=*|EGL_PLATFORM=*)
        export "$variable"
        ;;
    esac
  done < "/proc/$pid/environ"
fi

wrapper="$PWD/gl4es.aarch64"
if [[ ":${LD_LIBRARY_PATH:-}:" == *":$wrapper:"* ]]; then
  export SDL_VIDEO_GL_DRIVER="$wrapper/libGL.so.1"
  export SDL_VIDEO_EGL_DRIVER="$wrapper/libEGL.so.1"
fi
chmod u+x ./native-graph-probe
exec ./native-graph-probe "$@" --window
