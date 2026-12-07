#!/bin/bash
# Diagnostic only: reproduce the active frontend display environment over SSH.
set -eu

if [[ $# -lt 1 || $1 != darkreign-present-probe ]]; then
  echo "Usage: probe_frontend_environment.sh darkreign-present-probe [probe flags]" >&2
  exit 2
fi

if ! read -r pid _ < <(pidof emulationstation) ||
   [[ ! "$pid" =~ ^[0-9]+$ || ! -r "/proc/$pid/environ" ]]; then
  echo "No readable EmulationStation display environment" >&2
  exit 1
fi

while IFS= read -r -d '' variable; do
  case "$variable" in
    SDL_VIDEODRIVER=*|WAYLAND_DISPLAY=*|DISPLAY=*|XDG_RUNTIME_DIR=*|EGL_PLATFORM=*)
      export "$variable"
      ;;
  esac
done < "/proc/$pid/environ"

binary=$1
shift
chmod u+x "./$binary"
exec "./$binary" "$@"
