#pragma once
#include "core/Math.h"
#include "core/Json.h"

namespace xem {

// RGBA8 image. Coordinate origin is top-left for all 2D/drawing operations;
// the 3D rasterizer flips NDC Y when mapping to pixels.
struct Image {
    int w = 0, h = 0;
    std::vector<u8> px; // size w*h*4

    Image() = default;
    Image(int width, int height) { resize(width, height); }

    void resize(int width, int height);
    void clear(u8 r, u8 g, u8 b, u8 a = 255);
    void clear(const Vec4& c) { clear((u8)(c.x * 255), (u8)(c.y * 255), (u8)(c.z * 255), (u8)(c.w * 255)); }

    inline void setPixel(int x, int y, const Vec4& c) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        size_t i = ((size_t)y * w + x) * 4;
        px[i + 0] = (u8)clampv(c.x * 255.f, 0.f, 255.f);
        px[i + 1] = (u8)clampv(c.y * 255.f, 0.f, 255.f);
        px[i + 2] = (u8)clampv(c.z * 255.f, 0.f, 255.f);
        px[i + 3] = (u8)clampv(c.w * 255.f, 0.f, 255.f);
    }
    // Source-over alpha blend.
    inline void blendPixel(int x, int y, const Vec4& c) {
        if (x < 0 || y < 0 || x >= w || y >= h || c.w <= 0.003f) return;
        size_t i = ((size_t)y * w + x) * 4;
        float sa = clampv(c.w, 0.f, 1.f);
        float da = px[i + 3] / 255.f;
        float outA = sa + da * (1 - sa);
        if (outA < 1e-5f) return;
        auto mix = [&](float src, u8 dst) -> u8 {
            float d = dst / 255.f;
            float out = (src * sa + d * da * (1 - sa)) / outA;
            return (u8)clampv(out * 255.f, 0.f, 255.f);
        };
        px[i + 0] = mix(c.x, px[i + 0]);
        px[i + 1] = mix(c.y, px[i + 1]);
        px[i + 2] = mix(c.z, px[i + 2]);
        px[i + 3] = (u8)(outA * 255);
    }
    Vec4 getPixel(int x, int y) const;

    void fillRect(int x0, int y0, int x1, int y1, const Vec4& c);
    void strokeRect(int x0, int y0, int x1, int y1, const Vec4& c, int thickness = 1);
    void drawLine2D(int x0, int y0, int x1, int y1, const Vec4& c, int thickness = 1);

    bool savePng(const std::string& path) const;
    bool saveJpg(const std::string& path, int quality = 88) const;
    static Result<Image> load(const std::string& path);
    static Result<Image> loadFromMemory(const std::vector<u8>& bytes);
};

struct DepthBuffer {
    int w = 0, h = 0;
    std::vector<float> d;
    DepthBuffer() = default;
    DepthBuffer(int width, int height) { resize(width, height); }
    void resize(int width, int height) {
        w = width; h = height;
        d.assign((size_t)w * h, 1.0f);
    }
    void clear() { std::fill(d.begin(), d.end(), 1.0f); }
    inline float at(int x, int y) const { return d[(size_t)y * w + x]; }
    inline void set(int x, int y, float v) { d[(size_t)y * w + x] = v; }
};

} // namespace xem
