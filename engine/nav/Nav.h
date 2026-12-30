#pragma once
#include "core/Math.h"
#include "scene/Scene.h"

namespace xem {

// Grid A* navigation. The grid lies on the XZ plane at a fixed Y.
class GridNav {
public:
    int width = 40;
    int depth = 40;
    float cellSize = 1.0f;
    Vec3 origin{0, 0, 0}; // world position of cell (0,0) center? use min corner

    std::vector<u8> blocked; // width*depth

    void configure(Vec3 center, float worldWidth, float worldDepth, float cell = 1.0f);
    void clearBlocked();
    void rasterizeSceneObstacles(Scene& scene);

    bool inBounds(int cx, int cz) const;
    bool isBlockedCell(int cx, int cz) const;
    void setBlocked(int cx, int cz, bool b);

    Vec3 cellCenter(int cx, int cz) const;
    void worldToCell(const Vec3& p, int& cx, int& cz) const;

    // Returns world-space waypoints from start to goal (excluding start).
    // Empty if no path. Deterministic tie-breaking.
    std::vector<Vec3> findPath(const Vec3& start, const Vec3& goal) const;

    // Smoothes a cell path by line-of-sight string pulling.
    std::vector<Vec3> smooth(const std::vector<Vec3>& path) const;
    bool lineClear(Vec3 a, Vec3 b) const;
};

} // namespace xem
