#pragma once
#include "core/Json.h"
#include "scene/Scene.h"
#include "scene/Manifest.h"
#include "render/Renderer.h"
#include "physics/Physics.h"
#include "nav/Nav.h"
#include "audio/Audio.h"
#include "anim/Anim.h"
#include "input/Input.h"
#include "ui/UIRenderer.h"
#include "ai/BehaviorTree.h"
#include "scripting/LuaEngine.h"
#include "diagnostics/Diagnostics.h"
#include "worldgen/WorldGen.h"

namespace xem {

struct Telemetry {
    int frame = 0;
    float time = 0;
    float fps = 0;
    float frameMsAvg = 0;
    float frameMsMax = 0;
    int drawCalls = 0;
    int triangles = 0;
    int entities = 0;
    int particles = 0;
    int physicsBodies = 0;
    int contacts = 0;
    size_t luaMemoryKb = 0;
    int audioVoices = 0;
    std::string state = "edit"; // edit | playing | won | lost

    JVal toJson() const;
};

struct ScenarioResult {
    bool success = false;
    int framesRun = 0;
    JVal assertions = JVal::array();
    JVal screenshots = JVal::array();
    JVal telemetry = JVal::object();
    std::vector<std::string> errors;
};

// The Engine owns every subsystem and is the single surface used by the CLI,
// the agent tool layer and the HTTP editor server.
class Engine {
public:
    Engine();
    ~Engine();

    // ---- project lifecycle ------------------------------------------------
    Result<void> createProject(const std::string& root, const std::string& name,
                               const std::string& templ = "empty");
    Result<void> openProject(const std::string& root);
    Result<void> saveProject();
    std::string projectRoot() const { return manifest.root; }

    // ---- scenes ------------------------------------------------------------
    Result<void> newScene(const std::string& name);
    Result<void> loadSceneFile(const std::string& relPath);
    Result<void> saveScene();
    std::string activeSceneRelPath() const { return activeScenePath; }

    // ---- play mode ---------------------------------------------------------
    Result<void> play();
    void stop();
    bool isPlaying() const { return playing; }
    void setGameResult(const std::string& state) { gameState = state; } // won/lost/playing

    // ---- per-frame simulation + rendering ---------------------------------
    void tick(float dt);
    Image& renderFrame();
    Result<std::string> capture(const std::string& path);

    // Advances using wall-clock elapsed time (used by the HTTP editor poll).
    void advanceRealtime();

    // ---- testing / scenarios ----------------------------------------------
    ScenarioResult runScenario(const JVal& scenario, const std::string& reportDir = "");

    // ---- build/export ------------------------------------------------------
    Result<JVal> exportBuild(const std::string& target, const std::string& outDir);

    // ---- diagnostics -------------------------------------------------------
    void runValidation();

    // ---- script bridge helpers --------------------------------------------
    void scriptLog(const std::string& msg);
    void fireUiClick(Entity e);

    // Public subsystems (tools and bindings reach in directly).
    ProjectManifest manifest;
    Scene scene;
    Renderer renderer;
    PhysicsWorld physics;
    Physics2D physics2d;
    GridNav nav;
    AudioEngine audio;
    InputState input;
    UIRenderer ui;
    AnimSystem animSystem;
    DiagnosticCollector diagnostics;
    std::unique_ptr<LuaEngine> lua;
    std::vector<AnimClip> clips;

    bool playing = false;
    std::string gameState = "edit";
    bool restartRequested = false;
    float currentDt = 1.0f / 60.0f;
    int frameCount = 0;
    float elapsed = 0;
    float timeScale = 1.0f;
    Telemetry telemetry;
    std::vector<float> frameMsHistory;
    u64 lastWallMicros = 0;

    // Per-script instance registry references (Lua registry refs).
    std::unordered_map<u32, int> scriptRefs;

    // Snapshot used to restore the edit scene when play stops.
    std::string editSnapshot;
    std::string activeScenePath = "scenes/main.json";

    // Recording state for the current run.
    std::string recordFramesDir;
    int recordEvery = 1;

    // Test-bot timers.
    int botAttackCd = 0;
    int botAttackHold = 0;
    int botJumpCd = 0;
    bool botHealing = false;
    std::vector<std::pair<int, std::string>> pendingReleases;

    void registerBindings();
    void startScripts();
    void updateScripts(float dt);
    void dispatchCollision(Entity scriptEntity, Entity other, bool trigger);
    void updateParticles(float dt);
    void updateNavAgents(float dt);
    void updateTelemetry(float dt);
    void applyScenarioInput(const JVal& events, int frame);
    void runTestBot(const std::string& botKind, int frame, float dt);
};

} // namespace xem
