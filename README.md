# XEM ENGINE

**AI-native lightweight game engine** — a real, reusable 2D/3D engine written in
C++20 with one design goal: autonomous AI agents (and humans) can create,
inspect, debug, playtest and export a complete game through one validated,
machine-readable surface.

- One dependency-free native core (`libxem_engine.a`): ECS scene graph,
  software rasterizer (perspective-correct, z-buffer, shadow maps, fog),
  3D physics + 2D physics, grid A* navigation, animation clips/state machines,
  sandboxed Lua 5.4 scripting, software audio mixer, procedural world
  generation, diagnostics, and a real UDP networking module.
- **36 agent tools** over JSONL stdio, JSON-RPC 2.0/HTTP, and a CLI
  (`xem new|serve|agent|run|test|inspect|validate|shot|export|tools|doctor`).
- A zero-install **web editor** served by the engine binary itself
  (hierarchy, inspector, live viewport, agent console, diagnostics).
- **XEM Survival** demo game (third-person 3D survival: move/jump, enemies with
  navigation + combat, gems, campfire healing, day/night cycle, win/lose,
  restart) that is also driven autonomously by the built-in playtest bot.
- Android arm64 APK packaging (JNI native runtime) via
  `scripts/build_android_apk.sh`.

## Quick start

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2          # or -j1 on small machines
./build/bin/xem_tests            # 20/20 tests
./build/bin/xem doctor

./build/bin/xem new MyGame --dir ./MyGame
./build/bin/xem validate ./MyGame
./build/bin/xem serve demos/xem-survival --port 8787
#   open http://127.0.0.1:8787/  (web editor)

./build/bin/xem run demos/xem-survival --scenario demos/xem-survival/tests/survival.json
./build/bin/xem test demos/xem-survival
```

Build the demo from scratch (through the agent protocol):

```bash
python3 scripts/build_survival_demo.py
cmake --build build --target xem_bench && ./build/bin/xem_bench
bash scripts/build_android_apk.sh demos/xem-survival   # APK in dist/
```

## Agent protocol (the short version)

```bash
printf '%s\n' \
  '{"id":1,"tool":"project.open","params":{"path":"demos/xem-survival"}}' \
  '{"id":2,"tool":"entity.list","params":{}}' \
  '{"id":3,"tool":"component.update","params":{"entity_id":"Player","component":"Transform","property":"position","value":[1,2,3]}}' \
  | ./build/bin/xem agent
```

Every call returns `{success, operation, ...}` or
`{success:false, error_code, message, suggested_action}`. See
[AGENT_SDK.md](docs/AGENT_SDK.md) and [AGENT_TOOLS.md](docs/AGENT_TOOLS.md).

## Layout

```
engine/    core, ecs, scene, render, physics, nav, anim, audio, input,
           ai, ui, net, scripting, diagnostics, agent, runtime, editor, worldgen
cli/       xem entry point
tests/     unit + integration (xem_tests), performance (xem_bench)
demos/xem-survival/   playable demo project
android/   JNI runtime + Java shell
scripts/   demo builder, web asset embedder, Android APK builder
docs/      documentation + acceptance audit
evidence/  screenshots, recording, logs, reports from real runs
third_party/ lua 5.4.7, stb (vendored, no downloads needed to build)
```

## Honest limitations

- Rendering is a **CPU software rasterizer** (no GPU backend, no Vulkan/bgfx).
  It is a real pipeline (clipping → rasterize → lighting/shadows), but slower
  than GPU rendering; benchmarks are in [TESTING.md](docs/TESTING.md).
- Physics is a compact impulse solver (not Jolt/Box2D): rigid bodies, capsules,
  characters, raycasts, triggers, terrain sampling, 2D bodies/joints.
- The editor is a **web UI served by the binary** (not Dear ImGui/an in-process
  desktop editor). It is fully functional against the same tool API.
- Windows/macOS builds are **not verified** in this repo (Linux + Android
  arm64 are). See [ACCEPTANCE](docs/ACCEPTANCE.md) for per-item statuses.
- The Android APK builds and is signature-verified, but was **not run on a
  device/emulator** during development (no device attached).

License: MIT (see LICENSE). Vendored Lua (MIT) and stb (public domain/MIT).

Repository: https://github.com/ropuk019/xem-engine ·
Demo video: `evidence/recordings/xem-engine-demo.mp4` ·
Audit: [docs/ACCEPTANCE.md](docs/ACCEPTANCE.md)
