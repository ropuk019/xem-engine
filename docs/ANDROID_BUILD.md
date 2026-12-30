# Android build

Status: **APK builds and is signature-verified on-device-toolchain**
(aapt2/d8/apksigner, no Gradle/NDK required). It was **not run on a
device/emulator** during development (none attached) — treat the runtime
demo as build-verified, not device-verified.

## Build

```bash
bash scripts/build_android_apk.sh demos/xem-survival
# -> demos/xem-survival/dist/XEMSurvival-android-arm64.apk  (~3.7 MB)
# or through the engine: xem export <project> --target android
```

Prerequisites (all present in the Termux toolchain used for development):
`clang++` (targets aarch64-linux-android), JDK (`javac`, `keytool`, `jni.h`),
`aapt2`, `d8`, `apksigner`, and an `android.jar`
(`$ANDROID_JAR` or `~/gallery/sdk/android-35/android.jar`; fallback: search).

## What the APK contains

- `com.xem.engine.MainActivity` — a small Activity that fills the screen with
  an `ImageView`, calls the native renderer on a worker thread, and displays
  the returned PNG frame.
- `lib/arm64-v8a/libxem.so` — the full XEM engine (static core + Lua) plus a
  JNI entry point (`android/jni/xem_jni.cpp`) that generates a field scene,
  simulates 300 ticks (player moving/jumping via the character controller,
  enemy navigating via A*), renders one frame with the software rasterizer
  and returns it as PNG bytes.
- Signed with an on-the-fly debug key (generated in the temp build dir; never
  committed). `libxem.so` is 4096-aligned (python zipalign pass in the
  script); `extractNativeLibs=true` is set in the manifest.

## Verify

```bash
aapt2 dump badging XEMSurvival-android-arm64.apk | head
apksigner verify --print-certs XEMSurvival-android-arm64.apk
adb install -r XEMSurvival-android-arm64.apk   # device test (not done here)
```

## Honest caveats

- The demo activity renders a single native frame after simulation; it is
  not a full interactive Android game loop (touch input is not wired).
- Signing uses a throwaway debug key — fine for sideloading/testing, not for
  store distribution.
