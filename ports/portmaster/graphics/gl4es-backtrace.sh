#!/bin/sh
# Private run_device_probe.py diagnostic; never launched by the port.
set -eu
ulimit -c 0
case ":${LD_LIBRARY_PATH-}:" in
    *":$PWD/gl4es.aarch64:"*)
        export SDL_VIDEO_GL_DRIVER="$PWD/gl4es.aarch64/libGL.so.1"
        export SDL_VIDEO_EGL_DRIVER="$PWD/gl4es.aarch64/libEGL.so.1"
        ;;
esac
program="./$1"
shift
chmod u+x "$program"
exec gdb -nx -batch \
    -ex 'set pagination off' \
    -ex 'set disable-randomization off' \
    -ex run \
    -ex 'bt 18' \
    --args "$program" "$@"
