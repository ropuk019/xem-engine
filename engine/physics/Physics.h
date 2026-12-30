#pragma once
#include "scene/Scene.h"
#include "render/DebugDraw.h"

namespace xem {

struct ContactEvent {
    Entity a, b;
    Vec3 point;
    Vec3 normal;
    bool trigger = false;
};

// Lightweight real physics: gravity integration, AABB/sphere/capsule
// collision, impulse-ish response, raycasts and kinematic characters.
// Not a Jolt replacement; intentionally small enough to audit fully.
class PhysicsWorld {
public:
    Vec3 gravity{0, -14, 0};
    std::vector<ContactEvent> events;
    int bodyCount = 0;
    int contactCount = 0;

    void step(Scene& scene, float dt);
    RayHit raycast(Scene& scene, const Vec3& origin, const Vec3& dir,
                   float maxDistance = 100.0f, Entity ignore = INVALID_ENTITY);

    // Kinematic capsule character. horizontalWish is a direction (magnitude
    // <= 1); jump triggers when grounded. Moves and collides immediately.
    void moveCharacter(Scene& scene, Entity e, const Vec3& horizontalWish,
                       bool jump, float dt);

    // Horizontal circle/capsule separation between characters.
    void separateCharacters(Scene& scene);

    void drawDebug(Scene& scene, DebugDraw& debug);

    // Terrain height lookup (first Terrain component), 0 if none.
    float terrainHeight(Scene& scene, float x, float z) const;

    struct Shape {
        int kind = 0; // 0 box, 1 sphere, 2 capsule
        Vec3 center;
        Vec3 half;
        float radius = .5f;
        float height = 1.8f;
        Entity entity;
        bool trigger = false;
    };

private:
    Shape makeShape(Scene& scene, Entity e) const;
    std::vector<Shape> collectShapes(Scene& scene) const;
    bool capsuleHitsShape(const Vec3& feetPos, float radius, float height,
                         const Shape& s, Vec3* pushOut = nullptr) const;
};

// ---------------------------------------------------------------------------
// 2D physics: AABB/circle bodies, gravity, distance joints, raycasts.
// ---------------------------------------------------------------------------
struct Joint2D {
    Entity a, b;
    float length = 2.0f;
    float stiffness = 0.8f; // 0..1 positional correction
};

class Physics2D {
public:
    Vec2 gravity{0, -14};
    std::vector<Joint2D> joints;
    int bodyCount = 0;

    void step(Scene& scene, float dt);
    bool raycast(Scene& scene, const Vec2& origin, const Vec2& dir, float maxDistance,
                  Vec2& point, Entity& hitEntity) const;
};

} // namespace xem
