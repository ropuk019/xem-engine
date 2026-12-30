# Agent tools reference

36 tools. Retrieve schemas live with `tool` listing: `GET /api/tools`,
JSON-RPC `tools/list`, or `xem tools`. Component property schemas come from
`component.registry`.

## Project & scenes

| Tool | Purpose |
|---|---|
| `project.create` | create + open a project (`name`, `path`, `template`) |
| `project.open` | open a project directory |
| `project.inspect` | metadata, registries, live counts, platform |
| `manifest.inspect` | raw `xem.project.json` document |
| `scene.create` / `scene.load` / `scene.save` | scene lifecycle |
| `scene.inspect` | full hierarchy + every component value |

## Entities & components

| Tool | Purpose |
|---|---|
| `entity.create` | create (`name`, optional `parent`, `components`) |
| `entity.delete` | delete subtree |
| `entity.list` | ids, names, component types |
| `entity.inspect` | one entity, all component data |
| `component.registry` | all component types + property schemas |
| `component.add` / `component.remove` | attach/detach |
| `component.inspect` | read one component (or all) |
| `component.update` | validated writes (`properties{}` or `property`+`value`) |

Built-in components: Transform, MeshRenderer, SpriteRenderer, Camera, Light,
RigidBody, Collider, AudioSource, AudioListener, Animator,
CharacterController, NavigationAgent, ParticleEmitter, Script, UIElement,
Tilemap, Terrain, Health, Inventory, Pickup, Hierarchy.

## Assets, materials, scripts, world

| Tool | Purpose |
|---|---|
| `asset.import` | copy a file into `assets/` (sandboxed) |
| `asset.inspect` | registry list or one asset’s metadata |
| `material.create` | write `assets/materials/<name>.json` |
| `script.create` | create Lua script (content or template) |
| `script.compile` | syntax-check without running |
| `world.generate` | deterministic `field` / `dungeon` / `terrain` (`seed`, `area`, `density`, `rooms`) |

## Physics, animation, audio

| Tool | Purpose |
|---|---|
| `physics.inspect` | gravity, body/contact counts, dynamic states |
| `physics.raycast` | ray vs colliders + terrain |
| `animation.play` | play/crossfade a clip on an entity |
| `audio.play` | play a clip (2D or spatial) |

## Runtime, tests, build

| Tool | Purpose |
|---|---|
| `game.run` | start play, or run a scenario (inline or `scenario_path`) and return its report |
| `game.stop` | stop play, restore edit scene |
| `game.input` | inject a held/released key or action |
| `game.capture` | render + save PNG screenshot |
| `game.telemetry` | FPS, frame ms, draw calls, physics, Lua memory, audio voices |
| `test.run` | run scenario(s); reports under `.xem/test-runs/` |
| `diagnostics.inspect` | structured validation (errors/warnings with ids + suggestions) |
| `build.export` | `target: package` (runtime zip) or `android` (APK via on-device toolchain) |
| `system.doctor` | engine features/environment |

## Scenario format

```json
{
  "name": "smoke", "max_frames": 600, "fixed_dt": 0.0166667,
  "bot": "survival",
  "inputs": [{"frame": 10, "key": "W", "down": true}, {"frame": 40, "press": "Space"}],
  "screenshots": [{"frame": 300, "path": "shot.png"}],
  "record_frames": "/abs/dir", "record_every": 2,
  "assertions": [
    {"type": "entity_exists", "target": "Player"},
    {"type": "component", "entity": "Player", "component": "Health", "property": "current", "op": ">", "value": 0},
    {"type": "game_state", "value": "playing"},
    {"type": "enemies_defeated_min", "value": 1}
  ]
}
```

Reports (`scenario-report.json`) include per-assertion results, screenshots,
telemetry and frame count; the run's mixed audio is exported as
`gameplay-audio.wav` next to the report when a report dir is given.
