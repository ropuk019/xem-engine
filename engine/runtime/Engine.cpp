#include "runtime/Engine.h"
#include "core/Fs.h"
#include "core/Log.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

namespace xem {

JVal Telemetry::toJson() const {
    JVal o = JVal::object();
    o.set("frame", frame);
    o.set("time", time);
    o.set("fps", fps);
    o.set("frame_ms_avg", frameMsAvg);
    o.set("frame_ms_max", frameMsMax);
    o.set("draw_calls", drawCalls);
    o.set("triangles", triangles);
    o.set("entities", entities);
    o.set("particles", particles);
    o.set("physics_bodies", physicsBodies);
    o.set("contacts", contacts);
    o.set("lua_memory_kb", (int64_t)luaMemoryKb);
    o.set("audio_voices", audioVoices);
    o.set("state", state);
    return o;
}

Engine::Engine() {
    renderer.setAssetRoot("assets");
    nav.configure({0, 0, 0}, 80, 80, 1.0f);
}

Engine::~Engine() {
    try {
        if (playing) stop();
    } catch (...) {
    }
}

// ---------------------------------------------------------------------------
// Project creation / opening
// ---------------------------------------------------------------------------
static void addDefaultSceneContent(Scene& s, const std::string& templateName) {
    Entity cam = s.createEntity("MainCamera");
    s.registry.add<CameraComp>(cam);
    s.registry.add<AudioListenerComp>(cam);
    if (auto* t = s.registry.get<Transform>(cam)) {
        t->position = {0, 6, 11};
        t->rotation = {-rad(18), 0, 0};
    }

    Entity sun = s.createEntity("Sun");
    auto& l = s.registry.add<LightComp>(sun);
    l.type = 0;
    l.intensity = 1.5f;
    l.castShadow = true;
    l.color = {1.0f, 0.96f, 0.88f};
    if (auto* t = s.registry.get<Transform>(sun)) t->rotation = {rad(55), rad(-35), 0};

    Entity ground = s.createEntity("Ground");
    if (auto* t = s.registry.get<Transform>(ground)) t->position = {0, -.5f, 0};
    auto& mr = s.registry.add<MeshRenderer>(ground);
    mr.mesh = "cube";
    mr.material = "ground";
    if (auto* gt = s.registry.get<Transform>(ground)) gt->scale = {40, 1, 40};
    auto& col = s.registry.add<Collider>(ground);
    col.halfExtents = {.5f, .5f, .5f};

    if (templateName == "2d") {
        auto* camC = s.registry.get<CameraComp>(cam);
        camC->orthographic = true;
        camC->orthoSize = 6;
        if (auto* t = s.registry.get<Transform>(cam)) {
            t->position = {0, 0, 10};
            t->rotation = {0, 0, 0};
        }
        Entity q = s.createEntity("Sprite");
        if (auto* t = s.registry.get<Transform>(q)) t->position = {0, 0, 0};
        auto& sr = s.registry.add<SpriteRenderer>(q);
        sr.size = {2, 2};
        sr.color = {0.3f, 0.8f, 1.0f, 1};
        return;
    }

    Entity cube = s.createEntity("SpinCube");
    if (auto* t = s.registry.get<Transform>(cube)) t->position = {0, 1, 0};
    auto& cmr = s.registry.add<MeshRenderer>(cube);
    cmr.mesh = "cube";
    cmr.material = "player";
    auto& cc = s.registry.add<Collider>(cube);
    cc.halfExtents = {.5f, .5f, .5f};
    auto& rb = s.registry.add<RigidBody>(cube);
    rb.mass = 1;
}

Result<void> Engine::createProject(const std::string& root, const std::string& name,
                                   const std::string& templ) {
    if (fs::exists(root) && fs::isDirectory(root)) {
        auto kids = fs::listDir(root);
        if (kids && !kids.value.empty())
            return Result<void>::Fail("DIR_NOT_EMPTY", "Target directory exists and is not empty: " + root,
                                      "Choose a new directory name.");
    }
    for (const char* d : {"scenes", "scripts", "assets/materials", "tests", "docs"})
        fs::makeDirs(fs::join(root, d));

    ProjectManifest m = ProjectManifest::loadOrDefault(root, name);
    m.doc.set("description", "XEM Engine project: " + name);

    // Build the start scene.
    Scene scene;
    scene.name = "Main";
    addDefaultSceneContent(scene, templ);
    std::string sceneRel = "scenes/main.json";
    auto sr = scene.saveFile(fs::join(root, sceneRel));
    if (!sr) return sr;

    // Default script.
    std::string script = R"LUA(-- main.lua - XEM Engine starter script
function Start()
    xem.log("Hello from " .. xem.project.name())
end

function Update(self, dt)
    local e = xem.entity.find("SpinCube")
    if e then
        local r = xem.transform.getRotation(e)
        xem.transform.setRotation(e, { r[1], r[2] + dt * 1.2, r[3] })
    end
end
)LUA";
    fs::writeText(fs::join(root, "scripts/main.lua"), script);

    // Attach the script to the cube.
    {
        Scene loaded;
        loaded.loadFile(fs::join(root, sceneRel));
        Entity cube = loaded.registry.findByName("SpinCube");
        if (cube.valid()) {
            auto& sc = loaded.registry.add<ScriptComp>(cube);
            sc.path = "scripts/main.lua";
        }
        loaded.saveFile(fs::join(root, sceneRel));
    }

    // Smoke test scenario.
    JVal scenario = JVal::object();
    scenario.set("name", "starter-smoke");
    scenario.set("max_frames", 120);
    scenario.set("fixed_dt", 1.0 / 60.0);
    JVal shots = JVal::array();
    JVal shot = JVal::object();
    shot.set("frame", 90);
    shot.set("path", "evidence-starter.png");
    shots.push(std::move(shot));
    scenario.set("screenshots", std::move(shots));
    JVal asserts = JVal::array();
    JVal a1 = JVal::object();
    a1.set("type", "entity_exists");
    a1.set("target", "SpinCube");
    asserts.push(std::move(a1));
    scenario.set("assertions", std::move(asserts));
    fs::writeText(fs::join(root, "tests/smoke.json"), scenario.dump(2));

    m.rescan();
    m.save();
    XEM_LOG("project", "Created project '" + name + "' at " + root);
    return Result<void>::Ok();
}

Result<void> Engine::openProject(const std::string& rootIn) {
    std::string root = fs::absolute(rootIn);
    auto m = ProjectManifest::load(root);
    if (!m) return Result<void>::Fail(m.error.code, m.error.message, m.error.suggestedAction);
    manifest = std::move(m.value);
    manifest.root = root;

    activeScenePath = manifest.startScenePath();
    auto loaded = Scene();
    auto lr = loaded.loadFile(fs::join(root, activeScenePath));
    if (!lr) {
        // Fall back to first scene on disk.
        if (const JVal* scenes = manifest.doc.find("scenes"); scenes && !scenes->a.empty()) {
            activeScenePath = scenes->a[0].find("path")->asString();
            lr = loaded.loadFile(fs::join(root, activeScenePath));
        }
        if (!lr) return lr;
    }
    scene = std::move(loaded);

    input.configureActions(manifest.doc.find("input") ? *manifest.doc.find("input") : JVal());
    renderer.setAssetRoot(fs::join(root, "assets"));
    nav.configure({0, 0, 0}, 90, 90, 1.0f);
    clips = parseAnimClips(scene.settings.find("animations") ? *scene.settings.find("animations")
                                                            : JVal());
    XEM_LOG("project", "Opened '" + manifest.name() + "' scene=" + activeScenePath +
                           " entities=" + std::to_string(scene.registry.entityCount()));
    return Result<void>::Ok();
}

Result<void> Engine::saveProject() {
    auto sr = saveScene();
    if (!sr) return sr;
    manifest.rescan();
    return manifest.save();
}

Result<void> Engine::newScene(const std::string& name) {
    Scene fresh;
    fresh.name = name;
    addDefaultSceneContent(fresh, "empty");
    std::string file = "scenes/" + name + ".json";
    auto r = fresh.saveFile(fs::join(manifest.root, file));
    if (!r) return r;
    scene = std::move(fresh);
    activeScenePath = file;
    manifest.rescan();
    manifest.save();
    return Result<void>::Ok();
}

Result<void> Engine::loadSceneFile(const std::string& relPath) {
    std::string rel = relPath;
    if (!fs::extension(rel).size()) rel = "scenes/" + rel + ".json";
    auto r = scene.loadFile(fs::join(manifest.root, rel));
    if (!r) return r;
    activeScenePath = rel;
    clips = parseAnimClips(scene.settings.find("animations") ? *scene.settings.find("animations")
                                                            : JVal());
    return Result<void>::Ok();
}

Result<void> Engine::saveScene() {
    if (activeScenePath.empty()) activeScenePath = "scenes/main.json";
    std::string abs = fs::join(manifest.root, activeScenePath);
    auto r = scene.saveFile(abs);
    if (!r) return r;
    manifest.rescan();
    return Result<void>::Ok();
}

void Engine::runValidation() {
    diagnostics.clear();
    Validator::validateProject(manifest.root, diagnostics);
}

// ---------------------------------------------------------------------------
// Play mode
// ---------------------------------------------------------------------------
Result<void> Engine::play() {
    if (playing) stop();
    editSnapshot = scene.toJson().dumpCompact();

    playing = true;
    gameState = "playing";
    botHealing = false;
    botAttackCd = botAttackHold = botJumpCd = 0;
    frameCount = 0;
    elapsed = 0;
    frameMsHistory.clear();
    scriptRefs.clear();
    input.reset();
    input.configureActions(manifest.doc.find("input") ? *manifest.doc.find("input") : JVal());

    audio.stopAll();
    audio.recorded.clear();
    audio.setListener({0, 5, -8}, {0, 0, 1}, {0, 1, 0});

    clips = parseAnimClips(scene.settings.find("animations") ? *scene.settings.find("animations")
                                                            : JVal());
    nav.configure({0, 0, 0}, 90, 90, 1.0f);
    nav.rasterizeSceneObstacles(scene);

    lua = std::make_unique<LuaEngine>(64u * 1024 * 1024);
    registerBindings();
    startScripts();

    telemetry.state = "playing";
    XEM_LOG("runtime", "Play started: " + manifest.name());
    return Result<void>::Ok();
}

void Engine::stop() {
    if (!playing) {
        lua.reset();
        return;
    }
    playing = false;
    gameState = "edit";
    scriptRefs.clear();
    lua.reset();
    audio.stopAll();
    renderer.debug.clear();

    if (!editSnapshot.empty()) {
        auto parsed = JVal::parse(editSnapshot);
        if (parsed) scene.loadJson(parsed.value);
        editSnapshot.clear();
    }
    scene.updateTransforms();
    telemetry.state = "edit";
    XEM_LOG("runtime", "Play stopped; edit scene restored.");
}

// ---------------------------------------------------------------------------
// Per-frame systems
// ---------------------------------------------------------------------------
void Engine::updateParticles(float dt) {
    for (Entity e : scene.registry.allEntities()) {
        auto* em = scene.registry.get<ParticleEmitterComp>(e);
        auto* tr = scene.registry.get<Transform>(e);
        if (!em || !tr) continue;
        Vec3 origin = scene.worldPosition(e);
        if (em->emitting) {
            em->accumulator += em->rate * dt;
            while (em->accumulator >= 1.0f && (int)em->particles.size() < em->maxParticles) {
                em->accumulator -= 1.0f;
                Particle p;
                p.position = origin;
                p.velocity = em->velocity + Vec3{Rng(frameCount + e.id).range(-1, 1),
                                                 Rng(frameCount * 3 + e.id).range(-1, 1),
                                                 Rng(frameCount * 7 + e.id).range(-1, 1)} *
                                                em->velocityRandom;
                p.maxLife = em->lifetime * Rng(frameCount + (u64)em->particles.size()).range(.7f, 1.2f);
                p.life = p.maxLife;
                p.size = em->sizeStart;
                p.color = em->colorStart;
                em->particles.push_back(p);
            }
        }
        for (Particle& p : em->particles) {
            p.life -= dt;
            p.velocity.y -= 2.0f * dt; // light gravity for sparks
            p.position = p.position + p.velocity * dt;
            float t = 1.0f - clampv(p.life / p.maxLife, 0.f, 1.f);
            p.size = lerpf(em->sizeStart, em->sizeEnd, t);
            Vec3 rgb = Vec3::lerp(em->colorStart.xyz(), em->colorEnd.xyz(), t);
            p.color = {rgb.x, rgb.y, rgb.z, lerpf(em->colorStart.w, em->colorEnd.w, t)};
        }
        em->particles.erase(std::remove_if(em->particles.begin(), em->particles.end(),
                                           [](const Particle& p) { return p.life <= 0; }),
                            em->particles.end());
    }
}

void Engine::updateNavAgents(float dt) {
    for (Entity e : scene.registry.allEntities()) {
        auto* agent = scene.registry.get<NavAgentComp>(e);
        auto* cc = scene.registry.get<CharacterControllerComp>(e);
        auto* tr = scene.registry.get<Transform>(e);
        if (!agent || !cc || !tr || !agent->hasTarget) continue;

        agent->repathTimer -= dt;
        if (agent->path.empty() || agent->repathTimer <= 0) {
            agent->repathTimer = agent->repathInterval;
            agent->path = nav.findPath(tr->position, agent->target);
            agent->pathIndex = 0;
        }
        if (agent->pathIndex >= (int)agent->path.size()) continue;
        Vec3 goal = agent->path[agent->pathIndex];
        Vec3 d = goal - tr->position;
        d.y = 0;
        if (d.length() < 0.6f) {
            ++agent->pathIndex;
            continue;
        }
        float scale = cc->moveSpeed > 1e-4f ? clampv(agent->speed / cc->moveSpeed, 0.f, 1.f) : 1.0f;
        Vec3 wish = d.normalized() * scale;
        physics.moveCharacter(scene, e, wish, false, dt);
    }
}

void Engine::updateTelemetry(float dt) {
    telemetry.frame = frameCount;
    telemetry.time = elapsed;
    float instFps = dt > 1e-5f ? 1.0f / dt : 0;
    telemetry.fps = telemetry.fps == 0 ? instFps : telemetry.fps * .9f + instFps * .1f;
    if (!frameMsHistory.empty()) {
        float sum = 0, mx = 0;
        for (float v : frameMsHistory) { sum += v; mx = std::max(mx, v); }
        telemetry.frameMsAvg = sum / frameMsHistory.size();
        telemetry.frameMsMax = mx;
    }
    telemetry.entities = (int)scene.registry.entityCount();
    telemetry.physicsBodies = physics.bodyCount;
    telemetry.contacts = physics.contactCount;
    telemetry.luaMemoryKb = lua ? lua->memoryUsed() / 1024 : 0;
    telemetry.audioVoices = (int)audio.voices.size();
    int particles = 0;
    for (Entity e : scene.registry.allEntities())
        if (auto* pe = scene.registry.get<ParticleEmitterComp>(e))
            particles += (int)pe->particles.size();
    telemetry.particles = particles;
    telemetry.state = gameState;
}

void Engine::tick(float dtRaw) {
    float dt = std::min(dtRaw, 0.05f) * timeScale;
    currentDt = dt;
    u64 t0 = nowMicros();
    ++frameCount;
    elapsed += dt;

    if (playing) {
        renderer.debug.clear();
        if (lua) lua->setDeadline(80 * 1000); // 80ms script budget per frame
        updateScripts(dt);
        if (restartRequested) {
            restartRequested = false;
            stop();
            play();
            input.endFrame();
            return;
        }
        updateNavAgents(dt);
        updateParticles(dt);
        physics.step(scene, dt);
        physics.separateCharacters(scene);

        // Deliver collision events to scripted entities.
        for (const ContactEvent& ev : physics.events) {
            dispatchCollision(ev.a, ev.b, ev.trigger);
            dispatchCollision(ev.b, ev.a, ev.trigger);
        }

        animSystem.update(scene, clips, dt);
        scene.updateTransforms();

        // Audio listener follows the player/camera.
        Entity listenerE = INVALID_ENTITY;
        for (Entity e : scene.registry.allEntities())
            if (scene.registry.has<AudioListenerComp>(e)) { listenerE = e; break; }
        if (listenerE.valid()) {
            Vec3 p = scene.worldPosition(listenerE);
            Vec3 fwd{0, 0, 1};
            if (auto* t = scene.registry.get<Transform>(listenerE)) {
                Vec3 r = t->rotation;
                fwd = {-std::sin(r.y) * std::cos(r.x), std::sin(r.x),
                       -std::cos(r.y) * std::cos(r.x)};
            }
            audio.setListener(p, fwd, {0, 1, 0});
        }
        audio.advance(dt);
        updateTelemetry(dt);
    }

    input.endFrame();
    float ms = (nowMicros() - t0) / 1000.0f;
    frameMsHistory.push_back(ms);
    if (frameMsHistory.size() > 240) frameMsHistory.erase(frameMsHistory.begin());
}

Image& Engine::renderFrame() {
    Image& img = renderer.render(scene);
    ui.draw(scene, img);
    telemetry.drawCalls = renderer.stats.drawCalls;
    telemetry.triangles = renderer.stats.triangles;
    return img;
}

Result<std::string> Engine::capture(const std::string& path) {
    renderFrame();
    if (!renderer.frame.savePng(path))
        return Result<std::string>::Fail("CAPTURE_FAILED", "Could not write screenshot: " + path);
    return Result<std::string>::Ok(path);
}

void Engine::advanceRealtime() {
    u64 now = nowMicros();
    if (lastWallMicros == 0) lastWallMicros = now;
    float dt = (now - lastWallMicros) / 1'000'000.0f;
    lastWallMicros = now;
    dt = clampv(dt, 0.001f, 0.1f);
    if (playing) tick(dt);
    renderFrame();
}

void Engine::scriptLog(const std::string& msg) {
    XEM_LOG("script", msg);
}

void Engine::fireUiClick(Entity e) {
    auto* ui = scene.registry.get<UIElementComp>(e);
    if (!ui || ui->onClick.empty() || !lua) return;
    lua_State* L = lua->state();
    lua_getglobal(L, ui->onClick.c_str());
    if (lua_isfunction(L, -1)) {
        if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
            std::string err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "click error";
            XEM_WARN("script", "UI click handler: " + err);
            lua_pop(L, 1);
        }
    } else {
        lua_pop(L, 1);
    }
}

} // namespace xem
