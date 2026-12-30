# XEM Engine architecture

## Principles

1. **Agents are first-class users.** Every subsystem is reachable through the
   validated tool registry; the CLI, HTTP editor and JSONL agent protocol all
   dispatch through the same `ToolRegistry::call`.
2. **One source of truth per concept.** Component reflection drives agent
   inspection, scene serialization and editor property editing, so the API
   cannot drift from the on-disk format.
3. **No GPU or network required.** The renderer and audio mixer are CPU
   implementations; the engine runs headless in CI and on phones.
4. **Determinism where it matters.** World generation, RNG and noise are
   seed-driven; playtests use fixed timesteps.

## Module map (`engine/`)

| Module | Responsibility | Key types |
|---|---|---|
| `core` | math, JSON, logging, filesystem (sandboxed paths) | `Vec3/Mat4`, `JVal`, `Log`, `fs::` |
| `ecs` | entities, sparse-dense component pools, reflection | `Registry`, `ComponentRegistry` |
| `scene` | scene graph, hierarchy transforms, JSON save/load, project manifest | `Scene`, `ProjectManifest` |
| `render` | assets (meshes/textures/materials, glTF/.xemmesh), software rasterizer, scene renderer | `Renderer`, `Rasterizer`, `RenderCache` |
| `physics` | 3D rigid bodies/characters/raycasts, terrain sampling; 2D bodies/joints | `PhysicsWorld`, `Physics2D` |
| `nav` | grid A* + string-pulling smoothing | `GridNav` |
| `anim` | keyframe clips, events, crossfade mixer, FSM | `AnimSystem`, `StateMachine` |
| `audio` | WAV load, spatial mixing, synth SFX, WAV export | `AudioEngine` |
| `input` | action mapping + injected input (headless playtests) | `InputState` |
| `ai` | behavior trees | `ai::Selector/Sequence/Condition/Action` |
| `ui` | screen-space UI elements + hit testing | `UIRenderer` |
| `net` | UDP sockets (POSIX/WinSock) | `net::UdpSocket` |
| `scripting` | sandboxed Lua 5.4 (memory cap, instruction deadline, no io/os) | `LuaEngine` |
| `worldgen` | deterministic field/dungeon/terrain generation | `WorldGenerator` |
| `diagnostics` | structured validation of projects/scenes/scripts/assets | `Validator`, `DiagnosticCollector` |
| `runtime` | `Engine` facade: project lifecycle, play mode, frame loop, Lua bindings, playtest scenarios, export | `Engine`, `ScenarioResult` |
| `agent` | 36 tools, JSONL + JSON-RPC + HTTP dispatch, CLI | `ToolRegistry`, `AgentServer`, `runCli` |
| `editor` | embedded web editor assets | `embeddedFiles()` |

Dependencies flow downward only: `agent → runtime → subsystems → core`.
No subsystem depends on the editor or the agent layer.

## Runtime frame (`Engine::tick`)

1. Script `Update(self, dt)` (80 ms budget, sandboxed).
2. Navigation agents (A* repath + `moveCharacter`).
3. Particles, rigid-body step, character separation, collision events →
   Lua `OnCollision(self, other, isTrigger)`.
4. Animation sampling (crossfades, events).
5. Audio listener sync + mix advance; telemetry update.

Play mode snapshots the edit scene and restores it on stop, so agents can
experiment freely. `xem.game.restart()` re-enters play from the snapshot.

## Rendering pipeline

`Renderer::render` → per-frame: camera setup (perspective/ortho), light
collection, sky gradient + fog, directional shadow-map pass (casters only),
frustum-culled opaque pass, sprites, particle billboards, debug overlay;
`UIRenderer` composites UI afterwards.

`Rasterizer` does homogeneous clip-space frustum clipping
(Sutherland–Hodgman against all six planes), then perspective-correct
interpolation of world position/normal/UV and clip-space z, per-fragment
lighting (directional/point/spot, Blinn spec, PCF 3×3 shadows, fog).

## Scene format

Scenes are JSON (`scenes/*.json`): entities with components serialized via
the reflection layer. `xem.project.json` is the machine-readable manifest;
its scene/script/asset registries are re-scanned from disk
(`ProjectManifest::rescan`), so it cannot drift from the files.

## Determinism & testing

- `Rng` (xorshift64*) and `ValueNoise` drive generation and particle jitter.
- Playtests run fixed-`dt` scenarios (`tests/*.json`) with scripted input or
  the built-in survival bot (`--bot survival`), assertions, screenshots,
  frame recording and audio export.
- `xem_tests` (20 cases) covers math/JSON/ECS/physics/nav/animation/Lua
  sandbox/renderer/worldgen plus project/agent/playtest integration.
