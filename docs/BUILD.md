# Building XEM Engine

## Requirements

- CMake ≥ 3.20, a C++20 compiler (Clang/GCC/MSVC), Ninja or Make.
- No downloads: Lua 5.4.7 and stb are vendored under `third_party/`.
- Optional (evidence/Android): `ffmpeg`, Chromium+Xvfb, Android SDK
  (`aapt2`, `d8`, `apksigner`, `android.jar`), JDK 17+.

## Configure & build

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2        # -j1 on memory-constrained machines
./build/bin/xem_tests          # 20/20
./build/bin/xem_bench          # performance numbers (JSON)
```

On this repo's primary development device (Android phone, Termux) the same
commands work verbatim; the produced binaries are aarch64 Android ELFs.

Useful options: `-DXEM_BUILD_TESTS=OFF`, `-DXEM_BUILD_BENCH=OFF`.

## Run the demo

```bash
python3 scripts/build_survival_demo.py            # rebuild demos/xem-survival
./build/bin/xem validate demos/xem-survival       # 0 errors, 0 warnings
./build/bin/xem run demos/xem-survival --scenario demos/xem-survival/tests/survival.json
./build/bin/xem serve demos/xem-survival --port 8787   # web editor
```

## Package sizes (this build)

- `build/bin/xem` ≈ 3.1 MB (statically linked engine + CLI).
- Exported runtime zip (`xem export`): the `xem` binary + project files.
- Android APK: ≈ 3.7 MB (includes `libxem.so` ≈ 3.6 MB).

## Platform notes

- **Linux**: standard CMake build; see [LINUX_BUILD.md](LINUX_BUILD.md).
- **Android (arm64)**: `bash scripts/build_android_apk.sh <project>` — see
  [ANDROID_BUILD.md](ANDROID_BUILD.md).
- **Windows**: CMake with the VS generator should work (POSIX code is behind
  `#if` guards for sockets/`readlink`), but it is **not verified** — see
  [WINDOWS_BUILD.md](WINDOWS_BUILD.md).

## Regenerating embedded editor assets

After editing `engine/editor/web/*`:

```bash
python3 scripts/embed_assets.py   # rewrites engine/editor/EmbeddedAssets.cpp
```
