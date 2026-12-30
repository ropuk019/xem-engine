#include "render/Renderer.h"
#include "render/TextDraw.h"

namespace xem {

struct Plane {
    Vec3 n;
    float d;
};

static void extractFrustumPlanes(const Mat4& m, Plane planes[6]) {
    // Row-major M; clip = M * v. Rows:
    const float* x = m.m;
    auto norm = [](Plane& p) {
        float l = std::sqrt(p.n.x * p.n.x + p.n.y * p.n.y + p.n.z * p.n.z);
        if (l > 1e-8f) { p.n = p.n * (1 / l); p.d /= l; }
    };
    planes[0] = {{x[12] + x[0], x[13] + x[1], x[14] + x[2]}, x[15] + x[3]}; // left
    planes[1] = {{x[12] - x[0], x[13] - x[1], x[14] - x[2]}, x[15] - x[3]}; // right
    planes[2] = {{x[12] + x[4], x[13] + x[5], x[14] + x[6]}, x[15] + x[7]}; // bottom
    planes[3] = {{x[12] - x[4], x[13] - x[5], x[14] - x[6]}, x[15] - x[7]}; // top
    planes[4] = {{x[12] + x[8], x[13] + x[9], x[14] + x[10]}, x[15] + x[11]}; // near
    planes[5] = {{x[12] - x[8], x[13] - x[9], x[14] - x[10]}, x[15] - x[11]}; // far
    for (int i = 0; i < 6; ++i) norm(planes[i]);
}

static AABB transformBounds(const AABB& b, const Mat4& m) {
    Vec3 corners[8] = {
        {b.mn.x,b.mn.y,b.mn.z},{b.mx.x,b.mn.y,b.mn.z},{b.mx.x,b.mx.y,b.mn.z},{b.mn.x,b.mx.y,b.mn.z},
        {b.mn.x,b.mn.y,b.mx.z},{b.mx.x,b.mn.y,b.mx.z},{b.mx.x,b.mx.y,b.mx.z},{b.mn.x,b.mx.y,b.mx.z}};
    Vec3 mn{1e30f,1e30f,1e30f}, mx{-1e30f,-1e30f,-1e30f};
    for (Vec3 c : corners) {
        Vec3 w = m.transformPoint(c);
        mn = {std::min(mn.x,w.x), std::min(mn.y,w.y), std::min(mn.z,w.z)};
        mx = {std::max(mx.x,w.x), std::max(mx.y,w.y), std::max(mx.z,w.z)};
    }
    return AABB(mn, mx);
}

static Ref<Mesh> spriteQuad() {
    static Ref<Mesh> q = [] {
        auto m = std::make_shared<Mesh>();
        m->positions = {{-.5f,-.5f,0},{.5f,-.5f,0},{.5f,.5f,0},{-.5f,.5f,0}};
        m->normals = {{0,0,1},{0,0,1},{0,0,1},{0,0,1}};
        m->uvs = {{0,1},{1,1},{1,0},{0,0}};
        m->indices = {0,1,2,0,2,3};
        m->computeBounds();
        return m;
    }();
    return q;
}

Renderer::Renderer() {
    setResolution(width, height);
    setQuality(quality);
}

void Renderer::setResolution(int w, int h) {
    width = std::max(64, w);
    height = std::max(64, h);
    frame.resize(width, height);
    depth.resize(width, height);
}

void Renderer::setQuality(int q) {
    quality = clampv(q, 0, 3);
    int shadowRes = quality == 0 ? 256 : quality == 1 ? 512 : 1024;
    shadowDepth.resize(shadowRes, shadowRes);
    raster.shadowsEnabled = quality >= 1;
}

void Renderer::setAssetRoot(const std::string& dir) {
    cache.setAssetRoot(dir);
}

void Renderer::paintSky(const Vec3& top, const Vec3& horizon) {
    for (int y = 0; y < height; ++y) {
        float t = (float)y / height;
        Vec3 c = Vec3::lerp(top, horizon, smoothstep(0.0f, 1.0f, std::pow(t, 0.75f)));
        u8 r = (u8)(c.x * 255), g = (u8)(c.y * 255), b = (u8)(c.z * 255);
        for (int x = 0; x < width; ++x) {
            size_t i = ((size_t)y * width + x) * 4;
            frame.px[i] = r; frame.px[i+1] = g; frame.px[i+2] = b; frame.px[i+3] = 255;
        }
    }
}

void Renderer::setupCamera(Scene& scene) {
    Entity camE = scene.primaryCamera();
    cameraPos = {0, 6, 11};
    cameraForward = {0, -0.15f, -1};
    float fov = 60, orthoSize = 6;
    bool ortho = false;
    float nearP = .1f, farP = 300;

    if (camE.valid()) {
        cameraPos = scene.worldPosition(camE);
        if (auto* t = scene.registry.get<Transform>(camE)) {
            Vec3 e = t->rotation;
            cameraForward = {
                -std::sin(e.y) * std::cos(e.x),
                 std::sin(e.x),
                -std::cos(e.y) * std::cos(e.x)};
        }
        if (auto* c = scene.registry.get<CameraComp>(camE)) {
            fov = c->fov; ortho = c->orthographic; orthoSize = c->orthoSize;
            nearP = c->nearPlane; farP = c->farPlane;
        }
    }
    cameraForward = cameraForward.normalized();
    Vec3 target = cameraPos + cameraForward * 10.0f;
    Vec3 up{0, 1, 0};
    view = Mat4::lookAt(cameraPos, target, up);
    float aspect = (float)width / height;
    proj = ortho ? Mat4::ortho(-orthoSize * aspect, orthoSize * aspect, -orthoSize, orthoSize, nearP, farP)
                 : Mat4::perspective(fov * DEG2RAD, aspect, nearP, farP);
    viewProj = proj * view;
}

void Renderer::buildLights(Scene& scene) {
    raster.lights.clear();
    for (Entity e : scene.registry.allEntities()) {
        auto* l = scene.registry.get<LightComp>(e);
        if (!l) continue;
        RasterLight rl;
        rl.type = l->type;
        rl.color = l->color;
        rl.intensity = l->intensity;
        rl.range = l->range;
        rl.spotCos = std::cos(rad(l->spotAngle));
        rl.castShadow = l->castShadow;
        rl.position = scene.worldPosition(e);
        Vec3 rot{0, 0, 0};
        if (auto* t = scene.registry.get<Transform>(e)) rot = t->rotation;
        rl.direction = {
            -std::sin(rot.y) * std::cos(rot.x),
             std::sin(rot.x),
            -std::cos(rot.y) * std::cos(rot.x)};
        raster.lights.push_back(rl);
    }
}

void Renderer::renderShadowPass(Scene& scene) {
    int shadowLight = -1;
    for (int i = 0; i < (int)raster.lights.size(); ++i)
        if (raster.lights[i].type == 0 && raster.lights[i].castShadow) { shadowLight = i; break; }
    if (shadowLight < 0 || !raster.shadowsEnabled) {
        raster.shadowMap = nullptr;
        return;
    }
    const RasterLight& sl = raster.lights[shadowLight];
    Vec3 focus = cameraPos + cameraForward * 12.0f;
    focus.y = std::max(0.5f, focus.y);
    Vec3 lightPos = focus - sl.direction * 48.0f;
    Vec3 up = std::abs(Vec3::dot(sl.direction, {0, 1, 0})) > .95f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    Mat4 lv = Mat4::lookAt(lightPos, focus, up);
    Mat4 lp = Mat4::ortho(-26, 26, -26, 26, 1, 130);
    Mat4 lvp = lp * lv;

    shadowDepth.clear();
    for (Entity e : scene.registry.allEntities()) {
        auto* mr = scene.registry.get<MeshRenderer>(e);
        if (!mr || !mr->visible || !mr->castShadow) continue;
        Ref<Mesh> mesh = cache.mesh(mr->mesh);
        if (!mesh || mesh->empty()) continue;
        raster.drawShadowDepth(*mesh, scene.worldMatrix(e), lvp, shadowDepth);
    }
    raster.shadowMap = &shadowDepth;
    raster.lightVP = lvp;
}

bool Renderer::frustumCull(const AABB& worldBounds) const {
    Plane planes[6];
    extractFrustumPlanes(viewProj, planes);
    for (const Plane& p : planes) {
        Vec3 pv = worldBounds.mn;
        if (p.n.x >= 0) pv.x = worldBounds.mx.x;
        if (p.n.y >= 0) pv.y = worldBounds.mx.y;
        if (p.n.z >= 0) pv.z = worldBounds.mx.z;
        if (Vec3::dot(p.n, pv) + p.d < 0) return true;
    }
    return false;
}

Image& Renderer::render(Scene& scene) {
    u64 t0 = nowMicros();
    scene.updateTransforms();

    setupCamera(scene);
    buildLights(scene);

    // Day/night sky gradient.
    float day = smoothstep(0.12f, 0.55f, timeOfDay);
    Vec3 nightTop{0.015f, 0.02f, 0.06f}, nightHorizon{0.07f, 0.09f, 0.18f};
    Vec3 dayTop{0.28f, 0.47f, 0.78f}, dayHorizon{0.64f, 0.74f, 0.86f};
    Vec3 skyTop = Vec3::lerp(nightTop, dayTop, day);
    Vec3 skyHor = Vec3::lerp(nightHorizon, dayHorizon, day);
    if (const JVal* fog = scene.settings.find("fog"); fog && fog->find("color")) {
        const JVal* c = fog->find("color");
        if (c->isArray() && c->a.size() >= 3)
            skyHor = Vec3::lerp(skyHor, {c->a[0].asFloat(), c->a[1].asFloat(), c->a[2].asFloat()}, .5f);
    }
    paintSky(skyTop, skyHor);
    depth.clear();

    raster.begin(frame, depth);
    raster.cameraPos = cameraPos;
    raster.ambient = scene.ambientColor() * (0.30f + 0.70f * day);
    if (const JVal* fog = scene.settings.find("fog")) {
        if (const JVal* c = fog->find("color"); c && c->isArray() && c->a.size() >= 3)
            raster.fogColor = {c->a[0].asFloat(), c->a[1].asFloat(), c->a[2].asFloat()};
        raster.fogStart = fog->find("start") ? fog->find("start")->asFloat(35) : 35;
        raster.fogEnd = fog->find("end") ? fog->find("end")->asFloat(110) : 110;
        raster.fogEnabled = fog->find("enabled") ? fog->find("enabled")->asBool(true) : true;
    }

    renderShadowPass(scene);

    stats = RenderStats{};
    stats.lights = (int)raster.lights.size();

    // Opaque + alpha-tested meshes.
    for (Entity e : scene.registry.allEntities()) {
        auto* mr = scene.registry.get<MeshRenderer>(e);
        if (!mr || !mr->visible) continue;
        Ref<Mesh> mesh = cache.mesh(mr->mesh);
        if (!mesh || mesh->empty()) continue;
        Mat4 model = scene.worldMatrix(e);

        AABB wb = transformBounds(mesh->bounds, model);
        if (frustumCull(wb)) { ++stats.entitiesCulled; continue; }

        Ref<Material> mat = cache.material(mr->material);
        const Texture* tex = nullptr;
        if (!mat->map.empty()) tex = cache.texture(mat->map).get();
        raster.drawMesh(*mesh, model, viewProj, *mat, tex);
        ++stats.entitiesDrawn;
    }

    // 2D sprites (camera-facing XY quads).
    for (Entity e : scene.registry.allEntities()) {
        auto* sr = scene.registry.get<SpriteRenderer>(e);
        if (!sr) continue;
        Mat4 model = scene.worldMatrix(e) * Mat4::scaling({sr->size.x, sr->size.y, 1});
        Material sm;
        sm.unlit = true;
        sm.albedo = sr->color;
        Ref<Texture> tex = sr->texture.empty() ? nullptr : cache.texture(sr->texture);
        raster.drawMesh(*spriteQuad(), model, viewProj, sm, tex.get());
        ++stats.entitiesDrawn;
    }

    // Particles as camera-facing billboards.
    Vec3 camRight{view.m[0], view.m[1], view.m[2]};
    Vec3 camUp{view.m[4], view.m[5], view.m[6]};
    std::vector<Billboard> billboards;
    for (Entity e : scene.registry.allEntities()) {
        auto* pe = scene.registry.get<ParticleEmitterComp>(e);
        if (!pe) continue;
        for (const Particle& p : pe->particles) {
            Billboard b;
            b.center = p.position;
            b.size = p.size;
            b.color = p.color;
            billboards.push_back(b);
        }
    }
    stats.particles = (int)billboards.size();
    raster.drawBillboards(billboards, viewProj, camRight, camUp);

    // Debug overlay (lines + world-anchored text).
    for (const DebugDraw::Line& l : debug.lines)
        raster.drawLine3D(l.a, l.b, l.color, viewProj);
    for (const DebugDraw::Text3D& t : debug.texts) {
        Vec2 sp;
        if (project(t.pos, sp))
            TextDraw::draw(frame, sp.x, sp.y, t.text, t.size, t.color);
    }

    stats.drawCalls = raster.drawCalls;
    stats.triangles = raster.triangles;
    stats.cpuMs = (nowMicros() - t0) / 1000.0f;
    return frame;
}

bool Renderer::project(const Vec3& world, Vec2& screen) const {
    Vec4 c = viewProj.multiply({world.x, world.y, world.z, 1});
    if (c.w <= 0.01f) return false;
    float nx = c.x / c.w, ny = c.y / c.w;
    screen = {(nx * .5f + .5f) * width, (1 - (ny * .5f + .5f)) * height};
    return true;
}

} // namespace xem
