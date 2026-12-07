#!/bin/sh
set -eu
chmod u+x ./native-core-probe
./native-core-probe gamedata/ write-save
./native-core-probe gamedata read-save
test ! -e gamedata/save
test -f save/fixture.sav
test "$(wc -c < save/fixture.sav)" -eq 11
