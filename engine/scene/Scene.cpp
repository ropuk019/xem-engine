#include "scene/Scene.h"
#include "core/Fs.h"
#include "core/Log.h"

namespace xem {

Scene::Scene() {
    ComponentRegistry::instance().registerBuiltins();
    settings = JVal::object();
    settings.set("gravity", jArr({JVal(0), JVal(-14.0), JVal(0)}));
    settings.set("ambient", jArr({JVal(0.30), JVal(0.32), JVal(0.40)}));
    JVal fog = JVal::object();
    fog.set("enabled", true);
    fog.set("color", jArr({JVal(0.62), JVal(0.70), JVal(0.82)}));
    fog.set("start", 35.0);
    fog.set("end", 110.0);
    settings.set("fog", std::move(fog));
}

Entity Scene::createEntity(const std::string& name) {
    Entity e = registry.create();
    registry.add<Transform>(e);
    registry.add<HierarchyComp>(e);
    if (!name.empty()) registry.setName(e, name);
    return e;
}

void Scene::destroyEntity(Entity e, bool recursive) {
    if (!registry.alive(e)) return;
    HierarchyComp* h = registry.get<HierarchyComp>(e);

    if (recursive && h) {
        std::vector<Entity> children = h->children;
        for (Entity c : children) destroyEntity(c, true);
    }

    // Unlink from parent.
    if (h && h->parent.valid()) {
        if (auto* ph = registry.get<HierarchyComp>(h->parent)) {
            auto& sib = ph->children;
            sib.erase(std::remove(sib.begin(), sib.end(), e), sib.end());
        }
    }
    registry.destroy(e);
    worldMatrices.erase(e.id);
    worldPositions.erase(e.id);
}

void Scene::setParent(Entity child, Entity parent) {
    if (!registry.alive(child)) return;
    if (parent.valid() && !registry.alive(parent)) parent = INVALID_ENTITY;
    if (child == parent) return;

    auto* ch = registry.get<HierarchyComp>(child);
    if (!ch) ch = &registry.add<HierarchyComp>(child);

    if (ch->parent.valid() && ch->parent != parent) {
        if (auto* old = registry.get<HierarchyComp>(ch->parent)) {
            auto& v = old->children;
            v.erase(std::remove(v.begin(), v.end(), child), v.end());
        }
    }
    ch->parent = parent;
    if (parent.valid()) {
        auto* ph = registry.get<HierarchyComp>(parent);
        if (!ph) ph = &registry.add<HierarchyComp>(parent);
        auto& v = ph->children;
        if (std::find(v.begin(), v.end(), child) == v.end()) v.push_back(child);
    }
}

Entity Scene::resolveEntity(const std::string& handleOrName) const {
    if (handleOrName.empty()) return INVALID_ENTITY;
    // Exact name first (names are unique in authoring).
    Entity byName = registry.findByName(handleOrName);
    if (byName.valid()) return byName;
    // Handle / numeric id.
    Entity h = entityFromHandle(handleOrName);
    if (h.valid() && registry.alive(h)) return h;
    return INVALID_ENTITY;
}

void Scene::computeTransform(Entity e, const Mat4& parentWorld) {
    auto* t = registry.get<Transform>(e);
    Mat4 local = t ? Mat4::TRS(t->position, t->rotation, t->scale) : Mat4::identity();
    Mat4 world = parentWorld * local;
    worldMatrices[e.id] = world;
    worldPositions[e.id] = {world.m[3], world.m[7], world.m[11]};

    auto* h = registry.get<HierarchyComp>(e);
    if (h)
        for (Entity c : h->children)
            if (registry.alive(c)) computeTransform(c, world);
}

void Scene::updateTransforms() {
    worldMatrices.clear();
    worldPositions.clear();
    for (Entity e : registry.allEntities()) {
        auto* h = registry.get<HierarchyComp>(e);
        if (!h || !h->parent.valid()) computeTransform(e, Mat4::identity());
    }
}

Mat4 Scene::worldMatrix(Entity e) const {
    auto it = worldMatrices.find(e.id);
    return it == worldMatrices.end() ? Mat4::identity() : it->second;
}

Vec3 Scene::worldPosition(Entity e) const {
    auto it = worldPositions.find(e.id);
    if (it != worldPositions.end()) return it->second;
    if (auto* t = registry.get<Transform>(e)) return t->position;
    return {};
}

JVal Scene::toJson() const {
    const auto& cr = ComponentRegistry::instance();
    JVal root = JVal::object();
    root.set("format", "xem-scene");
    root.set("version", 1);
    root.set("name", name);
    root.set("settings", settings);

    JVal ents = JVal::array();
    for (Entity e : registry.allEntities()) {
        JVal ej = JVal::object();
        ej.set("id", (int)e.id);
        ej.set("name", registry.getName(e));
        JVal comps = JVal::object();
        for (const std::string& typeName : cr.names()) {
            const CompType* ct = cr.get(typeName);
            if (ct && ct->has(registry, e)) {
                comps.set(typeName, ct->toJson(registry, e));
            }
        }
        ej.set("components", std::move(comps));
        ents.push(std::move(ej));
    }
    root.set("entities", std::move(ents));
    return root;
}

Result<void> Scene::loadJson(const JVal& rootIn) {
    const JVal* root = &rootIn;
    if (rootIn.isObject() && rootIn.has("scene") && rootIn.find("scene")->isObject())
        root = rootIn.find("scene");

    if (!root->isObject())
        return Result<void>::Fail("INVALID_SCENE", "Scene JSON must be an object.");

    registry.clear();
    worldMatrices.clear();
    worldPositions.clear();

    name = root->find("name") ? root->find("name")->asString("Untitled") : "Untitled";
    if (const JVal* s = root->find("settings"))
        if (s->isObject()) settings = *s;

    const JVal* ents = root->find("entities");
    if (!ents || !ents->isArray())
        return Result<void>::Fail("INVALID_SCENE", "Scene has no entities array.");

    const auto& cr = ComponentRegistry::instance();

    // First pass: create all entities so forward parent references resolve.
    struct Pending {
        Entity e;
        const JVal* comps;
    };
    std::vector<Pending> pending;
    for (const JVal& ej : ents->a) {
        u32 id = (u32)ej.find("id")->asInt(0);
        std::string ename = ej.find("name") ? ej.find("name")->asString() : "";
        Entity e = id ? registry.createWithId(id) : registry.create();
        if (!ename.empty()) registry.setName(e, ename);
        const JVal* comps = ej.find("components");
        pending.push_back({e, comps});
    }

    // Second pass: apply components.
    for (auto& p : pending) {
        if (!p.comps || !p.comps->isObject()) continue;
        for (const auto& kv : p.comps->o) {
            const std::string& typeName = kv.first;
            if (!cr.has(typeName)) {
                XEM_WARN("scene", "Skipping unknown component '" + typeName + "' on entity " +
                                      std::to_string(p.e.id));
                continue;
            }
            auto r = cr.applyComponentJson(registry, p.e, typeName, kv.second);
            if (!r)
                XEM_WARN("scene", "Failed applying " + typeName + ": " + r.error.message);
        }
    }

    updateTransforms();
    return Result<void>::Ok();
}

Result<void> Scene::saveFile(const std::string& path) {
    updateTransforms();
    std::string text = toJson().dump(2);
    return fs::writeText(path, text);
}

Result<void> Scene::loadFile(const std::string& path) {
    auto text = fs::readText(path);
    if (!text) return Result<void>::Fail(text.error.code, text.error.message);
    auto parsed = JVal::parse(text.value);
    if (!parsed) return Result<void>::Fail(parsed.error.code, parsed.error.message);
    auto r = loadJson(parsed.value);
    if (!r) return r;
    XEM_LOG("scene", "Loaded scene '" + name + "' with " + std::to_string(registry.entityCount()) +
                         " entities from " + path);
    return Result<void>::Ok();
}

Vec3 Scene::gravity() const {
    if (const JVal* g = settings.find("gravity"); g && g->isArray() && g->a.size() >= 3)
        return {g->a[0].asFloat(), g->a[1].asFloat(), g->a[2].asFloat()};
    return {0, -14, 0};
}

Vec3 Scene::ambientColor() const {
    if (const JVal* a = settings.find("ambient"); a && a->isArray() && a->a.size() >= 3)
        return {a->a[0].asFloat(), a->a[1].asFloat(), a->a[2].asFloat()};
    return {0.3f, 0.32f, 0.4f};
}

Entity Scene::primaryCamera() const {
    Entity fallback = INVALID_ENTITY;
    for (Entity e : registry.allEntities()) {
        if (auto* c = registry.get<CameraComp>(e)) {
            if (c->primary) return e;
            if (!fallback.valid()) fallback = e;
        }
    }
    return fallback;
}

} // namespace xem
