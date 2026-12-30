#pragma once
#include "ecs/Registry.h"
#include "ecs/ComponentRegistry.h"
#include "core/Json.h"

namespace xem {

// A scene is an ECS registry plus scene-level settings and cached world
// transforms. Scenes serialize to plain JSON and are the unit of save/load.
class Scene {
public:
    std::string name = "Untitled";
    Registry registry;
    JVal settings = JVal::object(); // gravity, ambient, fog, animations, ...

    Scene();

    Entity createEntity(const std::string& name = "Entity");
    // Destroys an entity and (by default) all of its children.
    void destroyEntity(Entity e, bool recursive = true);
    void setParent(Entity child, Entity parent);
    Entity resolveEntity(const std::string& handleOrName) const;

    // Recompute world matrices from local Transforms + Hierarchy.
    void updateTransforms();
    Mat4 worldMatrix(Entity e) const;
    Vec3 worldPosition(Entity e) const;

    // Serialization
    JVal toJson() const;
    Result<void> loadJson(const JVal& root);
    Result<void> saveFile(const std::string& path);
    Result<void> loadFile(const std::string& path);

    // Scene settings helpers (with engine defaults).
    Vec3 gravity() const;
    Vec3 ambientColor() const;
    // Returns the primary camera entity, or invalid.
    Entity primaryCamera() const;

private:
    void computeTransform(Entity e, const Mat4& parentWorld);
    std::unordered_map<u32, Mat4> worldMatrices;
    std::unordered_map<u32, Vec3> worldPositions;
};

} // namespace xem
