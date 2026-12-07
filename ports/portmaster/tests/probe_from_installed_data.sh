#!/bin/bash
set -euo pipefail

case "$1" in
    rg353v|rg353vs) stock=/roms/ports/darkreign/gamedata ;;
    rgcubexx) stock=/userdata/roms/ports/darkreign/gamedata ;;
    *) exit 2 ;;
esac

# The manifest is generated from the host fixture, not device directory contents.
# Never run against installed files, settings or saves. The probe owns this copy.
mkdir gamedata
while IFS=$'\t' read -r digest source target; do
    if [[ $target == */* ]]; then
        mkdir -p -- "gamedata/${target%/*}"
    fi
    cp -- "$stock/$source" "gamedata/$target"
    printf '%s  %s\n' "$digest" "gamedata/$target"
done < stock-inputs.tsv > checksums
sha256sum -c checksums > /dev/null
exec bash ./shell_media_device_probe.sh "$@"
