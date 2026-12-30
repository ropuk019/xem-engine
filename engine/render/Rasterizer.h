#pragma once
#include "render/RenderAssets.h"

namespace xem {

struct RasterLight {
    int type = 0; // 0 directional, 1 point, 2 spot
    Vec3 position;
    Vec3 direction{0, -1, 0};
    Vec3 color{1, 1, 1};
    float intensity = 1.2f;
    float range = 25;
    float spotCos = 0.8f;
    bool castShadow = false;
};

struct Billboard {
    Vec3 center;
    float size = 0.2f;
    Vec4 color{1, 1, 1, 1};
};

// CPU triangle rasterizer. It is a real pipeline (transform, clip reject,
// perspective-correct interpolation, z-buffer, lighting, shadow map, alpha
// billboards) so the engine renders actual scene geometry with no GPU.
class Rasterizer {
public:
    Image* color = nullptr;
    DepthBuffer* depth = nullptr;
    DepthBuffer* shadowMap = nullptr;
    Mat4 lightVP;

    Vec3 cameraPos{0, 5, -8};
    Vec3 ambient{0.3f, 0.32f, 0.4f};
    std::vector<RasterLight> lights;

    Vec3 fogColor{0.62f, 0.70f, 0.82f};
    float fogStart = 35;
    float fogEnd = 110;
    bool fogEnabled = true;
    bool shadowsEnabled = true;

    int drawCalls = 0;
    int triangles = 0;
    int pixelsShaded = 0;

    void begin(Image& target, DepthBuffer& depthBuffer);
    void clearColor(const Vec4& c);

    void drawMesh(const Mesh& mesh, const Mat4& model, const Mat4& viewProj,
                  const Material& material, const Texture* texture);
    void drawShadowDepth(const Mesh& mesh, const Mat4& model, const Mat4& lightViewProj,
                         DepthBuffer& shadow);
    void drawBillboards(const std::vector<Billboard>& billboards, const Mat4& viewProj,
                        const Vec3& camRight, const Vec3& camUp);
    void drawLine3D(const Vec3& a, const Vec3& b, const Vec4& c, const Mat4& viewProj);

private:
    struct ShadeVertex {
        float sx, sy, depth, invW;
        Vec3 world;
        Vec3 normal;
        Vec2 uv;
    };

    Vec3 shadeFragment(const Vec3& world, const Vec3& normal, const Vec2& uv,
                       const Material& mat, const Texture* tex, float& alpha);
    float shadowFactor(const Vec3& world);
    void rasterTriangle(const ShadeVertex v[3], const Material* mat, const Texture* tex,
                        const Vec4* flatColor, bool writeDepth, bool alphaBlend);
};

} // namespace xem
