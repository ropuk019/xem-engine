# Roadmap

## Done (0.1.0)

- Core engine: ECS + reflection, JSON scenes/manifest, software renderer
  (3D + sprites + particles + UI + debug), 3D/2D physics, A* navigation,
  animation clips/FSM, audio mixer + synth, sandboxed Lua, world generation
  (field/dungeon/terrain), diagnostics, playtest scenarios + bot.
- Agent surface: 36 tools (JSONL/JSON-RPC/HTTP), CLI, web editor.
- XEM Survival demo (playable, bot-driven), evidence screenshots + video.
- Android arm64 APK build (JNI native demo frame), signature-verified.
- 20 automated tests + benchmarks; CI workflow.

## Next

1. **GPU renderer backend** (bgfx/Vulkan/GLES) behind the existing
   `Renderer` interface; keep the CPU rasterizer as fallback/reference.
2. **Device-tested Android runtime**: interactive loop with touch input,
   on-device playtest run in CI/emulator.
3. **Windows build verification** + CI job green on `windows-latest`.
4. Physics quality: continuous collision for fast bodies, capsule-capsule
   contacts, joint solver iterations; navmesh beyond the uniform grid.
5. Asset pipeline: KTX2/texture compression, async loading, glTF skeletal
   animation import (geometry import exists), material editor graphs.
6. Networking beyond UDP sockets: session/replication layer on `net::UdpSocket`.
7. Editor: gizmos, prefab instantiation, animation timeline, profiler charts.

## Known limitations (honest)

- Software rendering is slower than GPU; large scenes need quality scaling.
- Physics is a compact POD solver — stacks/tunneling limits apply at extremes.
- Web editor polls frames (no WebSocket streaming).
- Android APK is a native-render showcase, not yet a full touch game loop.
