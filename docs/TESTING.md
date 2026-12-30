# Testing

## Test suite

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DXEM_BUILD_TESTS=ON -DXEM_BUILD_BENCH=ON
cmake --build build -j1
./build/bin/xem_tests            # 20/20 passed (this repo state)
./build/bin/xem_tests physics    # substring filter
ctest --test-dir build           # same binary via CTest
```

Coverage (all cases actually execute; nothing is mocked):

- **Unit**: math/matrices/rays, JSON parse/dump/errors, ECS pools+hierarchy+
  reflection round-trip, scene serialization + transform propagation,
  deterministic RNG/noise, input actions/edges, audio synth+mix+WAV round-trip.
- **Systems**: rigid-body landing, character move/jump, raycast + 2D landing,
  A* detour + sealed-map failure, animation clips/events + FSM + behavior
  tree, Lua sandbox (io/os absent, deadline timeout, memory cap), renderer
  reference-cube depth regression, worldgen determinism.
- **Integration**: project create → agent entity/component ops → save/reload →
  scenario playtest (frames recorded + report files) → Lua scripts actually
  rotating the starter cube; validator catching broken scripts + missing
  meshes.

## Playtests

```bash
./build/bin/xem test demos/xem-survival
./build/bin/xem run demos/xem-survival --scenario demos/xem-survival/tests/survival.json
```

Scenario reports (assertions, screenshots, telemetry, `gameplay-audio.wav`)
land in `.xem/test-runs/<name>/` or the `--out` dir. The survival bot
(`--bot survival`) drives the demo through the real input API: it collects
gems, fights enemies via the player script’s raycast, heals at the campfire,
and jumps periodically.

Latest recorded survival run: **state `playing` after 3600 frames (60 s),
4/4 assertions passed** (see `evidence/test-runs/survival/scenario-report.json`).

## Benchmarks

```bash
./build/bin/xem_bench
```

Representative output on the development phone (aarch64, software rendering):

```json
{
  "ecs_100k_create_query_destroy_s": 0.26,
  "physics_300_bodies_300_steps_s": 1.06,
  "render_200_objects_20_frames_s": 2.27,
  "render_frame_ms": 113.5,
  "render_draw_calls": 186,
  "render_triangles": 30600,
  "json_parse_100k_docs_s": 0.91,
  "worldgen_field_s": 0.004,
  "worldgen_entities": 243
}
```

The renderer is CPU software rasterization with shadow mapping; frame times
scale with resolution/pixel coverage. Simulation (physics/scripts) runs at
~1–3 ms/frame for the demo scene.
