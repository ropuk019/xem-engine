#pragma once
#include "render/Image.h"

namespace xem {

struct Mesh {
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec2> uvs;
    std::vector<u32> indices;
    AABB bounds;

    void computeBounds();
    void computeNormals();
    bool empty() const { return positions.empty() || indices.empty(); }
    int triangleCount() const { return (int)indices.size() / 3; }
};

struct Texture {
    int w = 1, h = 1;
    std::vector<u8> rgba;
    bool repeat = true;

    static Texture fromImage(const Image& img);
    Vec4 sample(float u, float v) const;
};

struct Material {
    std::string name = "default";
    Vec4 albedo{0.82f, 0.83f, 0.88f, 1};
    std::string map;                 // texture asset name (empty = vertex color only)
    Vec3 emissive{0, 0, 0};
    float roughness = 0.85f;
    bool unlit = false;
};

// Loads/caches GPU-less software assets from the project's assets/ directory.
// Names resolve to primitives, .xemmesh JSON meshes, .gltf/.glb, or images.
class RenderCache {
public:
    std::string assetRoot;
    std::unordered_map<std::string, Ref<Mesh>> meshes;
    std::unordered_map<std::string, Ref<Texture>> textures;
    std::unordered_map<std::string, Ref<Material>> materials;
    std::vector<std::string> loadErrors;

    void setAssetRoot(const std::string& absAssetsDir);
    void clear();

    Ref<Mesh> mesh(const std::string& name);
    Ref<Texture> texture(const std::string& name);
    Ref<Material> material(const std::string& name);

    // Built-in procedural textures (white, checker, grid, noise, ...).
    Ref<Texture> proceduralTexture(const std::string& kind);

private:
    Ref<Mesh> buildPrimitive(const std::string& name);
    Ref<Mesh> loadMeshAsset(const std::string& name);
    Ref<Texture> loadTextureAsset(const std::string& name);
    Ref<Material> loadMaterialAsset(const std::string& name);
};

// Mesh file loaders (also used by tests/asset pipeline).
Result<Mesh> loadXemMesh(const std::string& path);
Result<Mesh> loadGltfMesh(const std::string& path);

} // namespace xem
