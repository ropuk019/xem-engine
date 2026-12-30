#pragma once
#include "scene/Scene.h"
#include "render/RenderAssets.h"

namespace xem {

struct GenConfig {
    u64 seed = 1337;
    std::string mode = "field"; // field | dungeon | terrain
    float area = 44.0f;
    int density = 16;           // scatter count for field
    int rooms = 7;              // dungeon rooms
    bool clearExisting = true;
};

struct GenResult {
    int entities = 0;
    int roots = 0;
    std::string terrainMeshAsset;
    std::vector<std::string> spawnPoints;

    JVal toJson() const {
        JVal o = JVal::object();
        o.set("entities", entities);
        o.set("roots", roots);
        o.set("terrain_mesh", terrainMeshAsset);
        JVal sp = JVal::array();
        for (auto& s : spawnPoints) sp.push(s);
        o.set("spawn_points", std::move(sp));
        return o;
    }
};

// Deterministic procedural generation. The same seed + config always produces
// the same scene. Generated root entities are named with the "gen_" prefix so
// regeneration can clear only generated content.
class WorldGenerator {
public:
    static constexpr const char* PREFIX = "gen_";

    static GenResult generate(Scene& scene, const GenConfig& config,
                              const std::string& assetsDir);

    // Builds a heightmap mesh (also used by the terrain mode + tests).
    static Mesh buildTerrainMesh(int resolution, float size, float maxHeight, u64 seed);
};

} // namespace xem
