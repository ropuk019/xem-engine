#pragma once
#include "core/Math.h"

namespace xem {

// Immediate-mode debug primitives collected per frame and drawn as overlays.
struct DebugDraw {
    struct Line { Vec3 a, b; Vec4 color; };
    struct Text3D { Vec3 pos; std::string text; Vec4 color; float size = 14; };

    std::vector<Line> lines;
    std::vector<Text3D> texts;
    bool enabled = true;

    void line(const Vec3& a, const Vec3& b, const Vec4& c = {0.2f, 1, 0.4f, 1}) {
        if (enabled) lines.push_back({a, b, c});
    }
    void box(const AABB& bb, const Vec4& c = {0.2f, 1, 0.4f, 1}) {
        Vec3 p[8] = {
            {bb.mn.x, bb.mn.y, bb.mn.z}, {bb.mx.x, bb.mn.y, bb.mn.z},
            {bb.mx.x, bb.mx.y, bb.mn.z}, {bb.mn.x, bb.mx.y, bb.mn.z},
            {bb.mn.x, bb.mn.y, bb.mx.z}, {bb.mx.x, bb.mn.y, bb.mx.z},
            {bb.mx.x, bb.mx.y, bb.mx.z}, {bb.mn.x, bb.mx.y, bb.mx.z}};
        int e[12][2] = {{0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}};
        for (auto& l : e) line(p[l[0]], p[l[1]], c);
    }
    void text(const Vec3& pos, const std::string& t, const Vec4& c = {1,1,1,1}, float size = 14) {
        if (enabled) texts.push_back({pos, t, c, size});
    }
    void clear() { lines.clear(); texts.clear(); }
};

} // namespace xem
