#!/usr/bin/env bash
# Build the XEM Engine Android demo APK (arm64) entirely on-device:
# clang (JNI .so) + javac + aapt2 + d8 + python zipalign + apksigner.
# Native code must never be executed during the build; it runs on the device.
#
# Usage: bash scripts/build_android_apk.sh <project-root>
set -euo pipefail

PROJECT="${1:?usage: build_android_apk.sh <project-root>}"
REPO="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="$REPO/build"
TMPBASE="${TMPDIR:-$HOME/tmp}"
mkdir -p "$TMPBASE"
WORK="$(mktemp -d "$TMPBASE/xem-apk.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

ANDROID_JAR="${ANDROID_JAR:-$HOME/gallery/sdk/android-35/android.jar}"
[ -f "$ANDROID_JAR" ] || ANDROID_JAR="$(find "$HOME" -name android.jar 2>/dev/null | head -1)"
[ -f "$ANDROID_JAR" ] || { echo "android.jar not found (set ANDROID_JAR)"; exit 1; }

PROJECT_NAME="$(python3 -c "import json,sys;print(json.load(open(sys.argv[1]))['name'])" "$PROJECT/xem.project.json")"
OUT_DIR="$PROJECT/dist"
mkdir -p "$OUT_DIR"
APK="$OUT_DIR/${PROJECT_NAME}-android-arm64.apk"
echo "== project: $PROJECT_NAME  apk: $APK"

# 1) Engine static libs (Termux clang targets aarch64-linux-android).
if [ ! -f "$BUILD_DIR/libxem_engine.a" ]; then
  cmake -S "$REPO" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DXEM_BUILD_TESTS=OFF -DXEM_BUILD_BENCH=OFF >/dev/null
  cmake --build "$BUILD_DIR" --target xem_engine -j1
fi

# 2) JNI shared library.
JAVA_HOME_DIR="$(dirname "$(dirname "$(readlink -f "$(command -v java)")")")"
JNI_INCLUDE=""
for d in "$JAVA_HOME_DIR/include" "$JAVA_HOME_DIR/lib/../include"; do
  [ -f "$d/jni.h" ] && JNI_INCLUDE="$d" && break
done
[ -n "$JNI_INCLUDE" ] || { echo "jni.h not found under $JAVA_HOME_DIR"; exit 1; }
mkdir -p "$WORK/lib/arm64-v8a"
echo "== compiling libxem.so"
clang++ -std=c++20 -O2 -fPIC -shared \
  -I"$REPO/engine" -I"$REPO/third_party/stb" -I"$REPO/third_party/lua/src" \
  -I"$JNI_INCLUDE" -I"$JNI_INCLUDE/linux" \
  "$REPO/android/jni/xem_jni.cpp" \
  "$BUILD_DIR/libxem_engine.a" "$BUILD_DIR/libxem_lua.a" \
  -ldl -lm -o "$WORK/lib/arm64-v8a/libxem.so"
file "$WORK/lib/arm64-v8a/libxem.so" || true

# 3) Java -> dex.
echo "== compiling Java"
mkdir -p "$WORK/classes"
javac -source 8 -target 8 -classpath "$ANDROID_JAR" \
  -d "$WORK/classes" "$REPO/android/src/com/xem/engine/MainActivity.java"
d8 --classpath "$ANDROID_JAR" --output "$WORK" "$WORK/classes/com/xem/engine/MainActivity.class"

# 4) Base APK with aapt2, then add dex + native lib.
echo "== packaging APK"
aapt2 link -o "$WORK/base.apk" -I "$ANDROID_JAR" \
  --manifest "$REPO/android/AndroidManifest.xml" \
  --min-sdk-version 24 --target-sdk-version 35
# (classes.dex and lib/arm64-v8a/libxem.so are already under $WORK)

# 5) Zipalign (python: local-header data alignment, 4096 for .so, 4 else).
python3 - "$WORK/base.apk" "$WORK/classes.dex" "$WORK/lib/arm64-v8a/libxem.so" "$WORK/aligned.apk" <<'PY'
import struct, sys, zipfile

src_apk, dex, so, out = sys.argv[1:5]
entries = []  # (name, compress_type, data)
with zipfile.ZipFile(src_apk) as z:
    for info in z.infolist():
        entries.append((info.filename, info.compress_type, z.read(info.filename)))
for path in (dex, so):
    name = "classes.dex" if path.endswith(".dex") else "lib/arm64-v8a/libxem.so"
    entries.append((name, zipfile.ZIP_DEFLATED if name.endswith(".dex") else zipfile.ZIP_STORED,
                    open(path, "rb").read()))

def extra_for(offset, name_len, align):
    # total header = 30 + name_len + len(extra); pad extra to alignment
    base = offset + 30 + name_len
    pad = (align - (base % align)) % align
    if pad == 0:
        return b""
    if pad < 4:
        pad += align
    body = pad - 4
    return struct.pack("<HH", 0xFFFF, body) + b"\x00" * body

with zipfile.ZipFile(out, "w") as z:
    offset = 0
    for name, ctype, data in entries:
        align = 4096 if name.endswith(".so") else 4
        zi = zipfile.ZipInfo(name)
        zi.compress_type = ctype
        zi.external_attr = 0o644 << 16
        zi.extra = extra_for(offset, len(name.encode()), align)
        z.writestr(zi, data)
        offset = zi.header_offset + 30 + len(name.encode()) + len(zi.extra) + zi.compress_size
print("aligned")
PY
# The python pass above aligns using writestr offsets; verify .so alignment:
python3 - "$WORK/aligned.apk" <<'PY'
import struct, sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
ok = True
for info in z.infolist():
    if info.filename.endswith(".so"):
        off = info.header_offset + 30 + len(info.filename.encode()) + len(info.extra)
        print(info.filename, "data offset", off, "mod4096", off % 4096)
        ok = ok and off % 4096 == 0
sys.exit(0 if ok else 3)
PY

# 6) Sign (debug key generated on the fly; not committed).
KEYSTORE="$WORK/debug.keystore"
if [ ! -f "$KEYSTORE" ]; then
  keytool -genkeypair -alias androiddebugkey -keyalg RSA -keysize 2048 \
    -validity 10000 -storepass android -keypass android \
    -keystore "$KEYSTORE" -dname "CN=Android Debug,O=Android,C=US" >/dev/null 2>&1
fi
echo "== signing"
apksigner sign --ks "$KEYSTORE" --ks-pass pass:android --key-pass pass:android \
  --out "$APK" "$WORK/aligned.apk"
apksigner verify --print-certs "$APK" | head -3
echo "APK built: $APK ($(stat -c %s "$APK") bytes)"
