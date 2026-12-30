// JNI entry point for the Android runtime demo. Builds a generated field
// scene with the real engine, simulates 300 ticks with a moving/jumping
// player and a navigating enemy, renders one frame and returns it as PNG.
#include <jni.h>

#include "runtime/Engine.h"
#include "agent/AgentServer.h"
#include "worldgen/WorldGen.h"

using namespace xem;

static Entity addPart(Scene& s, Entity parent, const std::string& name, const Vec3& pos,
                      const Vec3& scale, const std::string& mat) {
    Entity e = s.createEntity(name);
    s.setParent(e, parent);
    if (auto* t = s.registry.get<Transform>(e)) t->position = pos;
    auto& mr = s.registry.add<MeshRenderer>(e);
    mr.mesh = "cube";
    mr.material = mat;
    if (auto* t = s.registry.get<Transform>(e)) t->scale = scale;
    return e;
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_xem_engine_MainActivity_nativeRenderFrame(JNIEnv* env, jobject /*thiz*/) {
    std::vector<u8> png;
    try {
        Engine engine;
        Scene& scene = engine.scene;

        GenConfig cfg;
        cfg.seed = 7;
        cfg.mode = "field";
        cfg.density = 10;
        cfg.area = 44;
        WorldGenerator::generate(scene, cfg, "assets");

        Entity playerSpawn = scene.registry.findByName("gen_PlayerSpawn");
        Vec3 spawn = playerSpawn.valid() ? scene.worldPosition(playerSpawn) : Vec3{0, 0, 0};

        Entity camera = scene.createEntity("MainCamera");
        scene.registry.add<CameraComp>(camera);
        if (auto* t = scene.registry.get<Transform>(camera)) {
            t->position = spawn + Vec3{0, 7, 11};
            t->rotation = {-0.42f, 0, 0};
        }

        Entity sun = scene.createEntity("Sun");
        auto& light = scene.registry.add<LightComp>(sun);
        light.type = 0;
        light.intensity = 1.5f;
        light.castShadow = true;
        if (auto* t = scene.registry.get<Transform>(sun)) t->rotation = {-0.96f, 0, 0};

        Entity player = scene.createEntity("Player");
        if (auto* t = scene.registry.get<Transform>(player)) t->position = spawn;
        auto& cc = scene.registry.add<CharacterControllerComp>(player);
        cc.moveSpeed = 5.6f;
        cc.jumpSpeed = 8.0f;
        Entity pBody = addPart(scene, player, "PlayerBody", {0, 0.98f, 0}, {0.72f, 0.82f, 0.42f}, "player");
        (void)pBody;
        addPart(scene, player, "PlayerHead", {0, 1.66f, 0}, {0.44f, 0.44f, 0.44f}, "skin");

        Entity enemy = scene.createEntity("Enemy1");
        if (auto* t = scene.registry.get<Transform>(enemy)) t->position = spawn + Vec3{6, 0, -6};
        auto& ecc = scene.registry.add<CharacterControllerComp>(enemy);
        ecc.moveSpeed = 3.3f;
        auto& nav = scene.registry.add<NavAgentComp>(enemy);
        nav.speed = 3.3f;
        nav.target = spawn;
        nav.hasTarget = true;
        addPart(scene, enemy, "EnemyBody", {0, 0.98f, 0}, {0.72f, 0.82f, 0.42f}, "enemy");
        addPart(scene, enemy, "EnemyHead", {0, 1.66f, 0}, {0.44f, 0.44f, 0.44f}, "skin");

        engine.play();

        const float dt = 1.0f / 60.0f;
        for (int i = 0; i < 300; ++i) {
            float a = i * 0.021f;
            Vec3 wish{std::sin(a), 0, -std::cos(a)};
            engine.physics.moveCharacter(scene, player, wish, i == 150, dt);
            engine.tick(dt);
        }

        Image& img = engine.renderFrame();
        png = AgentServer::encodePng(img);
        engine.stop();
    } catch (...) {
        return env->NewByteArray(0);
    }

    jbyteArray out = env->NewByteArray((jsize)png.size());
    if (out && !png.empty()) env->SetByteArrayRegion(out, 0, (jsize)png.size(), (const jbyte*)png.data());
    return out;
}
