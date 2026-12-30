# Acceptance audit (independent re-check)

Repository: https://github.com/ropuk019/xem-engine
Initial commit: `ab2a525e22d0cc794145530feee9c83f312653d4` (XEM Engine 0.1.0)

Statuses: PASS = verified by execution in this repo; PARTIAL = implemented but
coverage/feature gaps remain; FAIL / NOT TESTED / NOT SUPPORTED as marked.
Evidence lives in `evidence/` (logs, screenshots, recording, reports) and in
the test output (`xem_tests`, 20/20).

| # | Requirement | Status | Evidence |
|---|---|---|---|
| 1 | Engine compiles | PASS | `evidence/logs/build-*.log`; fresh CMake+Ninja build |
| 2 | Runtime launches | PASS | `xem serve` HTTP 200s; `xem agent` JSONL session |
| 3 | Renderer works | PASS | `renderer_reference_cube_at_center` pixel test; screenshots |
| 4 | 2D rendering works | PARTIAL | SpriteRenderer/Tilemap render code + `xem new --template 2d`; no dedicated 2D demo screenshot captured |
| 5 | 3D rendering works | PASS | demo screenshots/video; shadow-mapped scene |
| 6 | ECS works | PASS | `ecs_components_hierarchy_and_queries` unit test |
| 7 | Scene save/load works | PASS | integration test save→reopen→position asserted |
| 8 | Physics works | PASS | landing/character/raycast/2D unit tests; demo bot |
| 9 | Animation works | PARTIAL | clips/events/crossfade/FSM tested + used in demo; skeletal/glTF animation import NOT implemented (geometry only) |
| 10 | Audio works | PASS | synth/mix/WAV round-trip test; `gameplay-audio.wav` in video |
| 11 | Asset pipeline works | PARTIAL | PNG/JPEG, glTF geometry, `.xemmesh`, JSON materials load; no KTX2/OBJ/skinned support |
| 12 | Agent API works | PASS | 36 tools via JSONL + JSON-RPC + HTTP (curl-verified) |
| 13 | Agents can inspect projects | PASS | `project.inspect`/`scene.inspect` integration test |
| 14 | Agents can modify entities | PASS | integration test component.update + reload |
| 15 | Agents can create scenes | PASS | `scene.create` tool exercised in tests |
| 16 | Agents can execute gameplay tools | PASS | bot scenario: gems/enemies/health/telemetry asserted |
| 17 | Diagnostics return structured errors | PASS | validator test (broken script + missing mesh detected) |
| 18 | Automated tests execute | PASS | `xem_tests` 20/20, `xem_bench` numbers in TESTING.md |
| 19 | Demo game is playable | PARTIAL | Bot/agent-driven play is real (move/jump/combat/gems/heal/death/restart code paths exercised); human keyboard play in the web editor is not wired (input via agent/bot/CLI scenarios only) |
| 20 | Demo game can be restarted | PARTIAL | Restart implemented (`xem.game.restart`, UI button, tick handling); not covered by an automated win/lose→restart run |
| 21 | Android build succeeds | PASS | `dist/XEMSurvival-android-arm64.apk` (3.7 MB), apksigner-verified, `.so` 4096-aligned |
| 22 | Android runtime on device | NOT TESTED | No device/emulator attached during development (`adb devices` empty) |
| 23 | Desktop build succeeds | PASS (Linux/arm64) | Built+tested on the development device; Windows build NOT SUPPORTED (unverified) |
| 24 | Distribution size measured | PASS | `xem` binary 3.1 MB; APK 3.7 MB; export zip measured in final verification |
| 25 | Documentation matches implementation | PASS | docs/ written against the shipped tool/CLI surface |

## Requirement deltas vs. the original directive (honest)

- Graphics: directive preferred bgfx/Vulkan/GLES. Shipped: CPU software
  rasterizer (real pipeline, no GPU). SDL/Jolt/Box2D/Assimp/ImGui were
  evaluated and deliberately not adopted (size/Android-Termux buildability,
  auditability); equivalents are implemented in-tree.
- Editor: directive preferred Dear ImGui desktop editor. Shipped: embedded
  web editor served by the binary (same tool API), chosen so the editor runs
  identically on phone/desktop/CI.
- Physics: custom impulse solver instead of Jolt/Box2D (see ROADMAP).
- Windows/macOS: not built/verified here.
