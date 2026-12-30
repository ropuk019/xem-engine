#include "render/RenderAssets.h"
#include "core/Fs.h"
#include "core/Log.h"

#include <cstdint>

namespace xem {

// ---------------------------------------------------------------------------
// Mesh
// ---------------------------------------------------------------------------
void Mesh::computeBounds() {
    bounds = AABB();
    if (positions.empty()) return;
    Vec3 mn = positions[0], mx = positions[0];
    for (const Vec3& p : positions) {
        mn = {std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z)};
        mx = {std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z)};
    }
    bounds = AABB(mn, mx);
}

void Mesh::computeNormals() {
    normals.assign(positions.size(), Vec3{0, 0, 0});
    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        u32 a = indices[i], b = indices[i + 1], c = indices[i + 2];
        if (a >= positions.size() || b >= positions.size() || c >= positions.size()) continue;
        Vec3 n = Vec3::cross(positions[b] - positions[a], positions[c] - positions[a]);
        normals[a] = normals[a] + n;
        normals[b] = normals[b] + n;
        normals[c] = normals[c] + n;
    }
    for (Vec3& n : normals) n = n.normalized();
}

static void addQuad(Mesh& m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 n) {
    u32 base = (u32)m.positions.size();
    Vec3 ps[4] = {a, b, c, d};
    Vec2 uv[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (int i = 0; i < 4; ++i) {
        m.positions.push_back(ps[i]);
        m.normals.push_back(n);
        m.uvs.push_back(uv[i]);
    }
    m.indices.push_back(base); m.indices.push_back(base + 1); m.indices.push_back(base + 2);
    m.indices.push_back(base); m.indices.push_back(base + 2); m.indices.push_back(base + 3);
}

static Ref<Mesh> makeCube() {
    auto m = std::make_shared<Mesh>();
    addQuad(*m, {-.5f,.5f,-.5f}, {.5f,.5f,-.5f}, {.5f,.5f,.5f}, {-.5f,.5f,.5f}, {0,1,0});
    addQuad(*m, {-.5f,-.5f,.5f}, {.5f,-.5f,.5f}, {.5f,-.5f,-.5f}, {-.5f,-.5f,-.5f}, {0,-1,0});
    addQuad(*m, {-.5f,-.5f,.5f}, {.5f,-.5f,.5f}, {.5f,.5f,.5f}, {-.5f,.5f,.5f}, {0,0,1});
    addQuad(*m, {.5f,-.5f,-.5f}, {-.5f,-.5f,-.5f}, {-.5f,.5f,-.5f}, {.5f,.5f,-.5f}, {0,0,-1});
    addQuad(*m, {.5f,-.5f,.5f}, {.5f,-.5f,-.5f}, {.5f,.5f,-.5f}, {.5f,.5f,.5f}, {1,0,0});
    addQuad(*m, {-.5f,-.5f,-.5f}, {-.5f,-.5f,.5f}, {-.5f,.5f,.5f}, {-.5f,.5f,-.5f}, {-1,0,0});
    m->computeBounds();
    return m;
}

static Ref<Mesh> makePlane() {
    auto m = std::make_shared<Mesh>();
    addQuad(*m, {-.5f,0,-.5f}, {.5f,0,-.5f}, {.5f,0,.5f}, {-.5f,0,.5f}, {0,1,0});
    m->computeBounds();
    return m;
}

static Ref<Mesh> makeSphere() {
    auto m = std::make_shared<Mesh>();
    const int lon = 18, lat = 12;
    const float r = 0.5f;
    for (int y = 0; y <= lat; ++y) {
        float theta = (float)y / lat * PI;
        float py = std::cos(theta) * r;
        float rr = std::sin(theta) * r;
        for (int x = 0; x <= lon; ++x) {
            float phi = (float)x / lon * TWO_PI;
            Vec3 p{std::cos(phi) * rr, py, std::sin(phi) * rr};
            m->positions.push_back(p);
            m->normals.push_back(p.normalized());
            m->uvs.push_back({(float)x / lon, 1.f - (float)y / lat});
        }
    }
    int row = lon + 1;
    for (int y = 0; y < lat; ++y)
        for (int x = 0; x < lon; ++x) {
            u32 a = y * row + x, b = a + 1, c = a + row, d = c + 1;
            m->indices.push_back(a); m->indices.push_back(c); m->indices.push_back(b);
            m->indices.push_back(b); m->indices.push_back(c); m->indices.push_back(d);
        }
    m->computeBounds();
    return m;
}

static Ref<Mesh> makeCylinder() {
    auto m = std::make_shared<Mesh>();
    const int seg = 18;
    const float r = .5f, hh = .5f;
    // Side
    u32 sideStart = 0;
    for (int i = 0; i <= seg; ++i) {
        float a = (float)i / seg * TWO_PI;
        float cx = std::cos(a) * r, sz = std::sin(a) * r;
        Vec3 n{std::cos(a), 0, std::sin(a)};
        m->positions.push_back({cx, -hh, sz}); m->normals.push_back(n); m->uvs.push_back({(float)i/seg, 0});
        m->positions.push_back({cx, hh, sz});  m->normals.push_back(n); m->uvs.push_back({(float)i/seg, 1});
    }
    for (int i = 0; i < seg; ++i) {
        u32 b0 = sideStart + i * 2, t0 = b0 + 1, b1 = b0 + 2, t1 = b0 + 3;
        m->indices.push_back(b0); m->indices.push_back(t0); m->indices.push_back(b1);
        m->indices.push_back(b1); m->indices.push_back(t0); m->indices.push_back(t1);
    }
    // Caps
    auto cap = [&](float y, Vec3 n) {
        u32 center = (u32)m->positions.size();
        m->positions.push_back({0, y, 0}); m->normals.push_back(n); m->uvs.push_back({.5f,.5f});
        u32 ringStart = (u32)m->positions.size();
        for (int i = 0; i <= seg; ++i) {
            float a = (float)i / seg * TWO_PI;
            m->positions.push_back({std::cos(a)*r, y, std::sin(a)*r});
            m->normals.push_back(n);
            m->uvs.push_back({.5f + std::cos(a)*.5f, .5f + std::sin(a)*.5f});
        }
        for (int i = 0; i < seg; ++i) {
            if (y > 0) { m->indices.push_back(center); m->indices.push_back(ringStart+i+1); m->indices.push_back(ringStart+i); }
            else       { m->indices.push_back(center); m->indices.push_back(ringStart+i); m->indices.push_back(ringStart+i+1); }
        }
    };
    cap(hh, {0,1,0});
    cap(-hh, {0,-1,0});
    m->computeBounds();
    return m;
}

static Ref<Mesh> makeCone() {
    auto m = std::make_shared<Mesh>();
    const int seg = 18;
    const float r = .5f, hh = .5f;
    u32 apex = 0;
    m->positions.push_back({0, hh, 0}); m->normals.push_back({0,1,0}); m->uvs.push_back({.5f,1});
    u32 ringStart = 1;
    for (int i = 0; i <= seg; ++i) {
        float a = (float)i / seg * TWO_PI;
        Vec3 p{std::cos(a)*r, -hh, std::sin(a)*r};
        m->positions.push_back(p);
        Vec3 n{std::cos(a), .5f, std::sin(a)};
        m->normals.push_back(n.normalized());
        m->uvs.push_back({(float)i/seg, 0});
    }
    for (int i = 0; i < seg; ++i) {
        m->indices.push_back(apex);
        m->indices.push_back(ringStart + i);
        m->indices.push_back(ringStart + i + 1);
    }
    // Base cap
    u32 center = (u32)m->positions.size();
    m->positions.push_back({0,-hh,0}); m->normals.push_back({0,-1,0}); m->uvs.push_back({.5f,.5f});
    u32 baseStart = (u32)m->positions.size();
    for (int i = 0; i <= seg; ++i) {
        float a = (float)i / seg * TWO_PI;
        m->positions.push_back({std::cos(a)*r, -hh, std::sin(a)*r});
        m->normals.push_back({0,-1,0});
        m->uvs.push_back({.5f+std::cos(a)*.5f, .5f+std::sin(a)*.5f});
    }
    for (int i = 0; i < seg; ++i) {
        m->indices.push_back(center);
        m->indices.push_back(baseStart + i + 1);
        m->indices.push_back(baseStart + i);
    }
    m->computeBounds();
    return m;
}

static Ref<Mesh> makeCapsule() {
    auto m = std::make_shared<Mesh>();
    const int seg = 16, rings = 10;
    const float r = .35f, cylHalf = .35f; // total height ~1.4
    // Profile from bottom pole to top pole: bottom cap, cylinder, top cap.
    std::vector<std::pair<float,float>> profile; // y, radius
    profile.push_back({-(cylHalf + r), 0});
    for (int i = 1; i <= 4; ++i) {
        float a = -PI/2 + (float)i / 4 * (PI/2);
        profile.push_back({-cylHalf + std::sin(a) * r, std::cos(a) * r});
    }
    profile.push_back({cylHalf, r});
    for (int i = 1; i <= 4; ++i) {
        float a = (float)i / 4 * (PI/2);
        profile.push_back({cylHalf + std::sin(a) * r, std::cos(a) * r});
    }
    profile.push_back({cylHalf + r, 0});

    for (size_t j = 0; j < profile.size(); ++j) {
        float y = profile[j].first, rr = profile[j].second;
        for (int i = 0; i <= seg; ++i) {
            float a = (float)i / seg * TWO_PI;
            Vec3 p{std::cos(a)*rr, y, std::sin(a)*rr};
            m->positions.push_back(p);
            m->normals.push_back(Vec3{p.x, y > cylHalf ? (y-cylHalf) : (y < -cylHalf ? (y+cylHalf) : 0), p.z}.normalized());
            m->uvs.push_back({(float)i/seg, (float)j/(profile.size()-1)});
        }
    }
    int row = seg + 1;
    for (size_t j = 0; j + 1 < profile.size(); ++j)
        for (int i = 0; i < seg; ++i) {
            u32 a = (u32)(j*row+i), b = a+1, c = a+row, d = c+1;
            m->indices.push_back(a); m->indices.push_back(c); m->indices.push_back(b);
            m->indices.push_back(b); m->indices.push_back(c); m->indices.push_back(d);
        }
    m->computeBounds();
    return m;
}

Ref<Mesh> RenderCache::buildPrimitive(const std::string& name) {
    if (name == "cube") return makeCube();
    if (name == "plane" || name == "quad") return makePlane();
    if (name == "sphere") return makeSphere();
    if (name == "cylinder") return makeCylinder();
    if (name == "cone") return makeCone();
    if (name == "capsule") return makeCapsule();
    return nullptr;
}

// ---------------------------------------------------------------------------
// Textures / materials
// ---------------------------------------------------------------------------
Texture Texture::fromImage(const Image& img) {
    Texture t;
    t.w = img.w; t.h = img.h;
    t.rgba = img.px;
    return t;
}

Vec4 Texture::sample(float u, float v) const {
    if (w <= 0 || h <= 0) return {1, 1, 1, 1};
    if (repeat) {
        u = u - std::floor(u);
        v = v - std::floor(v);
    } else {
        u = clampv(u, 0.f, 1.f);
        v = clampv(v, 0.f, 1.f);
    }
    float fx = u * w - 0.5f, fy = v * h - 0.5f;
    int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
    float tx = fx - x0, ty = fy - y0;
    auto texel = [&](int x, int y) -> Vec4 {
        if (repeat) {
            x = ((x % w) + w) % w;
            y = ((y % h) + h) % h;
        } else {
            x = clampv(x, 0, w - 1); y = clampv(y, 0, h - 1);
        }
        size_t i = ((size_t)y * w + x) * 4;
        return {rgba[i]/255.f, rgba[i+1]/255.f, rgba[i+2]/255.f, rgba[i+3]/255.f};
    };
    Vec4 a = texel(x0, y0), b = texel(x0+1, y0), c = texel(x0, y0+1), d = texel(x0+1, y0+1);
    Vec3 top = Vec3::lerp(a.xyz(), b.xyz(), tx);
    Vec3 bot = Vec3::lerp(c.xyz(), d.xyz(), tx);
    Vec3 rgb = Vec3::lerp(top, bot, ty);
    float alpha = lerpf(lerpf(a.w, b.w, tx), lerpf(c.w, d.w, tx), ty);
    return {rgb.x, rgb.y, rgb.z, alpha};
}

Ref<Texture> RenderCache::proceduralTexture(const std::string& kind) {
    auto it = textures.find("proc:" + kind);
    if (it != textures.end()) return it->second;

    Ref<Texture> tex;
    Image img;
    if (kind == "white") {
        img.resize(4, 4); img.clear(255, 255, 255, 255);
    } else if (kind == "checker") {
        img.resize(64, 64);
        for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
            bool on = ((x / 8) + (y / 8)) % 2 == 0;
            img.setPixel(x, y, on ? Vec4{.85f,.85f,.88f,1} : Vec4{.25f,.25f,.3f,1});
        }
    } else if (kind == "grid") {
        img.resize(128, 128); img.clear(38, 42, 54, 255);
        for (int i = 0; i <= 128; i += 16) {
            img.drawLine2D(i, 0, i, 127, {.5f,.55f,.7f,1});
            img.drawLine2D(0, i, 127, i, {.5f,.55f,.7f,1});
        }
    } else if (kind == "ground") {
        img.resize(256, 256);
        Rng rng(4242);
        for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) {
            float n = rng.nextFloat();
            float patch = ValueNoise(7).fbm(x * 0.03f, y * 0.03f, 3);
            Vec3 grass{0.20f + n*0.05f, 0.42f + n*0.08f, 0.16f + n*0.04f};
            Vec3 dirt{0.42f, 0.32f, 0.20f};
            Vec3 col = Vec3::lerp(grass, dirt, smoothstep(0.55f, 0.8f, patch));
            img.setPixel(x, y, {col.x, col.y, col.z, 1});
        }
    } else if (kind == "crate") {
        img.resize(128, 128);
        img.clear(150, 100, 55, 255);
        for (int i = 0; i < 128; ++i) {
            img.drawLine2D(0, i, 127, i, {0.55f + (i%7)*0.01f, 0.38f, 0.2f, 1});
        }
        img.strokeRect(4, 4, 123, 123, {0.25f, 0.15f, 0.07f, 1}, 8);
        img.drawLine2D(8, 8, 120, 120, {0.3f, 0.18f, 0.08f, 1}, 6);
        img.drawLine2D(120, 8, 8, 120, {0.3f, 0.18f, 0.08f, 1}, 6);
    } else if (kind == "missing") {
        img.resize(32, 32);
        for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
            bool on = ((x/8)+(y/8)) % 2 == 0;
            img.setPixel(x, y, on ? Vec4{1,0,1,1} : Vec4{0,0,0,1});
        }
    } else {
        img.resize(4, 4); img.clear(255, 255, 255, 255);
    }
    tex = std::make_shared<Texture>(Texture::fromImage(img));
    textures["proc:" + kind] = tex;
    return tex;
}

Ref<Texture> RenderCache::loadTextureAsset(const std::string& name) {
    // Direct file?
    std::vector<std::string> candidates;
    if (fs::extension(name).size() > 0) candidates.push_back(fs::join(assetRoot, name));
    else {
        for (const char* ext : {".png", ".jpg", ".jpeg", ".bmp", ".tga"})
            candidates.push_back(fs::join(assetRoot, name + ext));
    }
    for (const std::string& path : candidates) {
        if (!fs::isFile(path)) continue;
        auto img = Image::load(path);
        if (!img) { loadErrors.push_back(img.error.message); continue; }
        auto tex = std::make_shared<Texture>(Texture::fromImage(img.value));
        return tex;
    }
    return nullptr;
}

Ref<Material> RenderCache::loadMaterialAsset(const std::string& name) {
    std::string path = fs::join3(assetRoot, "materials", name + ".json");
    if (!fs::isFile(path)) path = fs::join(assetRoot, name + ".json");
    auto text = fs::readText(path);
    if (!text) return nullptr;
    auto j = JVal::parse(text.value);
    if (!j) { loadErrors.push_back("Material " + name + ": " + j.error.message); return nullptr; }
    auto mat = std::make_shared<Material>();
    mat->name = name;
    if (auto* a = j.value.find("albedo"); a && a->isArray() && a->a.size() >= 3)
        mat->albedo = {a->a[0].asFloat(), a->a[1].asFloat(), a->a[2].asFloat(),
                       a->a.size() > 3 ? a->a[3].asFloat(1) : 1.f};
    if (auto* e = j.value.find("emissive"); e && e->isArray() && e->a.size() >= 3)
        mat->emissive = {e->a[0].asFloat(), e->a[1].asFloat(), e->a[2].asFloat()};
    if (auto* r = j.value.find("roughness")) mat->roughness = r->asFloat(.85f);
    if (auto* u = j.value.find("unlit")) mat->unlit = u->asBool();
    if (auto* m = j.value.find("map")) mat->map = m->asString();
    return mat;
}

Ref<Mesh> RenderCache::loadMeshAsset(const std::string& name) {
    std::vector<std::string> candidates;
    std::string ext = fs::extension(name);
    if (ext == ".xemmesh" || ext == ".gltf" || ext == ".glb") {
        candidates.push_back(fs::join(assetRoot, name));
    } else if (!ext.empty()) {
        candidates.push_back(fs::join(assetRoot, name));
    } else {
        candidates.push_back(fs::join(assetRoot, name + ".xemmesh"));
        candidates.push_back(fs::join3(assetRoot, "meshes", name + ".xemmesh"));
        candidates.push_back(fs::join(assetRoot, name + ".gltf"));
        candidates.push_back(fs::join(assetRoot, name + ".glb"));
    }
    for (const std::string& path : candidates) {
        if (!fs::isFile(path)) continue;
        Result<Mesh> r = (fs::extension(path) == ".xemmesh") ? loadXemMesh(path) : loadGltfMesh(path);
        if (!r) { loadErrors.push_back(r.error.message); continue; }
        return std::make_shared<Mesh>(std::move(r.value));
    }
    return nullptr;
}

void RenderCache::setAssetRoot(const std::string& dir) {
    assetRoot = dir;
}

void RenderCache::clear() {
    meshes.clear();
    textures.clear();
    materials.clear();
    loadErrors.clear();
}

Ref<Mesh> RenderCache::mesh(const std::string& nameIn) {
    std::string name = nameIn.empty() ? "cube" : nameIn;
    auto it = meshes.find(name);
    if (it != meshes.end()) return it->second;

    Ref<Mesh> m = buildPrimitive(name);
    if (!m) m = loadMeshAsset(name);
    if (!m) {
        if (std::find(loadErrors.begin(), loadErrors.end(), "missing-mesh:" + name) == loadErrors.end())
            loadErrors.push_back("missing-mesh:" + name);
        m = buildPrimitive("cube"); // visible fallback
    }
    meshes[name] = m;
    return m;
}

Ref<Texture> RenderCache::texture(const std::string& nameIn) {
    std::string name = nameIn;
    if (name.empty()) return proceduralTexture("white");
    auto it = textures.find(name);
    if (it != textures.end()) return it->second;

    Ref<Texture> t = loadTextureAsset(name);
    if (!t) {
        // Maybe a procedural name (ground, crate, checker, ...).
        static const char* procNames[] = {"white", "checker", "grid", "ground", "crate", "missing"};
        bool isProc = name.rfind("proc:", 0) == 0;
        for (const char* p : procNames) if (name == p) isProc = true;
        if (isProc) t = proceduralTexture(name.rfind("proc:", 0) == 0 ? name.substr(5) : name);
        else t = proceduralTexture("missing");
    }
    textures[name] = t;
    return t;
}

Ref<Material> RenderCache::material(const std::string& nameIn) {
    std::string name = nameIn.empty() ? "default" : nameIn;
    auto it = materials.find(name);
    if (it != materials.end()) return it->second;

    Ref<Material> m = loadMaterialAsset(name);
    if (!m) {
        m = std::make_shared<Material>();
        m->name = name;
        // A few friendly built-in colors by name.
        static const std::unordered_map<std::string, Vec4> named = {
            {"default", {.82f,.83f,.88f,1}}, {"red", {.8f,.2f,.18f,1}},
            {"green", {.25f,.7f,.3f,1}}, {"blue", {.25f,.45f,.9f,1}},
            {"yellow", {.95f,.8f,.2f,1}}, {"orange", {.95f,.55f,.15f,1}},
            {"purple", {.55f,.3f,.8f,1}}, {"cyan", {.2f,.8f,.85f,1}},
            {"white", {.95f,.95f,.95f,1}}, {"black", {.08f,.08f,.1f,1}},
            {"skin", {.92f,.74f,.6f,1}}, {"wood", {.55f,.36f,.2f,1}},
            {"enemy", {.75f,.18f,.22f,1}}, {"player", {.2f,.55f,.9f,1}},
            {"ground", {.35f,.55f,.25f,1}}, {"stone", {.5f,.52f,.58f,1}},
            {"gold", {1.f,.82f,.25f,1}},
        };
        auto c = named.find(name);
        if (c != named.end()) m->albedo = c->second;
    }
    materials[name] = m;
    return m;
}

// ---------------------------------------------------------------------------
// .xemmesh JSON
// ---------------------------------------------------------------------------
Result<Mesh> loadXemMesh(const std::string& path) {
    auto text = fs::readText(path);
    if (!text) return Result<Mesh>::Fail("MESH_NOT_FOUND", text.error.message);
    auto j = JVal::parse(text.value);
    if (!j) return Result<Mesh>::Fail("MESH_INVALID", j.error.message);
    const JVal& root = j.value;
    Mesh m;
    auto readVec3 = [&](const char* key, std::vector<Vec3>& out) {
        const JVal* a = root.find(key);
        if (!a || !a->isArray()) return;
        for (size_t i = 0; i + 2 < a->a.size(); i += 3)
            out.push_back({a->a[i].asFloat(), a->a[i+1].asFloat(), a->a[i+2].asFloat()});
    };
    readVec3("positions", m.positions);
    readVec3("normals", m.normals);
    if (const JVal* uv = root.find("uvs"); uv && uv->isArray())
        for (size_t i = 0; i + 1 < uv->a.size(); i += 2)
            m.uvs.push_back({uv->a[i].asFloat(), uv->a[i+1].asFloat()});
    if (const JVal* idx = root.find("indices"); idx && idx->isArray())
        for (const JVal& v : idx->a) m.indices.push_back((u32)v.asInt());
    if (m.positions.empty() || m.indices.empty())
        return Result<Mesh>::Fail("MESH_INVALID", "xemmesh missing positions/indices: " + path);
    if (m.normals.size() != m.positions.size()) m.computeNormals();
    m.computeBounds();
    return Result<Mesh>::Ok(std::move(m));
}

// ---------------------------------------------------------------------------
// glTF 2.0 (.gltf + .bin, and .glb) geometry import
// ---------------------------------------------------------------------------
static std::vector<u8> base64Decode(const std::string& s) {
    static const int T[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51};
    std::vector<u8> out;
    int val = 0, bits = 0;
    for (char c : s) {
        int d = T[(u8)c];
        if (d < 0) continue;
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back((u8)((val >> bits) & 0xFF)); }
    }
    return out;
}

struct GltfData {
    JVal json;
    std::vector<std::vector<u8>> buffers;
};

static Result<GltfData> loadGltfData(const std::string& path) {
    GltfData g;
    std::string ext = fs::extension(path);
    if (ext == ".glb") {
        auto bytesR = fs::readBinary(path);
        if (!bytesR) return Result<GltfData>::Fail("GLTF_READ", bytesR.error.message);
        const auto& b = bytesR.value;
        if (b.size() < 20 || b[0] != 'g' || b[1] != 'l' || b[2] != 'T' || b[3] != 'F')
            return Result<GltfData>::Fail("GLTF_INVALID", "Bad GLB magic.");
        u32 jsonLen = *(const u32*)(b.data() + 12);
        u32 jsonType = *(const u32*)(b.data() + 16);
        if (jsonType != 0x4E4F534A || 20 + jsonLen > b.size())
            return Result<GltfData>::Fail("GLTF_INVALID", "Bad GLB JSON chunk.");
        std::string jsonText((const char*)b.data() + 20, jsonLen);
        auto j = JVal::parse(jsonText);
        if (!j) return Result<GltfData>::Fail("GLTF_INVALID", j.error.message);
        g.json = std::move(j.value);
        size_t off = 20 + jsonLen;
        if (off + 8 <= b.size()) {
            u32 binLen = *(const u32*)(b.data() + off);
            u32 binType = *(const u32*)(b.data() + off + 4);
            if (binType == 0x004E4942 && off + 8 + binLen <= b.size()) {
                std::vector<u8> bin(b.begin() + off + 8, b.begin() + off + 8 + binLen);
                g.buffers.push_back(std::move(bin));
            }
        }
        return Result<GltfData>::Ok(std::move(g));
    }

    auto text = fs::readText(path);
    if (!text) return Result<GltfData>::Fail("GLTF_NOT_FOUND", text.error.message);
    auto j = JVal::parse(text.value);
    if (!j) return Result<GltfData>::Fail("GLTF_INVALID", j.error.message);
    g.json = std::move(j.value);

    const JVal* bufs = g.json.find("buffers");
    if (bufs) {
        std::string dir = fs::dirName(path);
        for (const JVal& bdef : bufs->a) {
            std::vector<u8> data;
            std::string uri = bdef.find("uri") ? bdef.find("uri")->asString() : "";
            if (uri.rfind("data:", 0) == 0) {
                size_t comma = uri.find(',');
                if (comma != std::string::npos) data = base64Decode(uri.substr(comma + 1));
            } else if (!uri.empty()) {
                auto br = fs::readBinary(fs::join(dir, uri));
                if (br) data = std::move(br.value);
            }
            g.buffers.push_back(std::move(data));
        }
    }
    return Result<GltfData>::Ok(std::move(g));
}

struct AccessorView {
    const u8* data = nullptr;
    int componentType = 5126;
    int count = 0;
    int components = 1;
    size_t stride = 0;
};

static AccessorView resolveAccessor(const GltfData& g, int accessorIndex) {
    AccessorView av;
    const JVal* accs = g.json.find("accessors");
    if (!accs || accessorIndex < 0 || accessorIndex >= (int)accs->a.size()) return av;
    const JVal& acc = accs->a[accessorIndex];
    av.componentType = acc.find("componentType")->asInt(5126);
    av.count = acc.find("count")->asInt();
    const std::string type = acc.find("type") ? acc.find("type")->asString() : "SCALAR";
    av.components = type == "SCALAR" ? 1 : type == "VEC2" ? 2 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : 1;

    int bvIndex = acc.find("bufferView") ? acc.find("bufferView")->asInt(-1) : -1;
    size_t accOffset = acc.find("byteOffset") ? (size_t)acc.find("byteOffset")->asInt() : 0;
    if (bvIndex < 0) return av;
    const JVal* views = g.json.find("bufferViews");
    if (!views || bvIndex >= (int)views->a.size()) return av;
    const JVal& bv = views->a[bvIndex];
    int bufIndex = bv.find("buffer") ? bv.find("buffer")->asInt(0) : 0;
    size_t bvOffset = bv.find("byteOffset") ? (size_t)bv.find("byteOffset")->asInt() : 0;
    size_t bvStride = bv.find("byteStride") ? (size_t)bv.find("byteStride")->asInt() : 0;
    if (bufIndex >= (int)g.buffers.size()) return av;
    const auto& buf = g.buffers[bufIndex];
    size_t start = bvOffset + accOffset;
    if (start >= buf.size()) return av;
    av.data = buf.data() + start;
    int compSize = av.componentType == 5126 ? 4 : av.componentType == 5125 ? 4 :
                   av.componentType == 5123 || av.componentType == 5122 ? 2 : 1;
    av.stride = bvStride ? bvStride : (size_t)compSize * av.components;
    return av;
}

static float readComponentFloat(const u8* p, int componentType) {
    switch (componentType) {
        case 5126: return *(const float*)p;
        case 5123: return *(const u16*)p;
        case 5125: return (float)*(const u32*)p;
        case 5121: return *p / 255.f;
        case 5122: return *(const int16_t*)p / 32767.f;
        case 5120: return *(const int8_t*)p / 127.f;
    }
    return 0;
}

static u32 readIndex(const u8* p, int componentType) {
    switch (componentType) {
        case 5123: return *(const u16*)p;
        case 5125: return *(const u32*)p;
        case 5121: return *p;
    }
    return 0;
}

Result<Mesh> loadGltfMesh(const std::string& path) {
    auto gd = loadGltfData(path);
    if (!gd) return Result<Mesh>::Fail(gd.error.code, gd.error.message);
    const GltfData& g = gd.value;

    Mesh out;
    const JVal* meshes = g.json.find("meshes");
    if (!meshes || meshes->a.empty())
        return Result<Mesh>::Fail("GLTF_INVALID", "glTF has no meshes: " + path);

    for (const JVal& meshDef : meshes->a) {
        const JVal* prims = meshDef.find("primitives");
        if (!prims) continue;
        for (const JVal& prim : prims->a) {
            const JVal* attrs = prim.find("attributes");
            if (!attrs) continue;
            int posAcc = attrs->find("POSITION") ? attrs->find("POSITION")->asInt(-1) : -1;
            if (posAcc < 0) continue;
            AccessorView pos = resolveAccessor(g, posAcc);
            AccessorView nrm, uv;
            if (const JVal* n = attrs->find("NORMAL")) nrm = resolveAccessor(g, n->asInt());
            if (const JVal* t = attrs->find("TEXCOORD_0")) uv = resolveAccessor(g, t->asInt());

            u32 base = (u32)out.positions.size();
            for (int i = 0; i < pos.count; ++i) {
                const u8* pp = pos.data + (size_t)i * pos.stride;
                out.positions.push_back({readComponentFloat(pp, pos.componentType),
                                         readComponentFloat(pp + 4, pos.componentType),
                                         readComponentFloat(pp + 8, pos.componentType)});
                if (nrm.data) {
                    const u8* np = nrm.data + (size_t)i * nrm.stride;
                    out.normals.push_back({readComponentFloat(np, nrm.componentType),
                                          readComponentFloat(np + 4, nrm.componentType),
                                          readComponentFloat(np + 8, nrm.componentType)});
                }
                if (uv.data) {
                    const u8* up = uv.data + (size_t)i * uv.stride;
                    out.uvs.push_back({readComponentFloat(up, uv.componentType),
                                      readComponentFloat(up + 4, uv.componentType)});
                } else out.uvs.push_back({0, 0});
            }
            if (out.normals.size() != out.positions.size()) out.normals.resize(out.positions.size(), {0,1,0});

            int idxAcc = prim.find("indices") ? prim.find("indices")->asInt(-1) : -1;
            if (idxAcc >= 0) {
                AccessorView iv = resolveAccessor(g, idxAcc);
                for (int i = 0; i < iv.count; ++i) {
                    const u8* ip = iv.data + (size_t)i * iv.stride;
                    out.indices.push_back(base + readIndex(ip, iv.componentType));
                }
            } else {
                for (int i = 0; i < pos.count; ++i) out.indices.push_back(base + i);
            }
        }
    }

    if (out.positions.empty() || out.indices.empty())
        return Result<Mesh>::Fail("GLTF_INVALID", "No triangle geometry found in " + path);
    if (out.normals.size() != out.positions.size()) out.computeNormals();
    out.computeBounds();
    return Result<Mesh>::Ok(std::move(out));
}

} // namespace xem
