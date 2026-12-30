#include "runtime/Engine.h"
#include "core/Fs.h"

namespace xem {

static void applyKeyOrAction(Engine& e, const std::string& keyOrAction, bool down) {
    // Resolve action name to its first bound key, otherwise treat as a key.
    std::string key = keyOrAction;
    auto it = e.input.actions.find(keyOrAction);
    if (it != e.input.actions.end() && !it->second.empty()) key = it->second[0];
    e.input.setKey(key, down);
}

void Engine::applyScenarioInput(const JVal& events, int frame) {
    if (!events.isArray()) return;
    for (const JVal& ev : events.a) {
        int f = ev.find("frame") ? ev.find("frame")->asInt() : 0;
        if (f != frame) continue;

        if (const JVal* k = ev.find("key")) {
            bool down = ev.find("down") ? ev.find("down")->asBool(true) : true;
            input.setKey(k->asString(), down);
        }
        if (const JVal* a = ev.find("action")) {
            bool down = ev.find("down") ? ev.find("down")->asBool(true) : true;
            applyKeyOrAction(*this, a->asString(), down);
        }
        if (const JVal* p = ev.find("press")) {
            applyKeyOrAction(*this, p->asString(), true);
            // Auto-release a few frames later via a one-shot queued event.
            pendingReleases.push_back({frame + 3, p->asString()});
        }
    }
}

void Engine::runTestBot(const std::string& kind, int frame, float) {
    if (kind != "survival") return;
    Entity player = scene.registry.findByName("Player");
    if (!player.valid()) return;
    auto* pt = scene.registry.get<Transform>(player);
    if (!pt) return;
    Vec3 pp = pt->position;

    // Release movement keys each frame; the bot owns them while active.
    for (const char* k : {"W", "A", "S", "D"}) input.setKey(k, false);

    // Find nearest enemy and nearest gem.
    Entity nearestEnemy = INVALID_ENTITY, nearestGem = INVALID_ENTITY;
    float bestEnemy = 1e9f, bestGem = 1e9f;
    for (Entity e : scene.registry.allEntities()) {
        if (e == player) continue;
        Vec3 ep = scene.worldPosition(e);
        float d = Vec3::distance(ep, pp);
        bool isEnemy = scene.registry.has<HealthComp>(e) &&
                       scene.registry.has<CharacterControllerComp>(e) &&
                       scene.registry.getName(e).rfind("Enemy", 0) == 0;
        if (isEnemy && d < bestEnemy) { bestEnemy = d; nearestEnemy = e; }
        if (auto* pk = scene.registry.get<PickupComp>(e))
            if (!pk->collected && d < bestGem) { bestGem = d; nearestGem = e; }
    }

    Vec3 target{0, 0, 0};
    bool haveTarget = false;
    bool attack = false;

    // Heal at the campfire when hurt (hysteresis: leave only when recovered).
    float myHp = 100;
    if (auto* h = scene.registry.get<HealthComp>(player)) myHp = h->current;
    if (myHp < 50 && myHp > 0) botHealing = true;
    if (myHp > 88) botHealing = false;
    bool healing = botHealing && myHp > 0;
    bool resting = false;
    input.setKey("E", healing);
    if (healing) {
        target = {2.5f, 0, -1.5f};
        haveTarget = true;
        if (Vec3::distance(pp, target) < 1.6f) {
            // Stay and rest (player.lua heals near the fire while E is held),
            // but keep fighting anything that closes in.
            resting = true;
            haveTarget = false;
        }
    } else if (nearestEnemy.valid() && bestEnemy < 2.6f) {
        attack = true;
        target = scene.worldPosition(nearestEnemy);
        haveTarget = true;
    } else if (nearestGem.valid() && bestGem < 9.0f) {
        target = scene.worldPosition(nearestGem);
        haveTarget = true;
    } else if (nearestEnemy.valid()) {
        target = scene.worldPosition(nearestEnemy);
        haveTarget = true;
    } else if (nearestGem.valid()) {
        target = scene.worldPosition(nearestGem);
        haveTarget = true;
    }

    if (haveTarget) {
        Vec3 d = target - pp;
        d.y = 0;
        // Camera looks down -Z, so W (away) is -Z and S is +Z.
        if (d.z < -0.35f) input.setKey("W", true);
        if (d.z > 0.35f) input.setKey("S", true);
        if (d.x > 0.35f) input.setKey("D", true);
        if (d.x < -0.35f) input.setKey("A", true);
    }

    // Attack pulse.
    if (resting && nearestEnemy.valid() && bestEnemy < 2.6f) attack = true;
    if (botAttackHold > 0) {
        --botAttackHold;
        if (botAttackHold == 0) input.setKey("J", false);
    }
    if (botAttackCd > 0) --botAttackCd;
    if (attack && botAttackCd <= 0) {
        input.setKey("J", true);
        botAttackHold = 3;
        botAttackCd = 22;
    }

    // Occasional jump to exercise jumping.
    if (botJumpCd > 0) --botJumpCd;
    if (frame % 140 == 60 && botJumpCd == 0) {
        input.setKey("Space", true);
        pendingReleases.push_back({frame + 4, "Space"});
        botJumpCd = 140;
    }
}

static bool compareNum(float actual, const std::string& op, float expected) {
    if (op == ">" || op == "gt") return actual > expected;
    if (op == "<" || op == "lt") return actual < expected;
    if (op == ">=" || op == "gte") return actual >= expected;
    if (op == "<=" || op == "lte") return actual <= expected;
    if (op == "!=" || op == "ne") return std::abs(actual - expected) > 1e-4f;
    return std::abs(actual - expected) <= 1e-3f; // ==
}

ScenarioResult Engine::runScenario(const JVal& sc, const std::string& reportDir) {
    ScenarioResult result;
    if (!playing) {
        auto pr = play();
        if (!pr) {
            result.errors.push_back(pr.error.message);
            result.success = false;
            return result;
        }
    }

    int maxFrames = sc.find("max_frames") ? sc.find("max_frames")->asInt(600) : 600;
    float fixedDt = sc.find("fixed_dt") ? sc.find("fixed_dt")->asFloat(1 / 60.f) : 1 / 60.f;
    std::string bot = sc.find("bot") ? sc.find("bot")->asString() : "";
    if (const JVal* rd = sc.find("record_frames")) recordFramesDir = rd->asString();
    if (const JVal* re = sc.find("record_every")) recordEvery = std::max(1, re->asInt(1));
    if (!recordFramesDir.empty()) fs::makeDirs(recordFramesDir);

    const JVal* inputs = sc.find("inputs");
    const JVal* shots = sc.find("screenshots");
    const JVal* asserts = sc.find("assertions");

    struct Shot { int frame; std::string path; };
    std::vector<Shot> shotList;
    if (shots)
        for (const JVal& s : shots->a)
            shotList.push_back({s.find("frame") ? s.find("frame")->asInt() : 0,
                                s.find("path") ? s.find("path")->asString() : "shot.png"});

    struct Assert { int frame; JVal def; bool done = false; };
    std::vector<Assert> assertList;
    if (asserts)
        for (const JVal& a : asserts->a)
            assertList.push_back({a.find("frame") ? a.find("frame")->asInt(maxFrames - 1) : maxFrames - 1, a});

    int endAt = -1;
    for (int f = 0; f < maxFrames; ++f) {
        // Queued key releases.
        for (auto it = pendingReleases.begin(); it != pendingReleases.end();) {
            if (it->first <= f) { input.setKey(it->second, false); it = pendingReleases.erase(it); }
            else ++it;
        }

        if (inputs) applyScenarioInput(*inputs, f);
        if (!bot.empty()) runTestBot(bot, f, fixedDt);

        tick(fixedDt);

        if (!recordFramesDir.empty() && f % recordEvery == 0) {
            renderFrame();
            char name[64];
            std::snprintf(name, sizeof(name), "frame_%05d.png", f);
            renderer.frame.savePng(fs::join(recordFramesDir, name));
        }

        for (const Shot& s : shotList) {
            if (s.frame == f) {
                renderFrame();
                std::string out = s.path;
                if (!reportDir.empty() && s.path[0] != '/') out = fs::join(reportDir, s.path);
                fs::makeDirs(fs::dirName(out));
                renderer.frame.savePng(out);
                JVal rec = JVal::object();
                rec.set("frame", f);
                rec.set("path", out);
                result.screenshots.push(std::move(rec));
            }
        }

        for (Assert& a : assertList) {
            if (!a.done && f >= a.frame) {
                a.done = true;
                JVal ar = JVal::object();
                ar.set("type", a.def.find("type") ? a.def.find("type")->asString() : "?");
                ar.set("frame", f);
                bool ok = false;
                std::string actual;

                std::string type = a.def.find("type")->asString();
                if (type == "entity_exists") {
                    std::string target = a.def.find("target")->asString();
                    Entity en = scene.resolveEntity(target);
                    ok = en.valid();
                    actual = ok ? entityHandle(en) : "missing";
                } else if (type == "entity_count_min") {
                    int want = a.def.find("value")->asInt();
                    int got = (int)scene.registry.entityCount();
                    ok = got >= want;
                    actual = std::to_string(got);
                } else if (type == "game_state") {
                    std::string want = a.def.find("value")->asString();
                    ok = gameState == want;
                    actual = gameState;
                } else if (type == "component") {
                    Entity en = scene.resolveEntity(a.def.find("entity")->asString());
                    std::string comp = a.def.find("component")->asString();
                    std::string prop = a.def.find("property")->asString();
                    const CompType* ct = ComponentRegistry::instance().get(comp);
                    if (en.valid() && ct && ct->has(scene.registry, en)) {
                        JVal v = ct->getProp(scene.registry, en, prop);
                        float num = v.asFloat(0);
                        actual = v.dumpCompact();
                        std::string op = a.def.find("op") ? a.def.find("op")->asString("==") : ">";
                        float want = a.def.find("value")->asFloat();
                        ok = compareNum(num, op, want);
                    } else actual = "component/entity missing";
                } else if (type == "health_above") {
                    Entity en = scene.resolveEntity(a.def.find("entity")->asString());
                    auto* h = scene.registry.get<HealthComp>(en);
                    float want = a.def.find("value")->asFloat(0);
                    ok = h && h->current > want;
                    actual = h ? std::to_string(h->current) : "no health";
                } else if (type == "enemies_defeated_min") {
                    int want = a.def.find("value")->asInt();
                    int dead = 0;
                    for (Entity e : scene.registry.allEntities())
                        if (scene.registry.getName(e).rfind("Enemy", 0) == 0) {
                            auto* h = scene.registry.get<HealthComp>(e);
                            if (h && h->current <= 0) ++dead;
                        }
                    ok = dead >= want;
                    actual = std::to_string(dead);
                } else {
                    actual = "unknown assertion type";
                }

                ar.set("ok", ok);
                ar.set("actual", actual);
                if (const JVal* exp = a.def.find("value")) ar.set("expected", *exp);
                result.assertions.push(std::move(ar));
            }
        }

        if (restartRequested) {
            restartRequested = false;
            stop();
            play();
        }

        // Keep simulating to maxFrames so late assertions still evaluate;
        // scripts/player.lua idles after win/loss and shows the end panel.
        (void)endAt;
    }

    result.framesRun = frameCount;
    result.telemetry = telemetry.toJson();

    int passed = 0, failed = 0;
    for (const JVal& a : result.assertions.a)
        if (a.find("ok")->asBool()) ++passed; else ++failed;
    result.success = failed == 0;

    // Export the run's audio mix.
    if (!audio.recorded.empty() && !reportDir.empty())
        AudioEngine::saveWav(fs::join(reportDir, "gameplay-audio.wav"), audio.recorded,
                             audio.sampleRate);

    if (!reportDir.empty()) {
        JVal report = JVal::object();
        report.set("success", result.success);
        report.set("frames_run", result.framesRun);
        report.set("passed", passed);
        report.set("failed", failed);
        report.set("assertions", result.assertions);
        report.set("screenshots", result.screenshots);
        report.set("telemetry", result.telemetry);
        fs::writeText(fs::join(reportDir, "scenario-report.json"), report.dump(2));
    }

    recordFramesDir.clear();
    return result;
}

} // namespace xem
