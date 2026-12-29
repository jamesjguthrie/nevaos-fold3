#!/bin/sh
# Builds nevaos-maintainers.zip: pulls SecSettings.apk from the connected phone (adb, root),
# renames "NevaOS maintainer" to "NevaOS maintainers" in its resources.arsc, and zips the module.
# The APK isn't kept in the repo (119 MB); it's fetched from the phone each time.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-$HERE/nevaos-maintainers.zip}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

adb pull /system/priv-app/SecSettings/SecSettings.apk "$TMP/orig.apk" >/dev/null
unzip -q "$TMP/orig.apk" resources.arsc -d "$TMP"
python3 -I "$HERE/patch_arsc.py" "$TMP/resources.arsc" "$TMP/resources.new.arsc"
python3 -I "$HERE/patch_apk.py" "$TMP/orig.apk" "$TMP/resources.new.arsc" "$TMP/SecSettings.apk"

mkdir -p "$TMP/module/system/priv-app/SecSettings"
cp -R "$HERE/module/." "$TMP/module/"
cp "$TMP/SecSettings.apk" "$TMP/module/system/priv-app/SecSettings/"
rm -f "$OUT"
(cd "$TMP/module" && zip -qr -0 "$OUT" .)
echo "built $OUT"
