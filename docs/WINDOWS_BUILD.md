# Windows build (unverified)

> Status: **NOT SUPPORTED / NOT TESTED** in this repo. The engine was
> developed and verified on Linux/Android(arm64). Windows-specific code paths
> (WinSock in `engine/net`, `/proc/self/exe` fallback in export) are guarded
> by `#if defined(_WIN32)`, but no Windows build has been compiled yet.

Expected procedure once verified:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -DXEM_BUILD_TESTS=ON
cmake --build build --config Release -j2
build\bin\Release\xem_tests.exe
build\bin\Release\xem.exe doctor
```

Known likely issues to fix on first Windows pass:

- Termux/Linux shell scripts (`scripts/*.sh`, `run.sh` in exports) need Git
  Bash or WSL.
- `std::system("zip ...")` in export assumes a `zip` on PATH.
- Path separators in project tooling assume `/` (works in most Windows APIs,
  but verify manifest/scene paths).

Contributions that add a Windows CI job (`.github/workflows/ci.yml` has a
`windows-latest` best-effort job) are welcome; claims will be updated when a
green Windows build exists.
