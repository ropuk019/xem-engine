#include "render/Rasterizer.h"

namespace xem {

static inline float edgeFn(float ax, float ay, float bx, float by, float px, float py) {
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

void Rasterizer::begin(Image& target, DepthBuffer& depthBuffer) {
    color = &target;
    depth = &depthBuffer;
    drawCalls = 0;
    triangles = 0;
    pixelsShaded = 0;
}

void Rasterizer::clearColor(const Vec4& c) {
    if (color) color->clear(c);
}

float Rasterizer::shadowFactor(const Vec3& world) {
    if (!shadowMap) return 1.0f;
    Vec4 lc = lightVP.multiply({world.x, world.y, world.z, 1});
    if (lc.w <= 0.001f) return 1.0f;
    Vec3 ndc{lc.x / lc.w, lc.y / lc.w, lc.z / lc.w};
    if (ndc.x < -1 || ndc.x > 1 || ndc.y < -1 || ndc.y > 1 || ndc.z < -1 || ndc.z > 1)
        return 1.0f;
    float su = ndc.x * 0.5f + 0.5f;
    float sv = ndc.y * 0.5f + 0.5f;
    float litDepth = ndc.z * 0.5f + 0.5f - 0.0022f;

    const int W = shadowMap->w, H = shadowMap->h;
    float fx = su * W, fy = (1 - sv) * H;
    int x = (int)fx, y = (int)fy;
    float sum = 0;
    for (int oy = -1; oy <= 1; ++oy)
        for (int ox = -1; ox <= 1; ++ox) {
            int sx = clampv(x + ox, 0, W - 1);
            int sy = clampv(y + oy, 0, H - 1);
            float stored = shadowMap->at(sx, sy);
            sum += stored >= litDepth ? 1.0f : 0.35f;
        }
    return sum / 9.0f;
}

Vec3 Rasterizer::shadeFragment(const Vec3& world, const Vec3& normal, const Vec2& uv,
                               const Material& mat, const Texture* tex, float& alpha) {
    Vec4 base = mat.albedo;
    if (tex) {
        Vec4 t = tex->sample(uv.x, uv.y);
        base = {base.x * t.x, base.y * t.y, base.z * t.z, base.w * t.w};
    }
    alpha = base.w;

    if (mat.unlit) return {clampv(base.x + mat.emissive.x, 0.f, 1.f),
                           clampv(base.y + mat.emissive.y, 0.f, 1.f),
                           clampv(base.z + mat.emissive.z, 0.f, 1.f)};

    Vec3 N = normal.lengthSq() > 1e-8f ? normal.normalized() : Vec3{0, 1, 0};
    Vec3 V = (cameraPos - world);
    if (V.lengthSq() < 1e-8f) V = {0, 0, 1};
    V = V.normalized();

    Vec3 col{base.x * ambient.x, base.y * ambient.y, base.z * ambient.z};

    for (const RasterLight& L : lights) {
        Vec3 ldir;
        float atten = 1.0f;
        if (L.type == 0) {
            ldir = L.direction * -1.0f; // direction travels; light points the other way
        } else {
            Vec3 d = L.position - world;
            float dist = d.length();
            ldir = dist > 1e-4f ? d / dist : Vec3{0, 1, 0};
            atten = clampv(1.0f - dist / std::max(0.1f, L.range), 0.f, 1.f);
            atten *= atten;
            if (L.type == 2) {
                Vec3 fromLight = (world - L.position).normalized();
                float cone = Vec3::dot(fromLight, L.direction);
                if (cone < L.spotCos) atten = 0;
                else atten *= smoothstep(L.spotCos, L.spotCos + 0.12f, cone);
            }
        }

        float ndl = std::max(Vec3::dot(N, ldir), 0.0f);
        float shadow = 1.0f;
        if (L.castShadow && shadowsEnabled) shadow = shadowFactor(world);

        Vec3 H = (ldir + V).normalized();
        float shininess = lerpf(10.0f, 90.0f, 1.0f - clampv(mat.roughness, 0.f, 1.f));
        float spec = std::pow(std::max(Vec3::dot(N, H), 0.0f), shininess) *
                     (1.0f - mat.roughness * 0.65f);

        col.x += base.x * L.color.x * L.intensity * ndl * atten * shadow;
        col.y += base.y * L.color.y * L.intensity * ndl * atten * shadow;
        col.z += base.z * L.color.z * L.intensity * ndl * atten * shadow;
        col.x += L.color.x * spec * atten * shadow * 0.5f;
        col.y += L.color.y * spec * atten * shadow * 0.5f;
        col.z += L.color.z * spec * atten * shadow * 0.5f;
    }

    col = col + mat.emissive;

    if (fogEnabled) {
        float dist = (cameraPos - world).length();
        float f = smoothstep(fogStart, fogEnd, dist);
        col = Vec3::lerp(col, fogColor, f);
    }
    return {clampv(col.x, 0.f, 1.f), clampv(col.y, 0.f, 1.f), clampv(col.z, 0.f, 1.f)};
}

void Rasterizer::rasterTriangle(const ShadeVertex v[3], const Material* mat,
                                const Texture* tex, const Vec4* flatColor,
                                bool writeDepth, bool alphaBlend) {
    if (!color || !depth) return;
    const int W = color->w, H = color->h;

    float area = edgeFn(v[0].sx, v[0].sy, v[1].sx, v[1].sy, v[2].sx, v[2].sy);
    if (std::abs(area) < 1e-5f) return;

    int minX = std::max(0, (int)std::floor(std::min({v[0].sx, v[1].sx, v[2].sx})));
    int maxX = std::min(W - 1, (int)std::ceil(std::max({v[0].sx, v[1].sx, v[2].sx})));
    int minY = std::max(0, (int)std::floor(std::min({v[0].sy, v[1].sy, v[2].sy})));
    int maxY = std::min(H - 1, (int)std::ceil(std::max({v[0].sy, v[1].sy, v[2].sy})));
    if (minX > maxX || minY > maxY) return;

    for (int y = minY; y <= maxY; ++y) {
        float py = y + 0.5f;
        for (int x = minX; x <= maxX; ++x) {
            float px = x + 0.5f;
            float w0 = edgeFn(v[1].sx, v[1].sy, v[2].sx, v[2].sy, px, py);
            float w1 = edgeFn(v[2].sx, v[2].sy, v[0].sx, v[0].sy, px, py);
            float w2 = edgeFn(v[0].sx, v[0].sy, v[1].sx, v[1].sy, px, py);
            bool inside = area > 0 ? (w0 >= 0 && w1 >= 0 && w2 >= 0)
                                   : (w0 <= 0 && w1 <= 0 && w2 <= 0);
            if (!inside) continue;

            float b0 = w0 / area, b1 = w1 / area, b2 = w2 / area;
            float invW = b0 * v[0].invW + b1 * v[1].invW + b2 * v[2].invW;
            if (invW <= 1e-7f) continue;
            // ShadeVertex.depth stores clip-space z. Perspective-correct NDC z
            // is sum(b_i * clipZ_i / w_i); storing NDC here and re-weighting by
            // 1/w would double-divide and corrupt large-triangle depths.
            float ndcZ = b0 * v[0].depth * v[0].invW + b1 * v[1].depth * v[1].invW +
                         b2 * v[2].depth * v[2].invW;
            float fragDepth = ndcZ * 0.5f + 0.5f;
            if (fragDepth < 0 || fragDepth > 1) continue;
            if (fragDepth >= depth->at(x, y)) continue;

            Vec4 outColor;
            float alpha = 1.0f;
            if (flatColor) {
                outColor = *flatColor;
                alpha = outColor.w;
            } else {
                Vec3 world = (v[0].world * (b0 * v[0].invW) + v[1].world * (b1 * v[1].invW) +
                              v[2].world * (b2 * v[2].invW)) / invW;
                Vec3 nrm = (v[0].normal * (b0 * v[0].invW) + v[1].normal * (b1 * v[1].invW) +
                            v[2].normal * (b2 * v[2].invW)) / invW;
                Vec2 uv{
                    (b0 * v[0].uv.x * v[0].invW + b1 * v[1].uv.x * v[1].invW +
                     b2 * v[2].uv.x * v[2].invW) / invW,
                    (b0 * v[0].uv.y * v[0].invW + b1 * v[1].uv.y * v[1].invW +
                     b2 * v[2].uv.y * v[2].invW) / invW};
                Vec3 rgb = shadeFragment(world, nrm, uv, *mat, tex, alpha);
                outColor = {rgb.x, rgb.y, rgb.z, alpha};
            }

            if (alphaBlend || alpha < 0.995f) {
                color->blendPixel(x, y, outColor);
                // Transparent fragments do not write depth.
            } else {
                depth->set(x, y, fragDepth);
                color->setPixel(x, y, outColor);
            }
            ++pixelsShaded;
        }
    }
}

namespace {
struct ClipVert {
    Vec4 clip;
    Vec3 world;
    Vec3 normal;
    Vec2 uv;
};

ClipVert lerpClip(const ClipVert& a, const ClipVert& b, float t) {
    ClipVert r;
    r.clip = {lerpf(a.clip.x, b.clip.x, t), lerpf(a.clip.y, b.clip.y, t),
              lerpf(a.clip.z, b.clip.z, t), lerpf(a.clip.w, b.clip.w, t)};
    r.world = Vec3::lerp(a.world, b.world, t);
    r.normal = Vec3::lerp(a.normal, b.normal, t);
    r.uv = {lerpf(a.uv.x, b.uv.x, t), lerpf(a.uv.y, b.uv.y, t)};
    return r;
}
} // namespace

void Rasterizer::drawMesh(const Mesh& mesh, const Mat4& model, const Mat4& viewProj,
                          const Material& material, const Texture* texture) {
    if (!color || !depth || mesh.empty()) return;
    ++drawCalls;
    triangles += mesh.triangleCount();

    std::vector<ClipVert> cv(mesh.positions.size());
    for (size_t i = 0; i < mesh.positions.size(); ++i) {
        Vec3 wp = model.transformPoint(mesh.positions[i]);
        cv[i].clip = viewProj.multiply({wp.x, wp.y, wp.z, 1});
        cv[i].world = wp;
        cv[i].normal = model.transformDir(mesh.normals.size() == mesh.positions.size()
                                              ? mesh.normals[i]
                                              : Vec3{0, 1, 0});
        cv[i].uv = i < mesh.uvs.size() ? mesh.uvs[i] : Vec2{0, 0};
    }

    const float NEAR_W = 0.05f;
    auto toShade = [&](const ClipVert& c) {
        ShadeVertex o;
        float iw = 1.0f / c.clip.w;
        o.world = c.world;
        o.normal = c.normal;
        o.uv = c.uv;
        o.invW = iw;
        o.sx = (c.clip.x * iw * 0.5f + 0.5f) * color->w;
        o.sy = (1.0f - (c.clip.y * iw * 0.5f + 0.5f)) * color->h;
        o.depth = c.clip.z; // raw clip z; see rasterTriangle
        return o;
    };

    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        u32 ia = mesh.indices[i], ib = mesh.indices[i + 1], ic = mesh.indices[i + 2];
        if (ia >= cv.size() || ib >= cv.size() || ic >= cv.size()) continue;

        // Sutherland-Hodgman clip against the full frustum in homogeneous
        // space. Without this, any triangle with a vertex behind the camera
        // (e.g. the huge ground plane) would vanish entirely, and unclipped
        // coordinates would overflow float barycentric precision.
        std::vector<ClipVert> poly = {cv[ia], cv[ib], cv[ic]};
        static const float coeffs[7][4] = {
            {1, 0, 0, 1},   // w + x >= 0 (left)
            {-1, 0, 0, 1},  // w - x >= 0 (right)
            {0, 1, 0, 1},   // w + y >= 0 (bottom)
            {0, -1, 0, 1},  // w - y >= 0 (top)
            {0, 0, 1, 1},   // w + z >= 0 (near)
            {0, 0, -1, 1},  // w - z >= 0 (far)
            {0, 0, 0, 1},   // w >= NEAR_W handled by offset below
        };
        for (int plane = 0; plane < 7 && poly.size() >= 3; ++plane) {
            const float* c = coeffs[plane];
            auto dist = [&](const ClipVert& v) {
                float d = c[0] * v.clip.x + c[1] * v.clip.y + c[2] * v.clip.z + c[3] * v.clip.w;
                if (plane == 6) d -= NEAR_W;
                return d;
            };
            std::vector<ClipVert> clipped;
            for (size_t k = 0; k < poly.size(); ++k) {
                const ClipVert& cur = poly[k];
                const ClipVert& prev = poly[(k + poly.size() - 1) % poly.size()];
                float dCur = dist(cur), dPrev = dist(prev);
                bool curIn = dCur >= 0, prevIn = dPrev >= 0;
                if (curIn != prevIn) {
                    float denom = dPrev - dCur;
                    float t = std::abs(denom) > 1e-12f ? dPrev / denom : 0.5f;
                    clipped.push_back(lerpClip(prev, cur, t));
                }
                if (curIn) clipped.push_back(cur);
            }
            poly = std::move(clipped);
        }
        std::vector<ClipVert>& out = poly;
        if (out.size() < 3) continue;
        ShadeVertex v0 = toShade(out[0]);
        for (size_t k = 1; k + 1 < out.size(); ++k) {
            ShadeVertex tri[3] = {v0, toShade(out[k]), toShade(out[k + 1])};
            rasterTriangle(tri, &material, texture, nullptr, true, false);
        }
    }
}

void Rasterizer::drawShadowDepth(const Mesh& mesh, const Mat4& model,
                                 const Mat4& lightViewProj, DepthBuffer& shadow) {
    if (mesh.empty()) return;
    const int W = shadow.w, H = shadow.h;
    std::vector<Vec4> clips(mesh.positions.size());
    for (size_t i = 0; i < mesh.positions.size(); ++i) {
        Vec3 wp = model.transformPoint(mesh.positions[i]);
        clips[i] = lightViewProj.multiply({wp.x, wp.y, wp.z, 1});
    }
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        u32 idx[3] = {mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]};
        float sx[3], sy[3], dz[3];
        bool ok = true;
        for (int k = 0; k < 3; ++k) {
            const Vec4& c = clips[idx[k]];
            if (c.w <= 0.01f) { ok = false; break; }
            float nx = c.x / c.w, ny = c.y / c.w, nz = c.z / c.w;
            sx[k] = (nx * 0.5f + 0.5f) * W;
            sy[k] = (1 - (ny * 0.5f + 0.5f)) * H;
            dz[k] = nz * 0.5f + 0.5f;
        }
        if (!ok) continue;
        float area = edgeFn(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2]);
        if (std::abs(area) < 1e-5f) continue;
        int minX = std::max(0, (int)std::floor(std::min({sx[0], sx[1], sx[2]})));
        int maxX = std::min(W - 1, (int)std::ceil(std::max({sx[0], sx[1], sx[2]})));
        int minY = std::max(0, (int)std::floor(std::min({sy[0], sy[1], sy[2]})));
        int maxY = std::min(H - 1, (int)std::ceil(std::max({sy[0], sy[1], sy[2]})));
        for (int y = minY; y <= maxY; ++y)
            for (int x = minX; x <= maxX; ++x) {
                float px = x + .5f, py = y + .5f;
                float w0 = edgeFn(sx[1], sy[1], sx[2], sy[2], px, py);
                float w1 = edgeFn(sx[2], sy[2], sx[0], sy[0], px, py);
                float w2 = edgeFn(sx[0], sy[0], sx[1], sy[1], px, py);
                bool inside = area > 0 ? (w0 >= 0 && w1 >= 0 && w2 >= 0)
                                        : (w0 <= 0 && w1 <= 0 && w2 <= 0);
                if (!inside) continue;
                float b0 = w0 / area, b1 = w1 / area, b2 = w2 / area;
                float d = b0 * dz[0] + b1 * dz[1] + b2 * dz[2];
                if (d >= 0 && d <= 1 && d < shadow.at(x, y)) shadow.set(x, y, d);
            }
    }
}

void Rasterizer::drawBillboards(const std::vector<Billboard>& billboards,
                                const Mat4& viewProj, const Vec3& right, const Vec3& up) {
    if (!color || !depth) return;
    for (const Billboard& bb : billboards) {
        Vec3 corners[4] = {
            bb.center - right * bb.size * .5f - up * bb.size * .5f,
            bb.center + right * bb.size * .5f - up * bb.size * .5f,
            bb.center + right * bb.size * .5f + up * bb.size * .5f,
            bb.center - right * bb.size * .5f + up * bb.size * .5f};
        ShadeVertex v[4];
        bool ok = true;
        for (int k = 0; k < 4; ++k) {
            Vec4 clip = viewProj.multiply({corners[k].x, corners[k].y, corners[k].z, 1});
            if (clip.w <= 0.01f) { ok = false; break; }
            float nx = clip.x / clip.w, ny = clip.y / clip.w;
            v[k].sx = (nx * .5f + .5f) * color->w;
            v[k].sy = (1 - (ny * .5f + .5f)) * color->h;
            v[k].depth = clip.z; // raw clip z; see rasterTriangle
            v[k].invW = 1 / clip.w;
            v[k].world = corners[k];
            v[k].normal = {0, 1, 0};
            v[k].uv = {0, 0};
        }
        if (!ok) continue;
        ShadeVertex t1[3] = {v[0], v[1], v[2]};
        ShadeVertex t2[3] = {v[0], v[2], v[3]};
        rasterTriangle(t1, nullptr, nullptr, &bb.color, false, true);
        rasterTriangle(t2, nullptr, nullptr, &bb.color, false, true);
        triangles += 2;
    }
}

void Rasterizer::drawLine3D(const Vec3& a, const Vec3& b, const Vec4& c,
                            const Mat4& viewProj) {
    if (!color) return;
    Vec4 ca = viewProj.multiply({a.x, a.y, a.z, 1});
    Vec4 cb = viewProj.multiply({b.x, b.y, b.z, 1});
    if (ca.w <= 0.01f || cb.w <= 0.01f) return;
    int x0 = (int)((ca.x / ca.w * .5f + .5f) * color->w);
    int y0 = (int)((1 - (ca.y / ca.w * .5f + .5f)) * color->h);
    int x1 = (int)((cb.x / cb.w * .5f + .5f) * color->w);
    int y1 = (int)((1 - (cb.y / cb.w * .5f + .5f)) * color->h);
    color->drawLine2D(x0, y0, x1, y1, c);
}

} // namespace xem
