# Editor guide

Run the editor with:

```bash
./build/bin/xem serve <project> --port 8787
# open http://127.0.0.1:8787/
```

The editor is a web UI embedded in the `xem` binary (no build step, works
offline). It talks to the engine only through the `/rpc` tool API above, so
everything you do in the editor is something an agent can do too.

## Panels

- **Top bar** — Play/Stop (play mode with edit-scene restore), Refresh frame,
  Save scene, current mode.
- **Scene hierarchy** — all entities with ids; click to select. Create/Delete
  entities by name.
- **Viewport** — live engine frame (polls `/frame.png`; while playing the
  server advances the simulation in real time). Shows the actual rasterized
  scene: geometry, lighting/shadows, particles, game UI.
- **Inspector** — per-component property editors for the selected entity
  (values are JSON; arrays/objects edited as JSON text). Apply per component
  (validated server-side), remove components, add components from the
  registry dropdown.
- **Agent console** — run any tool by JSON, see structured results; "List
  tools" dumps the full tool schemas.
- **Diagnostics** — one-click project validation with structured errors.
- **Assets** — imported asset registry (paths, types, sizes, hashes).
- **Tests & export** — run all `tests/*.json` scenarios, telemetry snapshot,
  export a runtime package zip.
- **Telemetry** (right panel, while playing) — FPS, frame ms, draw calls,
  triangles, physics bodies/contacts, Lua memory, audio voices.

## Deep links (handy for docs/CI screenshots)

- `?select=Player` — preselect an entity in the inspector.
- `?run=<url-encoded JSON>` — run a tool on load into the agent console.
- `?play=1` — start play mode on load.

## Notes

- The viewport polls; there is no WebSocket push. Polling at ~7 Hz advances
  the simulation in real time (server clamps per-request dt).
- Save scene writes `scenes/<active>.json` and rescans the manifest.
