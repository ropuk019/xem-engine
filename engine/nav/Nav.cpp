#include "nav/Nav.h"
#include <queue>

namespace xem {

void GridNav::configure(Vec3 center, float worldWidth, float worldDepth, float cell) {
    cellSize = cell;
    width = std::max(4, (int)(worldWidth / cell));
    depth = std::max(4, (int)(worldDepth / cell));
    origin = {center.x - width * cell * .5f, center.y, center.z - depth * cell * .5f};
    blocked.assign((size_t)width * depth, 0);
}

void GridNav::clearBlocked() {
    std::fill(blocked.begin(), blocked.end(), 0);
}

bool GridNav::inBounds(int cx, int cz) const {
    return cx >= 0 && cz >= 0 && cx < width && cz < depth;
}

bool GridNav::isBlockedCell(int cx, int cz) const {
    if (!inBounds(cx, cz)) return true;
    return blocked[(size_t)cz * width + cx] != 0;
}

void GridNav::setBlocked(int cx, int cz, bool b) {
    if (!inBounds(cx, cz)) return;
    blocked[(size_t)cz * width + cx] = b ? 1 : 0;
}

Vec3 GridNav::cellCenter(int cx, int cz) const {
    return {origin.x + (cx + .5f) * cellSize, origin.y,
            origin.z + (cz + .5f) * cellSize};
}

void GridNav::worldToCell(const Vec3& p, int& cx, int& cz) const {
    cx = (int)std::floor((p.x - origin.x) / cellSize);
    cz = (int)std::floor((p.z - origin.z) / cellSize);
}

void GridNav::rasterizeSceneObstacles(Scene& scene) {
    clearBlocked();
    for (Entity e : scene.registry.allEntities()) {
        auto* col = scene.registry.get<Collider>(e);
        if (!col || col->trigger) continue;
        if (col->shape == 2) continue; // capsules are characters, not static blockers
        Vec3 pos = scene.worldPosition(e) + col->center;
        Vec3 half = col->halfExtents;
        if (col->shape == 1) half = {col->radius, col->radius, col->radius};
        // Expand by half a cell so agents don't clip walls.
        float pad = cellSize * .35f;
        int x0, z0, x1, z1;
        worldToCell({pos.x - half.x - pad, 0, pos.z - half.z - pad}, x0, z0);
        worldToCell({pos.x + half.x + pad, 0, pos.z + half.z + pad}, x1, z1);
        for (int cz = z0; cz <= z1; ++cz)
            for (int cx = x0; cx <= x1; ++cx)
                setBlocked(cx, cz, true);
    }
}

struct Node {
    int idx;
    float f;
    bool operator>(const Node& o) const { return f > o.f; }
};

std::vector<Vec3> GridNav::findPath(const Vec3& start, const Vec3& goal) const {
    int sx, sz, gx, gz;
    worldToCell(start, sx, sz);
    worldToCell(goal, gx, gz);
    gx = clampv(gx, 0, width - 1);
    gz = clampv(gz, 0, depth - 1);

    // If the goal cell is blocked, search a nearby free cell.
    if (isBlockedCell(gx, gz)) {
        bool found = false;
        for (int r = 1; r <= 4 && !found; ++r)
            for (int dz = -r; dz <= r && !found; ++dz)
                for (int dx = -r; dx <= r && !found; ++dx) {
                    int nx = gx + dx, nz = gz + dz;
                    if (inBounds(nx, nz) && !isBlockedCell(nx, nz)) { gx = nx; gz = nz; found = true; }
                }
        if (!found) return {};
    }
    if (isBlockedCell(sx, sz)) {
        // Allow starting inside a blocked cell (character overlapping padding).
        // Find nearest free neighbor for pathing start.
        bool found = false;
        for (int r = 1; r <= 3 && !found; ++r)
            for (int dz = -r; dz <= r && !found; ++dz)
                for (int dx = -r; dx <= r && !found; ++dx) {
                    int nx = sx + dx, nz = sz + dz;
                    if (inBounds(nx, nz) && !isBlockedCell(nx, nz)) { sx = nx; sz = nz; found = true; }
                }
    }

    const int N = width * depth;
    auto idx = [&](int x, int z) { return z * width + x; };
    std::vector<float> g(N, 1e30f);
    std::vector<int> came(N, -1);
    std::vector<u8> closed(N, 0);
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> open;

    int startIdx = idx(sx, sz), goalIdx = idx(gx, gz);
    g[startIdx] = 0;
    auto heuristic = [&](int x, int z) {
        float dx = (float)(x - gx), dz = (float)(z - gz);
        return std::sqrt(dx * dx + dz * dz);
    };
    open.push({startIdx, heuristic(sx, sz)});

    const int dirs[8][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};
    int iterations = 0;
    while (!open.empty() && iterations++ < N * 4) {
        Node cur = open.top();
        open.pop();
        if (cur.idx == goalIdx) break;
        if (closed[cur.idx]) continue;
        closed[cur.idx] = 1;
        int cx = cur.idx % width, cz = cur.idx / width;
        for (auto& d : dirs) {
            int nx = cx + d[0], nz = cz + d[1];
            if (!inBounds(nx, nz) || isBlockedCell(nx, nz)) continue;
            // No corner cutting through two orthogonally blocked cells.
            if (d[0] != 0 && d[1] != 0 &&
                (isBlockedCell(cx + d[0], cz) || isBlockedCell(cx, cz + d[1])))
                continue;
            int ni = idx(nx, nz);
            if (closed[ni]) continue;
            float step = (d[0] && d[1]) ? 1.4142f : 1.0f;
            float ng = g[cur.idx] + step;
            if (ng < g[ni]) {
                g[ni] = ng;
                came[ni] = cur.idx;
                open.push({ni, ng + heuristic(nx, nz)});
            }
        }
    }

    if (came[goalIdx] < 0 && goalIdx != startIdx) return {};

    std::vector<Vec3> cells;
    int cur = goalIdx;
    while (cur >= 0) {
        cells.push_back(cellCenter(cur % width, cur / width));
        if (cur == startIdx) break;
        cur = came[cur];
    }
    std::reverse(cells.begin(), cells.end());
    // Replace first cell center with exact start position.
    if (!cells.empty()) cells[0] = start;
    cells.back() = cellCenter(gx, gz);
    return smooth(cells);
}

bool GridNav::lineClear(Vec3 a, Vec3 b) const {
    // Sample along the segment at half-cell steps.
    float dist = Vec3::distance(a, b);
    int steps = std::max(1, (int)(dist / (cellSize * .4f)));
    for (int i = 0; i <= steps; ++i) {
        float t = (float)i / steps;
        Vec3 p = Vec3::lerp(a, b, t);
        int cx, cz;
        worldToCell(p, cx, cz);
        if (isBlockedCell(cx, cz)) return false;
    }
    return true;
}

std::vector<Vec3> GridNav::smooth(const std::vector<Vec3>& path) const {
    if (path.size() <= 2) return path;
    std::vector<Vec3> out;
    out.push_back(path.front());
    size_t anchor = 0;
    while (anchor + 1 < path.size()) {
        size_t farthest = anchor + 1;
        for (size_t j = path.size() - 1; j > anchor + 1; --j) {
            if (lineClear(path[anchor], path[j])) { farthest = j; break; }
        }
        out.push_back(path[farthest]);
        anchor = farthest;
    }
    return out;
}

} // namespace xem
