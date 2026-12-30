# Linux build

```bash
sudo apt install cmake ninja-build g++ python3 zip   # Debian/Ubuntu example
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
./build/bin/xem_tests
./build/bin/xem doctor
```

Notes:

- GCC ≥ 12 or Clang ≥ 15 (C++20). No other dependencies (Lua/stb vendored).
- The binary is fully static except libc/libm/dl/pthread (`ldd` shows only
  system libs); exported runtime zips (`xem export --target package`) bundle
  the binary + project and a `run.sh` launcher.
- CI (`.github/workflows/ci.yml`) builds and tests on `ubuntu-latest`.
- For the web editor screenshot/evidence flow you additionally need
  Chromium + Xvfb + ffmpeg; the engine itself needs none of them.
