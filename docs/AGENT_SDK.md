# Agent SDK

XEM exposes every engine capability as a validated tool. There are three
transports, all dispatching to the same `ToolRegistry::call`:

| Transport | How | Use |
|---|---|---|
| JSONL stdio | `xem agent [project]` | pipe tool calls, one JSON object per line |
| HTTP | `xem serve [project] --port N`, `POST /rpc` | editor + remote agents |
| JSON-RPC 2.0 | same endpoints, `method`/`params` | MCP-style clients (`initialize`, `tools/list`, `tools/call`, `ping`) |

## Envelope

Request (native): `{"id":1,"tool":"entity.list","params":{}}`
Response: `{"success":true,"operation":"entity.list","entities":[...],"count":4}`
Error: `{"success":false,"operation":"component.update","error_code":"INVALID_COMPONENT","message":"...","suggested_action":"..."}`

Errors are structured and actionable: missing params (`INVALID_PARAMS`),
unknown tools (`TOOL_NOT_FOUND`), invalid components/properties, missing
entities, path escapes (`PATH_ESCAPE` for asset file tools confined to the
project), script compile/runtime errors with file + line.

## Project sandboxing

File-writing tools (`asset.import`, `material.create`, `script.create`,
captures, exports) resolve paths inside the project root via
`fs::confine`; `..` escapes are rejected. Lua runs sandboxed: only
base/table/string/math/utf8/coroutine libraries, no `io`/`os`/`dofile`, a
64 MB allocator cap and an 80 ms/frame instruction deadline.

## Typical autonomous loop

1. `project.create` / `project.open`
2. `scene.inspect` / `entity.list` to understand the world
3. `world.generate`, `entity.create`, `component.update` (schema from
   `component.registry`)
4. `script.create` + `script.compile`
5. `game.run` with a scenario (or `test.run`) → assertions/telemetry/screenshots
6. `diagnostics.inspect` → fix → repeat
7. `build.export` (`package` zip or `android` APK)

## CLI equivalents

`xem new|serve|agent|run|test|inspect|validate|shot|export|tools|doctor`
— see `xem help`. Exit codes: 0 success, 1 validation/test/export failure,
2 usage/open errors.

## Lua gameplay API (`xem.*`)

Scripts define `Start(self)` / `Update(self, dt)` / `OnCollision(self, other, isTrigger)`.

- `xem.log/time/frame`, `xem.project.name()`
- `xem.entity.find/create/destroy/list/exists`
- `xem.transform.get/setPosition|Rotation|Scale`
- `xem.component.get/set/add` (reflection JSON)
- `xem.input.down/pressed/axis`, `xem.character.move`, `xem.physics.raycast`, `xem.nav.findPath`
- `xem.health.get/set/damage`, `xem.inventory.add/count`
- `xem.audio.play`, `xem.ui.setText/setVisible`
- `xem.game.win/lose/state/restart`, `xem.world.setTimeOfDay/getTimeOfDay`
- `xem.debug.line/text`
