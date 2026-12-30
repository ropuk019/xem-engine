#include "Test.h"
#include "runtime/Engine.h"
#include "agent/Tools.h"
#include "core/Fs.h"
#include "diagnostics/Diagnostics.h"

using namespace xem;

static std::string testRoot() {
    return fs::join(fs::cwd(), ".xem-integration-test-project");
}

TEST_CASE(project_agent_scene_and_play_lifecycle) {
    fs::remove(testRoot());
    Engine e;
    auto& reg = ToolRegistry::instance();
    reg.registerDefaults();

    JVal create = reg.call(e, "project.create", jObj({{"name", JVal("IntegrationGame")}, {"path", JVal(testRoot())}}));
    CHECK(create.find("success")->asBool());

    JVal list = reg.call(e, "entity.list", JVal::object());
    CHECK(list.find("success")->asBool());
    CHECK(list.find("count")->asInt() >= 4);

    JVal made = reg.call(e, "entity.create", JVal::parseOr(R"({"name":"AgentCube","components":{"MeshRenderer":{"mesh":"cube","material":"red"},"Health":{"current":40,"max":40}}})"));
    CHECK(made.find("success")->asBool());
    std::string id = made.find("entity_id")->asString();

    JVal upd = reg.call(e, "component.update", JVal::parseOr((std::string("{\"entity_id\":\"")+id+"\",\"component\":\"Transform\",\"property\":\"position\",\"value\":[3,4,5]}").c_str()));
    CHECK(upd.find("success")->asBool());

    JVal missing = reg.call(e, "component.update", JVal::parseOr((std::string("{\"entity_id\":\"")+id+"\",\"component\":\"NoSuchType\",\"property\":\"x\",\"value\":1}").c_str()));
    CHECK(!missing.find("success")->asBool());
    CHECK(missing.find("error_code")->asString()=="INVALID_COMPONENT");

    JVal save = reg.call(e, "scene.save", JVal::object());
    CHECK(save.find("success")->asBool());

    Engine reopened;
    auto op = reopened.openProject(testRoot());
    CHECK(op.success);
    Entity found = reopened.scene.registry.findByName("AgentCube");
    CHECK(found.valid());
    if (found.valid()) {
        auto* t = reopened.scene.registry.get<Transform>(found);
        CHECK(t && t->position.x==3 && t->position.y==4 && t->position.z==5);
    }

    JVal run = reg.call(reopened, "game.run", JVal::parseOr(R"({"scenario":{"name":"integration","max_frames":30,"fixed_dt":0.0166667,"assertions":[{"type":"entity_exists","target":"AgentCube"},{"type":"component","entity":"AgentCube","component":"Health","property":"current","op":">=","value":40}]}})"));
    CHECK(run.find("success")->asBool());
    CHECK(reg.call(reopened, "diagnostics.inspect", JVal::object()).find("success")->asBool());
    fs::remove(testRoot());
}

TEST_CASE(playtest_scenario_records_frame) {
    fs::remove(testRoot());
    Engine e;
    CHECK(e.createProject(testRoot(), "ScenarioGame", "empty").success);
    CHECK(e.openProject(testRoot()).success);
    JVal scenario = JVal::parseOr(R"({"name":"frames","max_frames":45,"fixed_dt":0.0166667,"record_frames":".xem-test-frames","record_every":15,"assertions":[{"type":"entity_exists","target":"SpinCube"}]})");
    // record_frames is relative to cwd in runScenario; use absolute to avoid surprises.
    scenario.set("record_frames", JVal(fs::join(fs::cwd(), ".xem-test-frames")));
    ScenarioResult r = e.runScenario(scenario, fs::join(fs::cwd(), ".xem-test-report"));
    e.stop();
    CHECK(r.success);
    CHECK(r.framesRun==45);
    CHECK(fs::isFile(fs::join(fs::cwd(), ".xem-test-report/scenario-report.json")));
    CHECK(fs::isFile(fs::join(fs::cwd(), ".xem-test-frames/frame_00030.png")));
    fs::remove(fs::join(fs::cwd(), ".xem-test-frames"));
    fs::remove(fs::join(fs::cwd(), ".xem-test-report"));
    fs::remove(testRoot());
}

TEST_CASE(lua_scripts_actually_run) {
    fs::remove(testRoot());
    Engine e;
    CHECK(e.createProject(testRoot(), "ScriptGame", "empty").success);
    CHECK(e.openProject(testRoot()).success);
    CHECK(e.play().success);
    for (int i = 0; i < 90; ++i) e.tick(1 / 60.f);
    Entity cube = e.scene.registry.findByName("SpinCube");
    CHECK(cube.valid());
    float rotY = 0;
    if (cube.valid()) {
        auto* t = e.scene.registry.get<Transform>(cube);
        CHECK(t != nullptr);
        if (t) rotY = t->rotation.y;
    }
    e.stop();
    CHECK(std::abs(rotY) > 0.5f); // starter script spins the cube at 1.2 rad/s
    fs::remove(testRoot());
}

TEST_CASE(validator_detects_broken_script_and_missing_asset) {
    fs::remove(testRoot());
    Engine e;
    CHECK(e.createProject(testRoot(), "BrokenGame", "empty").success);
    CHECK(e.openProject(testRoot()).success);
    fs::writeText(fs::join(testRoot(), "scripts/bad.lua"), "this is = not lua\n");
    // Break the scene's SpinCube script reference deterministically.
    Entity cube = e.scene.registry.findByName("SpinCube");
    CHECK(cube.valid());
    if (cube.valid()) {
        auto& sc = e.scene.registry.add<ScriptComp>(cube);
        sc.path = "scripts/bad.lua";
    }
    Entity bad = e.scene.createEntity("BrokenMesh");
    auto& mr = e.scene.registry.add<MeshRenderer>(bad);
    mr.mesh = "definitely_missing_mesh";
    CHECK(e.saveScene().success);
    e.runValidation();
    CHECK(e.diagnostics.errorCount() >= 2);
    bool foundScript=false, foundAsset=false;
    for (auto& d : e.diagnostics.items) {
        if (d.id=="XEM-SCRIPT-002") foundScript=true;
        if (d.id=="XEM-ASSET-001") foundAsset=true;
    }
    CHECK(foundScript);
    CHECK(foundAsset);
    fs::remove(testRoot());
}
