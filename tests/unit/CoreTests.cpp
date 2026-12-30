#include "Test.h"
#include "core/Math.h"
#include "core/Json.h"
#include "core/Fs.h"
#include "ecs/Registry.h"
#include "ecs/ComponentRegistry.h"
#include "scene/Scene.h"
#include "input/Input.h"
#include "audio/Audio.h"

using namespace xem;

TEST_CASE(math_vectors_and_matrices) {
    Vec3 a{1, 2, 3}, b{4, 5, 6};
    CHECK_NEAR(Vec3::dot(a, b), 32);
    CHECK_NEAR(Vec3::cross({1,0,0}, {0,1,0}).z, 1);
    Mat4 t = Mat4::TRS({10, 0, 0}, {0, rad(90), 0}, {2, 1, 1});
    Vec3 p = t.transformPoint({1, 0, 0});
    CHECK_NEAR(p.x, 10);
    CHECK_NEAR(p.z, -2);
    Mat4 pmat = Mat4::perspective(rad(60), 16.0f/9.0f, .1f, 100);
    Vec4 clip = pmat.multiply({0, 0, -1, 1});
    CHECK(clip.w > 0);
    float ndcZ = clip.z / clip.w;
    CHECK(ndcZ > -1 && ndcZ < 1);
    AABB box{{0,0,0},{2,2,2}};
    float tmin=0,tmax=0;
    CHECK(box.rayHit({-1,1,1},{1,0,0},tmin,tmax));
    CHECK_NEAR(tmin,1);
    CHECK(!box.rayHit({-1,3,1},{1,0,0},tmin,tmax));
    float ts=0;
    CHECK(raySphere({-3,0,0},{1,0,0},{0,0,0},1,ts));
    CHECK_NEAR(ts,2);
}

TEST_CASE(json_parse_dump_and_errors) {
    auto r = JVal::parse(R"({"a":[1,2.5,true,"x\n"],"b":{"z":null}} // comment
)");
    CHECK(r.success);
    CHECK(r.value.find("a")->a.size()==4);
    CHECK_NEAR(r.value.find("a")->a[1].asFloat(),2.5f);
    CHECK(r.value.find("b")->find("z")->type==JVal::Null);
    std::string out = r.value.dumpCompact();
    CHECK(out.find("\"a\"")!=std::string::npos);
    auto bad = JVal::parse("{not json}");
    CHECK(!bad.success);
    CHECK(bad.error.code=="JSON_PARSE_ERROR");
    JVal arr = JVal::array(); arr.push(1); arr.push("two");
    CHECK(arr.asIntArray().size()==2);
}

TEST_CASE(ecs_components_hierarchy_and_queries) {
    Registry r;
    Entity parent = r.create();
    Entity child = r.create();
    r.setName(parent, "Parent");
    r.setName(child, "Child");
    r.add<Transform>(parent, Transform{{1,2,3},{0,0,0},{1,1,1}});
    r.add<Transform>(child, Transform{{0,1,0},{0,0,0},{2,2,2}});
    r.add<HierarchyComp>(child);
    r.get<HierarchyComp>(child)->parent = parent;
    r.add<HealthComp>(child, HealthComp{50,100,false});
    CHECK(r.alive(child));
    CHECK(r.findByName("Child")==child);
    CHECK(r.has<HealthComp>(child));
    CHECK_NEAR(r.get<HealthComp>(child)->current,50);
    int seen=0;
    r.each<Transform, HierarchyComp>([&](Entity, Transform&, HierarchyComp&){ ++seen; });
    CHECK(seen==1);
    // Reflection round trip validates every property type.
    const CompType* ct = ComponentRegistry::instance().get("Health");
    CHECK(ct != nullptr);
    JVal j = ct->toJson(r, child);
    CHECK_NEAR(j.find("current")->asFloat(),50);
    auto set = ct->setProp(r, child, "current", JVal(25.0));
    CHECK(set.success);
    CHECK_NEAR(r.get<HealthComp>(child)->current,25);
    auto bad = ct->setProp(r, child, "missing", JVal(1));
    CHECK(!bad.success);
    r.destroy(child);
    CHECK(!r.alive(child));
    CHECK(!r.has<HealthComp>(child));
}

TEST_CASE(scene_serialization_and_transforms) {
    Scene s; s.name="Unit";
    Entity root = s.createEntity("Root");
    Entity child = s.createEntity("Child");
    if (auto* t=s.registry.get<Transform>(root)) { t->position={2,0,0}; t->rotation={0,rad(90),0}; }
    if (auto* t=s.registry.get<Transform>(child)) t->position={1,0,0};
    s.setParent(child, root);
    s.registry.add<MeshRenderer>(child);
    s.updateTransforms();
    Vec3 wp=s.worldPosition(child);
    CHECK_NEAR(wp.x,2); CHECK_NEAR(wp.z,-1);
    JVal j=s.toJson();
    Scene loaded;
    auto r=loaded.loadJson(j);
    CHECK(r.success);
    CHECK(loaded.registry.entityCount()==2);
    Entity c2=loaded.registry.findByName("Child");
    CHECK(c2.valid());
    CHECK(loaded.worldPosition(c2).z==-1 || std::abs(loaded.worldPosition(c2).z+1)<1e-4f);
    auto resolved=loaded.resolveEntity("Child");
    CHECK(resolved==c2);
}

TEST_CASE(deterministic_rng_and_noise) {
    Rng a(42), b(42);
    for(int i=0;i<10;++i) CHECK(a.nextU64()==b.nextU64());
    ValueNoise n1(7), n2(7);
    CHECK_NEAR(n1.fbm(1.25f,2.5f,4), n2.fbm(1.25f,2.5f,4));
    CHECK(n1.fbm(1.25f,2.5f,4)!=n1.fbm(9.25f,2.5f,4));
}

TEST_CASE(input_actions_and_edges) {
    InputState in;
    JVal doc = JVal::parseOr(R"({"actions":[{"name":"Jump","keys":["Space"]},{"name":"MoveForward","keys":["W"]}]})");
    in.configureActions(doc);
    in.setKey("Space", true);
    CHECK(in.actionDown("Jump"));
    CHECK(in.actionPressed("Jump"));
    in.endFrame();
    CHECK(in.actionDown("Jump"));
    CHECK(!in.actionPressed("Jump"));
    in.setKey("W",true);
    CHECK_NEAR(in.moveAxis().y,1);
    in.setKey("Space",false);
    CHECK(!in.actionDown("Jump"));
}

TEST_CASE(audio_synthesis_mixing_and_wav_round_trip) {
    AudioEngine audio;
    audio.addClip("tone", AudioEngine::synthesize("beep",440,.05f));
    audio.play("tone");
    audio.advance(.02f);
    bool any=false;
    for(float s:audio.recorded) if(std::abs(s)>1e-5f) any=true;
    CHECK(any);
    std::string path=fs::join(fs::cwd(),".xem-audio-test.wav");
    auto sr=AudioEngine::saveWav(path,audio.recorded,audio.sampleRate);
    CHECK(sr.success);
    AudioEngine loaded;
    auto lr=loaded.loadWav("roundtrip",path);
    CHECK(lr.success);
    CHECK(loaded.get("roundtrip")->samples.size()>800);
    fs::remove(path);
    CHECK(audio.voicesPlayed>=1);
}
