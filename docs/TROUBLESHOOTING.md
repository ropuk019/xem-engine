# Troubleshooting

## Build

- **`c++: error: unable to execute command: Segmentation fault` (linker)** —
  observed on the development phone under `-j4`. Rebuild serially (`-j1`) or
  with `-j2`; the static libs are small.
- **Missing `third_party/lua` sources** — they are vendored; if you deleted
  them, restore from git (`git checkout -- third_party`) instead of
  downloading.
- **Editor assets stale after editing `engine/editor/web`** — run
  `python3 scripts/embed_assets.py` and rebuild.

## Runtime

- **`xem run` crashes / no output** — make sure you built the current sources
  (`cmake --build build`). A known fixed bug class: null `inputs` in
  scenarios. Run `./build/bin/xem_tests` to check the build health first.
- **Scripts don’t move anything** — handlers must be named
  `Start(self)` / `Update(self, dt)` (globals are auto-bound). Check stderr
  for `[warn][script] ...` lines; `xem validate` catches syntax errors.
- **`math.atan2` is nil** — Lua 5.4 removed it; use two-arg `math.atan(y, x)`.
- **Scene renders empty/wrong** — check the Camera entity (primary), its
  position/rotation (yaw 0 looks down −Z; pitch is negative to look down),
  and `xem validate` for missing meshes/materials.
- **Editor viewport blank** — the server renders on demand; press
  “Refresh frame”, or check `curl http://127.0.0.1:<port>/frame.png`.
  Killing Chrome abruptly is fine now (SIGPIPE is ignored server-side).

## Agent / HTTP

- **`Method Not Allowed` on GET /** — fixed request-line parsing bug; update.
- **`tool.list` empty** — use `GET /api/tools` (registry auto-registers).

## Android

- **`android.jar` not found** — set `ANDROID_JAR=/path/to/android.jar`
  (platform-35 from dl.google.com works) and re-run the APK script.
- **APK builds but won’t install** — ensure `apksigner verify` passes and
  the `.so` is 4096-aligned (script checks both). Device install itself was
  not tested during development.
