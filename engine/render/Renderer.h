#pragma once
#include "render/Rasterizer.h"
#include "render/DebugDraw.h"
#include "scene/Scene.h"

namespace xem {

struct RenderStats {
    int drawCalls = 0;
    int triangles = 0;
    int entitiesDrawn = 0;
    int entitiesCulled = 0;
    int lights = 0;
    int particles = 0;
    float cpuMs = 0;
};

// High-level scene renderer: camera selection, shadow pass, frustum culling,
// opaque + transparent + debug passes into an RGBA Image.
class Renderer {
public:
    int width = 640;
    int height = 360;
    int quality = 2; // 0 low, 1 medium, 2 high, 3 ultra
    float timeOfDay = 1.0f; // 0 night .. 1 noon, drives sky tint

    Image frame;
    DepthBuffer depth;
    DepthBuffer shadowDepth;
    Rasterizer raster;
    RenderCache cache;
    DebugDraw debug;
    RenderStats stats;

    Mat4 view;
    Mat4 proj;
    Mat4 viewProj;
    Vec3 cameraPos{0, 6, -10};
    Vec3 cameraForward{0, 0, 1};

    Renderer();

    void setResolution(int w, int h);
    void setQuality(int q);
    void setAssetRoot(const std::string& assetsDir);

    // Renders the scene. Returns a reference to the internal frame image.
    Image& render(Scene& scene);

    // Projects a world point to screen pixels (for UI/debug). Returns false
    // when behind the camera.
    bool project(const Vec3& world, Vec2& screen) const;

private:
    void setupCamera(Scene& scene);
    void buildLights(Scene& scene);
    void renderShadowPass(Scene& scene);
    bool frustumCull(const AABB& worldBounds) const;
    void paintSky(const Vec3& top, const Vec3& horizon);
};

} // namespace xem
