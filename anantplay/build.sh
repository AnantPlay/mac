#!/bin/sh
# Builds AnantPlay.app and AnantPlay-Mac.dmg (in build/) from this repository's Mac.apk build: the runtime inside the app,
# and AnantPlay's TV APK with a macOS build of its WARP helper in place of the Linux one (macOS can't run that).
#
# Needs: the Mac.apk build done first (runtime/scripts/build.sh, then scripts/build_launcher.sh), Go, gh.
# Usage: anantplay/build.sh [version]     version of AnantPlay to embed, e.g. 2.25.0 (default: its newest release)
#        ANANTPLAY_APK=<TV APK> ANANTPLAY_SRC=<source tree> anantplay/build.sh <version>     an APK built locally
set -e
cd "$(dirname "$0")/.."
SRC=build/Mac.apk.app
OUT=build/AnantPlay.app
WORK=build/anantplay
[ -x "$SRC/Contents/Resources/macapk-runtime" ] || { echo "Build Mac.apk first: runtime/scripts/build.sh && scripts/build_launcher.sh" >&2; exit 1; }
VER=${1:-$(gh release view -R AnantPlay/android --json tagName -q .tagName | sed 's/^v//')}
CODE=$(echo "$VER" | awk -F. '{ printf "%d%02d%02d", $1, $2, $3 }')
echo "AnantPlay $VER for Mac"
rm -rf "$OUT" "$WORK"
mkdir -p "$WORK/lib/arm64-v8a"

# 1. The APK, with the macOS WARP helper built from the same release's source
# (to try an APK that is not released yet: ANANTPLAY_APK=<a TV APK> ANANTPLAY_SRC=<its source tree>)
if [ -n "$ANANTPLAY_APK" ]; then
  cp "$ANANTPLAY_APK" "$WORK/AnantPlay.apk"
  (cd "$ANANTPLAY_SRC/warp" && GOOS=darwin GOARCH=arm64 CGO_ENABLED=0 go build -trimpath -ldflags '-s -w' -o "$OLDPWD/$WORK/lib/arm64-v8a/libwarp.so" .)
else
  gh release download "v$VER" -R AnantPlay/android -p "AnantPlay-TV-v$VER.apk" -D "$WORK"
  git clone -q --depth 1 --branch "v$VER" https://github.com/AnantPlay/android "$WORK/android"
  (cd "$WORK/android/warp" && GOOS=darwin GOARCH=arm64 CGO_ENABLED=0 go build -trimpath -ldflags '-s -w' -o ../../lib/arm64-v8a/libwarp.so .)
  cp "$WORK/AnantPlay-TV-v$VER.apk" "$WORK/AnantPlay.apk"
fi
(cd "$WORK" && zip -q -0 AnantPlay.apk lib/arm64-v8a/libwarp.so)

# 2. The bundle: Mac.apk's, with AnantPlay's launcher, name and icon; it no longer opens APK files
ditto "$SRC" "$OUT"
rm -rf "$OUT/Contents/_CodeSignature" "$OUT/Contents/MacOS/MacApk" "$OUT/Contents/Resources/AppIcon.icns"
clang -O2 -Wall -mmacosx-version-min=26.4 -DANANTPLAY_VERSION="\"$VER\"" -o "$OUT/Contents/MacOS/AnantPlay" anantplay/launcher.c
ln -s ../Resources/macapk-runtime "$OUT/Contents/MacOS/AnantPlay-runtime"   # the launcher starts the runtime through this (see launcher.c)
cp "$WORK/AnantPlay.apk" "$OUT/Contents/Resources/AnantPlay.apk"
mkdir -p "$WORK/AnantPlay.iconset"
for s in 16 32 128 256 512; do
  sips -z $s $s anantplay/icon.png --out "$WORK/AnantPlay.iconset/icon_${s}x${s}.png" >/dev/null
  sips -z $((s * 2)) $((s * 2)) anantplay/icon.png --out "$WORK/AnantPlay.iconset/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$WORK/AnantPlay.iconset" -o "$OUT/Contents/Resources/AnantPlay.icns"
python3 - "$OUT/Contents/Info.plist" "$VER" "$CODE" <<'EOF'
import plistlib, sys
path, ver, code = sys.argv[1:]
with open(path, 'rb') as f:
    p = plistlib.load(f)
for k in ['CFBundleDocumentTypes', 'UTExportedTypeDeclarations', 'UTImportedTypeDeclarations', 'CFBundleURLTypes', 'SUFeedURL']:
    p.pop(k, None)
p.update({
    'CFBundleName': 'AnantPlay', 'CFBundleDisplayName': 'AnantPlay', 'CFBundleIdentifier': 'io.github.anantplay.mac',
    'CFBundleExecutable': 'AnantPlay', 'CFBundleIconFile': 'AnantPlay', 'CFBundleShortVersionString': ver,
    'CFBundleVersion': code, 'LSMinimumSystemVersion': '26.4',
    'NSHumanReadableCopyright': 'AnantPlay, based on Mac.apk by Kaleb Simpson (AGPL-3.0)',
})
for k in list(p):
    if k.endswith('UsageDescription') and isinstance(p[k], str):
        p[k] = p[k].replace('An Android app running in Mac.apk', 'AnantPlay').replace('Mac.apk', 'AnantPlay')
with open(path, 'wb') as f:
    plistlib.dump(p, f)
EOF

# 3. Signing (ad-hoc: no Apple developer account): the launcher, then the bundle seal with Mac.apk's own entitlements
codesign --force --sign - --options runtime "$OUT/Contents/MacOS/AnantPlay"
codesign --force --sign - --options runtime --entitlements runtime/scripts/jit-entitlements.plist "$OUT"
codesign --verify --deep --strict "$OUT" && echo "Sealed: $OUT"

# 4. The disk image: the app and a link to Applications
rm -rf "$WORK/dmg" build/AnantPlay-Mac.dmg
mkdir -p "$WORK/dmg"
ditto "$OUT" "$WORK/dmg/AnantPlay.app"
ln -s /Applications "$WORK/dmg/Applications"
hdiutil create -quiet -volname AnantPlay -srcfolder "$WORK/dmg" -ov -format UDZO build/AnantPlay-Mac.dmg
echo "Disk image: build/AnantPlay-Mac.dmg ($(du -h build/AnantPlay-Mac.dmg | cut -f1))"

# 4. What an installed app fetches to update its APK without a new runtime (launcher.c): both go on the release
cp "$WORK/AnantPlay.apk" build/AnantPlay-Mac.apk
printf 'version=%s\nruntime=%s\nsha256=%s\n' "$VER" "$(sed -n 's/^#define RUNTIME_LEVEL \([0-9]*\).*/\1/p' anantplay/launcher.c)" \
  "$(shasum -a 256 build/AnantPlay-Mac.apk | cut -d' ' -f1)" > build/mac-update.txt
echo "Update files: build/AnantPlay-Mac.apk, build/mac-update.txt ($(tr '\n' ' ' < build/mac-update.txt))"
