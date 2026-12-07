#!/bin/bash
set -euo pipefail

launcher="$(cd -- "$(dirname -- "$0")/.." && pwd)/Dark Reign.sh"
fixture=$(mktemp -d)
trap 'rm -rf -- "$fixture"' EXIT
export XDG_DATA_HOME="$fixture/data" TRACE="$fixture/trace"
export LD_LIBRARY_PATH="$fixture/extra-libs"
game="$fixture/ports/darkreign"
mkdir -p "$XDG_DATA_HOME/PortMaster" "$game/libs.aarch64"
unset LD_PRELOAD

cat > "$XDG_DATA_HOME/PortMaster/control.txt" <<'EOF'
directory=${TRACE%/*}
directory=${directory#/}
DEVICE_ARCH=aarch64
CFW_NAME=mock
GPTOKEYB2="bash ${TRACE%/*}/exit-helper"
sdl_controllerconfig=test-pad
get_controls() { printf 'controls\n' >> "$TRACE"; }
pm_show_error() {
    [ "$#" -eq 5 ] && [ "$2" = --title ] && [ "$3" = "Dark Reign" ] &&
        [ "$4" = --timeout ] && [ "$5" = 20 ] || return 99
    printf 'error: %s\n' "$1" >> "$TRACE"
}
pm_platform_helper() {
    exit_helper_pid=$!
    [ -z "${LD_PRELOAD+x}" ] && printf 'platform: %s\n' "$1" >> "$TRACE"
}
pm_finish() {
    # Wait for the exit helper, not the log pipe that closes when the launcher exits.
    if [ -n "${exit_helper_pid:-}" ]; then
        wait "$exit_helper_pid"
    fi
    printf 'finish\n' >> "$TRACE"
}
EOF
cat > "$XDG_DATA_HOME/PortMaster/mod_mock.txt" <<'EOF'
printf 'firmware\n' >> "$TRACE"
EOF
cat > "$fixture/exit-helper" <<'EOF'
[ -z "${LD_PRELOAD+x}" ] && printf 'kill: %s\n' "$1" >> "$TRACE"
EOF
cat > "$game/darkreign.aarch64" <<'EOF'
#!/bin/bash
[ "$LD_PRELOAD" = "$PWD/libs.aarch64/libomni_osk.so" ] &&
    [ "$LD_LIBRARY_PATH" = "$PWD/libs.aarch64:${TRACE%/*}/extra-libs" ] &&
    [ "$SDL_GAMECONTROLLERCONFIG" = test-pad ] &&
    [ "$OMNI_INPUT_BACKEND" = sdl ] &&
    [ "$OMNI_MODE" = buffered ] &&
    [ "$OMNI_EVENT_MODE" = auto ] &&
    [ "$OMNI_BACKSPACE_KEY" = ESCAPE ] &&
    [ "$OMNI_SHIFT_KEY" = "Left Shift" ] &&
    [ -d conf ] && [ -d save ] &&
    grep -Fxq "platform: $PWD/darkreign.aarch64" "$TRACE" || exit 99
printf 'game\n' >> "$TRACE"
EOF
chmod +x "$game/darkreign.aarch64"
case $(uname -s) in
    MINGW*|MSYS*)
        # Git Bash treats an unloadable LD_PRELOAD file as fatal.
        cp /usr/bin/msys-z.dll "$game/libs.aarch64/libomni_osk.so" ;;
    *)
        touch "$game/libs.aarch64/libomni_osk.so" ;;
esac

run() {
    local expected=$1 status=0
    : > "$TRACE"
    bash "$launcher" > "$fixture/output" 2>&1 || status=$?
    if [ "$status" != "$expected" ]; then
        cat "$fixture/output" "$TRACE" >&2
        printf 'Expected exit %s, got %s\n' "$expected" "$status" >&2
        exit 1
    fi
    grep -Fxq firmware "$TRACE"
    grep -Fxq controls "$TRACE"
    [ "$(grep -c '^finish$' "$TRACE")" -eq 1 ]
    [ "$(tail -n 1 "$TRACE")" = finish ]
}

run 1
grep -q '^error: Copy dkreign.exe' "$TRACE"
mkdir -p "$game/gamedata/dark" "$game/gamedata/music"
touch "$game/gamedata/dkreign.exe"
run 1
grep -q '^error: Copy dkreign.exe' "$TRACE"
for name in TACTICS.CFG LAYOUT.CFG default.ldl language.ldl string.ldl string_e.ldl; do
    printf 'fixture\n' > "$game/gamedata/$name"
done
run 0
grep -Fxq 'kill: ^darkreign[.]aarch$' "$TRACE"
grep -Fxq game "$TRACE" || { cat "$fixture/output" "$TRACE" >&2; exit 1; }
! grep -q '^error:' "$TRACE" || exit 1
