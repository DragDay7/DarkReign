#!/bin/sh
set -eu
chmod u+x ./native-settings-probe
test ! -e conf/TACTICS.CFG
before=$(sha256sum gamedata/TACTICS.CFG)
./native-settings-probe gamedata/ write
./native-settings-probe gamedata read
test -f conf/TACTICS.CFG
test -d save
test ! -e gamedata/conf
test "$before" = "$(sha256sum gamedata/TACTICS.CFG)"
grep -q 'The name of the game being played' conf/TACTICS.CFG
