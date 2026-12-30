#include "worldgen/WorldGen.h"
#include "render/RenderAssets.h"
#include "core/Fs.h"
#include "core/Log.h"

namespace xem {

Mesh WorldGenerator::buildTerrainMesh(int resolution, float size, float maxHeight, u64 seed) {
    Mesh m;
    ValueNoise noise(seed);
    for (int z = 0; z < resolution; ++z) {
        for (int x = 0; x < resolution; ++x) {
            float fx = (float)x / (resolution - 1);
            float fz = (float)z / (resolution - 1);
            float wx = (fx - .5f) * size;
            float wz = (fz - .5f) * size;
            float n = noise.fbm(wx * 0.08f + 10, wz * 0.08f - 4, 4);
            // Flatten the central spawn area.
            float centerDist = std::sqrt(wx * wx + wz * wz) / (size * .5f);
            float flatten = smoothstep(0.05f, 0.35f, centerDist);
            float y = (n - 0.35f) * maxHeight * flatten;
            m.positions.push_back({wx, y, wz});
            m.uvs.push_back({fx * 8, fz * 8});
        }
    }
    for (int z = 0; z + 1 < resolution; ++z)
        for (int x = 0; x + 1 < resolution; ++x) {
            u32 a = z * resolution + x, b = a + 1, c = a + resolution, d = c + 1;
            m.indices.push_back(a); m.indices.push_back(c); m.indices.push_back(b);
            m.indices.push_back(b); m.indices.push_back(c); m.indices.push_back(d);
        }
    m.computeNormals();
    m.computeBounds();
    return m;
}

static Entity root(Scene& s, const std::string& name, const Vec3& pos) {
    Entity e = s.createEntity(WorldGenerator::PREFIX + name);
    if (auto* t = s.registry.get<Transform>(e)) t->position = pos;
    return e;
}

static Entity child(Scene& s, Entity parent, const std::string& name, const Vec3& localPos) {
    Entity e = s.createEntity(name);
    s.setParent(e, parent);
    if (auto* t = s.registry.get<Transform>(e)) t->position = localPos;
    return e;
}

static void mesh(Scene& s, Entity e, const std::string& meshName, const std::string& mat,
                 const Vec3& scale) {
    auto& mr = s.registry.add<MeshRenderer>(e);
    mr.mesh = meshName;
    mr.material = mat;
    if (auto* t = s.registry.get<Transform>(e)) t->scale = scale;
}

static void boxCollider(Scene& s, Entity e, const Vec3& half, const Vec3& center = {0,0,0}) {
    auto& c = s.registry.add<Collider>(e);
    c.shape = 0;
    c.halfExtents = half;
    c.center = center;
}

static void sphereCollider(Scene& s, Entity e, float radius) {
    auto& c = s.registry.add<Collider>(e);
    c.shape = 1;
    c.radius = radius;
}

static void addPickup(Scene& s, Entity e, const std::string& item, int count) {
    auto& p = s.registry.add<PickupComp>(e);
    p.itemId = item;
    p.count = count;
}

static void addPointLight(Scene& s, Entity e, const Vec3& color, float intensity, float range) {
    auto& l = s.registry.add<LightComp>(e);
    l.type = 1;
    l.color = color;
    l.intensity = intensity;
    l.range = range;
}

static void addFireParticles(Scene& s, Entity e) {
    auto& pe = s.registry.add<ParticleEmitterComp>(e);
    pe.rate = 22;
    pe.lifetime = .8f;
    pe.velocity = {0, 2.4f, 0};
    pe.velocityRandom = {.5f, .5f, .5f};
    pe.colorStart = {1, .8f, .25f, .95f};
    pe.colorEnd = {.8f, .15f, .02f, 0};
    pe.sizeStart = .28f;
    pe.sizeEnd = .05f;
    pe.maxParticles = 50;
}

static void clearGenerated(Scene& s) {
    std::vector<Entity> dead;
    for (Entity e : s.registry.allEntities()) {
        // Only destroy roots carrying the prefix; recursive destroy handles children.
        auto* h = s.registry.get<HierarchyComp>(e);
        bool isRoot = !h || !h->parent.valid();
        std::string n = s.registry.getName(e);
        if (isRoot && n.rfind(WorldGenerator::PREFIX, 0) == 0) dead.push_back(e);
    }
    for (Entity e : dead) s.destroyEntity(e, true);
}

static void buildField(Scene& s, const GenConfig& cfg, GenResult& out) {
    Rng rng(cfg.seed);
    float A = cfg.area;

    // Ground.
    Entity ground = root(s, "Ground", {0, -.5f, 0});
    mesh(s, ground, "cube", "ground", {A, 1, A});
    boxCollider(s, ground, {.5f, .5f, .5f});

    // Perimeter walls.
    struct W { Vec3 pos; Vec3 scale; };
    W walls[4] = {
        {{0, 1.5f, -A / 2}, {A + 1, 3, 1}},
        {{0, 1.5f, A / 2}, {A + 1, 3, 1}},
        {{-A / 2, 1.5f, 0}, {1, 3, A + 1}},
        {{A / 2, 1.5f, 0}, {1, 3, A + 1}},
    };
    for (int i = 0; i < 4; ++i) {
        Entity w = root(s, "Wall_" + std::to_string(i), walls[i].pos);
        mesh(s, w, "cube", "stone", walls[i].scale);
        boxCollider(s, w, {.5f, .5f, .5f});
    }

    // Campfire near center.
    Entity fire = root(s, "Campfire", {2.5f, 0, -1.5f});
    Entity log1 = child(s, fire, "LogA", {0, .15f, 0});
    mesh(s, log1, "cylinder", "wood", {.35f, .3f, .35f});
    Entity log2 = child(s, fire, "LogB", {0, .15f, 0});
    if (auto* t = s.registry.get<Transform>(log2)) t->rotation.y = PI / 2;
    mesh(s, log2, "cylinder", "wood", {.35f, .3f, .35f});
    addPointLight(s, fire, {1, .55f, .2f}, 2.2f, 14);
    addFireParticles(s, fire);

    // Trees.
    for (int i = 0; i < cfg.density; ++i) {
        float x = rng.range(-A * .42f, A * .42f);
        float z = rng.range(-A * .42f, A * .42f);
        if (std::sqrt(x * x + z * z) < 5.5f) { --i; continue; }
        float h = rng.range(2.6f, 4.2f);
        Entity tree = root(s, "Tree_" + std::to_string(i), {x, 0, z});
        boxCollider(s, tree, {.35f, h * .5f, .35f}, {0, h * .5f, 0});
        Entity trunk = child(s, tree, "Tree_" + std::to_string(i) + "_Trunk", {0, h * .35f, 0});
        mesh(s, trunk, "cylinder", "wood", {.5f, h * .7f, .5f});
        Entity leaves = child(s, tree, "Tree_" + std::to_string(i) + "_Leaves", {0, h * .85f, 0});
        mesh(s, leaves, "cone", "green", {2.2f, 2.4f, 2.2f});
        Entity leaves2 = child(s, tree, "Tree_" + std::to_string(i) + "_Leaves2", {0, h * 1.05f, 0});
        mesh(s, leaves2, "cone", "green", {1.6f, 1.8f, 1.6f});
    }

    // Rocks.
    for (int i = 0; i < cfg.density / 2; ++i) {
        float x = rng.range(-A * .44f, A * .44f);
        float z = rng.range(-A * .44f, A * .44f);
        if (std::sqrt(x * x + z * z) < 4.5f) { --i; continue; }
        float sc = rng.range(.7f, 1.6f);
        Entity rock = root(s, "Rock_" + std::to_string(i), {x, sc * .35f, z});
        mesh(s, rock, "sphere", "stone", {sc * 1.3f, sc * .8f, sc * 1.1f});
        sphereCollider(s, rock, .5f);
        if (auto* c = s.registry.get<Collider>(rock)) c->center = {0, 0, 0};
    }

    // Crates (dynamic physics props).
    for (int i = 0; i < 4; ++i) {
        float x = -3.5f + i * 1.1f;
        float z = 3.0f + (i % 2) * 1.1f;
        Entity crate = root(s, "Crate_" + std::to_string(i), {x, .5f + (i > 1 ? 1.05f : 0), z});
        mesh(s, crate, "cube", "crate", {1, 1, 1});
        boxCollider(s, crate, {.5f, .5f, .5f});
        auto& rb = s.registry.add<RigidBody>(crate);
        rb.mass = 2.0f;
        rb.friction = .8f;
        rb.restitution = .05f;
    }

    // Gems / pickups.
    for (int i = 0; i < 10; ++i) {
        float x = rng.range(-A * .4f, A * .4f);
        float z = rng.range(-A * .4f, A * .4f);
        if (std::sqrt(x * x + z * z) < 3.0f) { --i; continue; }
        Entity gem = root(s, "Gem_" + std::to_string(i), {x, 1.0f, z});
        mesh(s, gem, "cube", "gold", {.35f, .35f, .35f});
        if (auto* t = s.registry.get<Transform>(gem)) t->rotation.y = rng.range(0, PI);
        addPickup(s, gem, "gem", 1);
    }

    // Spawn markers.
    Entity ps = root(s, "PlayerSpawn", {0, 0, A * .32f});
    out.spawnPoints.push_back("gen_PlayerSpawn");
    for (int i = 0; i < 4; ++i) {
        float ang = (i / 4.0f) * TWO_PI + .4f;
        float r = A * .36f;
        Entity es = root(s, "EnemySpawn_" + std::to_string(i),
                         {std::cos(ang) * r, 0, std::sin(ang) * r});
        out.spawnPoints.push_back("gen_EnemySpawn_" + std::to_string(i));
    }
}

struct Room { float x, z, w, d; };

static void buildDungeon(Scene& s, const GenConfig& cfg, GenResult& out) {
    Rng rng(cfg.seed + 99);
    float A = cfg.area;
    std::vector<Room> rooms;
    int attempts = 0;
    while ((int)rooms.size() < cfg.rooms && attempts++ < 200) {
        float w = rng.range(6, 10), d = rng.range(6, 10);
        float x = rng.range(-A * .4f + w / 2, A * .4f - w / 2);
        float z = rng.range(-A * .4f + d / 2, A * .4f - d / 2);
        bool overlap = false;
        for (auto& r : rooms)
            if (std::abs(x - r.x) < (w + r.w) / 2 + 1.5f &&
                std::abs(z - r.z) < (d + r.d) / 2 + 1.5f) { overlap = true; break; }
        if (!overlap) rooms.push_back({x, z, w, d});
    }

    for (size_t i = 0; i < rooms.size(); ++i) {
        Room& r = rooms[i];
        Entity floor = root(s, "RoomFloor_" + std::to_string(i), {r.x, -.5f, r.z});
        mesh(s, floor, "cube", "stone", {r.w, 1, r.d});
        boxCollider(s, floor, {.5f, .5f, .5f});

        float wh = 3.0f, t = .5f;
        struct W { Vec3 p; Vec3 sc; };
        W ws[4] = {
            {{r.x, wh / 2, r.z - r.d / 2}, {r.w + t, wh, t}},
            {{r.x, wh / 2, r.z + r.d / 2}, {r.w + t, wh, t}},
            {{r.x - r.w / 2, wh / 2, r.z}, {t, wh, r.d + t}},
            {{r.x + r.w / 2, wh / 2, r.z}, {t, wh, r.d + t}},
        };
        for (int k = 0; k < 4; ++k) {
            Entity wall = root(s, "RoomWall_" + std::to_string(i) + "_" + std::to_string(k), ws[k].p);
            mesh(s, wall, "cube", "stone", ws[k].sc);
            boxCollider(s, wall, {.5f, .5f, .5f});
        }

        // Loot in each room.
        Entity gem = root(s, "Gem_" + std::to_string(i), {r.x, 1, r.z});
        mesh(s, gem, "cube", "gold", {.4f, .4f, .4f});
        addPickup(s, gem, "gem", 1);

        if (i == 0) {
            Entity ps = root(s, "PlayerSpawn", {r.x, 0, r.z + r.d * .3f});
            out.spawnPoints.push_back("gen_PlayerSpawn");
        } else {
            Entity es = root(s, "EnemySpawn_" + std::to_string(i - 1), {r.x, 0, r.z});
            out.spawnPoints.push_back("gen_EnemySpawn_" + std::to_string(i - 1));
        }

        // Corridor to previous room.
        if (i > 0) {
            Room& p = rooms[i - 1];
            float mx = (r.x + p.x) / 2, mz = (r.z + p.z) / 2;
            float len = std::sqrt((r.x - p.x) * (r.x - p.x) + (r.z - p.z) * (r.z - p.z));
            float ang = std::atan2(r.x - p.x, r.z - p.z);
            Entity cor = root(s, "Corridor_" + std::to_string(i), {mx, -.5f, mz});
            if (auto* t = s.registry.get<Transform>(cor)) t->rotation.y = ang;
            mesh(s, cor, "cube", "stone", {2.5f, 1, len + 2});
            boxCollider(s, cor, {.5f, .5f, .5f});
        }
    }
}

static void buildTerrain(Scene& s, const GenConfig& cfg, const std::string& assetsDir,
                         GenResult& out) {
    Mesh terrain = WorldGenerator::buildTerrainMesh(33, cfg.area, 5.0f, cfg.seed);
    std::string fileName = "terrain_" + std::to_string(cfg.seed) + ".xemmesh";
    std::string absPath = fs::join3(assetsDir, "meshes", fileName);

    JVal mj = JVal::object();
    mj.set("format", "xem-mesh");
    mj.set("version", 1);
    JVal pos = JVal::array(), nrm = JVal::array(), uv = JVal::array(), idx = JVal::array();
    for (auto& p : terrain.positions) { pos.push(p.x); pos.push(p.y); pos.push(p.z); }
    for (auto& n : terrain.normals) { nrm.push(n.x); nrm.push(n.y); nrm.push(n.z); }
    for (auto& u : terrain.uvs) { uv.push(u.x); uv.push(u.y); }
    for (u32 i : terrain.indices) idx.push((int)i);
    mj.set("positions", std::move(pos));
    mj.set("normals", std::move(nrm));
    mj.set("uvs", std::move(uv));
    mj.set("indices", std::move(idx));
    fs::writeText(absPath, mj.dump(1));
    out.terrainMeshAsset = "meshes/" + fileName;

    Entity t = root(s, "Terrain", {0, 0, 0});
    mesh(s, t, out.terrainMeshAsset, "ground", {1, 1, 1});
    auto& tc = s.registry.add<TerrainComp>(t);
    tc.resolution = 33;
    tc.size = cfg.area;
    tc.maxHeight = 5;
    tc.seed = (int)cfg.seed;
    tc.heights.reserve(terrain.positions.size());
    for (auto& p : terrain.positions) tc.heights.push_back(p.y);

    // Scatter trees/rocks on the terrain.
    for (int i = 0; i < cfg.density; ++i) {
        float x = Rng(cfg.seed + i).range(-cfg.area * .45f, cfg.area * .45f);
        float z = Rng(cfg.seed + i * 7 + 3).range(-cfg.area * .45f, cfg.area * .45f);
        float y = tc.heightAt(x, z);
        if (std::sqrt(x * x + z * z) < 5) continue;
        Entity tree = root(s, "Tree_" + std::to_string(i), {x, y, z});
        boxCollider(s, tree, {.35f, 1.5f, .35f}, {0, 1.5f, 0});
        Entity trunk = child(s, tree, "Tree_" + std::to_string(i) + "_Trunk", {0, 1.2f, 0});
        mesh(s, trunk, "cylinder", "wood", {.5f, 2.4f, .5f});
        Entity leaves = child(s, tree, "Tree_" + std::to_string(i) + "_Leaves", {0, 3.0f, 0});
        mesh(s, leaves, "cone", "green", {2.2f, 2.4f, 2.2f});
    }

    Entity ps = root(s, "PlayerSpawn", {0, tc.heightAt(0, cfg.area * .3f), cfg.area * .3f});
    out.spawnPoints.push_back("gen_PlayerSpawn");
    for (int i = 0; i < 4; ++i) {
        float ang = (i / 4.0f) * TWO_PI + .4f;
        float r = cfg.area * .35f;
        float x = std::cos(ang) * r, z = std::sin(ang) * r;
        Entity es = root(s, "EnemySpawn_" + std::to_string(i), {x, tc.heightAt(x, z), z});
        out.spawnPoints.push_back("gen_EnemySpawn_" + std::to_string(i));
    }
}

GenResult WorldGenerator::generate(Scene& scene, const GenConfig& config,
                                   const std::string& assetsDir) {
    GenResult result;
    if (config.clearExisting) clearGenerated(scene);

    if (config.mode == "dungeon") buildDungeon(scene, config, result);
    else if (config.mode == "terrain") buildTerrain(scene, config, assetsDir, result);
    else buildField(scene, config, result);

    scene.updateTransforms();
    result.entities = (int)scene.registry.entityCount();
    for (Entity e : scene.registry.allEntities()) {
        auto* h = scene.registry.get<HierarchyComp>(e);
        if (!h || !h->parent.valid()) ++result.roots;
    }
    XEM_LOG("worldgen", "Generated " + config.mode + " seed=" + std::to_string(config.seed) +
                            " entities=" + std::to_string(result.entities));
    return result;
}

} // namespace xem
