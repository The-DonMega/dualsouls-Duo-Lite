#!/bin/bash
# Builds the Retroid Pocket Duo Lite version from the original dualsouls v1.0.3 APK. See docs/BUILDING.md.
# usage: APKTOOL=apktool.jar BUILD_TOOLS=<sdk>/build-tools/35.0.0 NDK=<ndk> KEYSTORE=<file> tools/build-duolite.sh <v1.0.3.apk> <out dir>
set -euo pipefail
VERSION=2.1.1; ID=duolite.dualsouls; LABEL="Hollow Knight DSL"
REPO="$(cd "$(dirname "$0")/.." && pwd)"
[ $# -eq 2 ] || { sed -n 2,3p "$0"; exit 1; }
: "${APKTOOL:?path to apktool.jar}" "${BUILD_TOOLS:?Android build-tools folder}" "${NDK:?Android NDK folder}" "${KEYSTORE:?signing keystore}"
export KEYSTORE_PASS="${KEYSTORE_PASS:-android}"
APK="$1"; mkdir -p "$2"; OUT="$(cd "$2" && pwd)"; W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT

# 1. native plugin; the two headers stand in for the few names used from Unity's plugin API
mkdir "$W/inc"
printf '#pragma once\n#define UNITY_INTERFACE_API\n#define UNITY_INTERFACE_EXPORT __attribute__((visibility("default")))\n' > "$W/inc/IUnityInterface.h"
printf '#pragma once\ntypedef void (*UnityRenderingEvent)(int eventId);\n' > "$W/inc/IUnityGraphics.h"
CC=$(ls "$NDK"/toolchains/llvm/prebuilt/*/bin/aarch64-linux-android26-clang)
"$CC" -shared -fPIC -O2 -Wall -Wno-misleading-indentation -fvisibility=hidden -I"$W/inc" -Wl,-soname,libhkgpu.so -Wl,--no-undefined \
  "$REPO/native/hkgpu.c" "$REPO/native/duolite.c" -o "$W/libhkgpu.so" -lEGL -lGLESv3 -landroid -llog -ldl

# 2. unpack and change the package
java -jar "$APKTOOL" d -q -s -o "$W/app" "$APK"
cp "$W/libhkgpu.so" "$W/app/lib/arm64-v8a/libhkgpu.so"
cp -R "$REPO"/tools/icon/res/mipmap-* "$W/app/res/"
python3 - "$W/app" "$ID" "$LABEL" "$VERSION" <<'PY'
import re, struct, sys
app, pkg, label, version = sys.argv[1:]
def edit(name, *subs):
    s = open(f'{app}/{name}', encoding='utf-8').read()
    for pat, new in subs:
        s, n = re.subn(pat, new, s)
        if not n: sys.exit(f'{name}: nothing matches {pat}')
    open(f'{app}/{name}', 'w', encoding='utf-8').write(s)
edit('AndroidManifest.xml', (r'igawa6\.dualsouls', pkg), (r'android:label="@string/app_name"', f'android:label="{label}"'))
# versionCode stays 1: it is part of the .obb file name
edit('apktool.yml', (r'versionName: .*', f'versionName: {version}'))
edit('assets/bin/Data/boot.config', (r'gfx-disable-mt-rendering=.*', 'gfx-disable-mt-rendering=0'))
# the bottom screen's shape, 1240/1080 in the C# source, is one float in the compiled code
with open(f'{app}/lib/arm64-v8a/libil2cpp.so', 'r+b') as f:
    f.seek(0x9c07c8)
    if f.read(4) != struct.pack('<f', 1240 / 1080): sys.exit('libil2cpp.so is not the one from v1.0.3')
    f.seek(0x9c07c8); f.write(struct.pack('<f', 4 / 3))
# Text compiled into the app, as in Assets/HKUpdate.cs. The table holds (length, position) pairs; new text goes at the
# end of the file and its entry is pointed there.
old, new = 'https://%sgithub.com/%sigawa6/dualsouls/releases/latest', 'https://%sgithub.com/%sThe-DonMega/dualsouls-Duo-Lite/releases/latest'
texts = {old % u: new % u for u in (('api.', 'repos/'), ('', ''))}
texts['Could not reach GitHub \u2014 check your connection.'] = 'Could not check for updates.'
# the save states have their own icon now
texts['\nLOAD replaces current\nprogress. Works with\nMASTER off.\n<alpha=#88>Buttons below confirm\non a second tap.'] = '\nLOAD replaces current\nprogress.\n\n<alpha=#88>Buttons below confirm\non a second tap.'
name = f'{app}/assets/bin/Data/Managed/Metadata/global-metadata.dat'
b = bytearray(open(name, 'rb').read())
table, size, data = struct.unpack_from('<3i', b, 8)
for e in range(table, table + size, 8):
    n, at = struct.unpack_from('<Ii', b, e)
    t = texts.pop(b[data + at:data + at + n].decode('utf-8', 'replace'), None)
    if t:
        struct.pack_into('<Ii', b, e, len(t.encode()), len(b) - data)
        b += t.encode(); b += bytes(-len(b) % 4)
if texts: sys.exit(f'not found in the app: {list(texts)}')
open(name, 'wb').write(b)
PY

# 3. pack and sign
java -jar "$APKTOOL" b -q -o "$W/u.apk" "$W/app"
"$BUILD_TOOLS/zipalign" -f -p 4 "$W/u.apk" "$W/a.apk"
F="$OUT/dualsouls-duolite-v$VERSION-arm64.apk"
"$BUILD_TOOLS/apksigner" sign --ks "$KEYSTORE" --ks-pass env:KEYSTORE_PASS --out "$F" "$W/a.apk"
"$BUILD_TOOLS/apksigner" verify "$F"; echo "built $F"
