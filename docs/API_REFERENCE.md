# API reference (selected)

Full headers are the reference; this page lists the main entry points.

## C++ engine facade (`engine/runtime/Engine.h`)

```cpp
Engine e;
e.createProject(root, name, "empty" /* or "2d" */);
e.openProject(root);
e.play();            // snapshot edit scene, start scripts/systems
e.tick(1/60.f);      // fixed-step simulation
Image& img = e.renderFrame();
e.capture("shot.png");
e.stop();            // restore edit scene
e.runScenario(scenarioJson, reportDir);   // playtest
e.exportBuild("package" /* or "android" */, outDir);
```

## Scene / ECS

```cpp
Scene scene;
Entity player = scene.createEntity("Player");
scene.registry.add<CharacterControllerComp>(player);
scene.registry.add<HealthComp>(player, {100, 100, false});
scene.setParent(child, player);
scene.updateTransforms();
scene.saveFile("scenes/main.json"); scene.loadFile(path);
ComponentRegistry::instance().get("Transform")->setProp(reg, e, "position", jsonArray);
```

## Renderer

```cpp
Renderer r; r.setResolution(640, 360); r.setQuality(2); // 0 low .. 3 ultra
Image& frame = r.render(scene);          // RGBA8, includes stats
r.frame.savePng("frame.png");
```

## Physics

```cpp
PhysicsWorld pw;
pw.moveCharacter(scene, player, wishDir, jumpPressed, dt);
pw.step(scene, dt);                      // rigid bodies + contacts
RayHit hit = pw.raycast(scene, origin, dir, 100);
Physics2D p2; p2.step(scene, dt);        // 2D bodies + joints
```

## Navigation / animation / audio

```cpp
GridNav nav; nav.configure(center, 90, 90, 1.0f); nav.rasterizeSceneObstacles(scene);
auto path = nav.findPath(start, goal);
AnimSystem anim; anim.update(scene, clips, dt);  // clips from scene.settings.animations
AudioEngine audio; audio.play("jump", {.volume=.8f}); audio.advance(dt);
AudioEngine::saveWav("mix.wav", audio.recorded, audio.sampleRate);
```

## Lua (`xem.*`)

See [AGENT_SDK.md](AGENT_SDK.md). Scripts are sandboxed (no io/os), with a
memory cap and per-frame deadline; handler convention is
`Start(self)` / `Update(self, dt)` / `OnCollision(self, other, isTrigger)`
(global functions are auto-bound into per-entity instances).
