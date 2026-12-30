#include "ecs/ComponentRegistry.h"

namespace xem {

static const char* typeName(PropType t) {
    switch (t) {
        case PropType::Float: return "float";
        case PropType::Int: return "int";
        case PropType::Bool: return "bool";
        case PropType::String: return "string";
        case PropType::Vec2: return "vec2";
        case PropType::Vec3: return "vec3";
        case PropType::Vec4: return "vec4";
        case PropType::Enum: return "enum";
        case PropType::IntList: return "int[]";
        case PropType::Vec3List: return "vec3[]";
        case PropType::FloatList: return "float[]";
    }
    return "?";
}

JVal readPropValue(const void* component, const PropDesc& p) {
    const char* base = static_cast<const char*>(component);
    const char* addr = base + p.offset;
    switch (p.type) {
        case PropType::Float: return JVal(*reinterpret_cast<const float*>(addr));
        case PropType::Int: return JVal(*reinterpret_cast<const int*>(addr));
        case PropType::Enum: return JVal(*reinterpret_cast<const int*>(addr));
        case PropType::Bool: return JVal(*reinterpret_cast<const bool*>(addr));
        case PropType::String: return JVal(*reinterpret_cast<const std::string*>(addr));
        case PropType::Vec2: {
            const Vec2* v = reinterpret_cast<const Vec2*>(addr);
            JVal a = JVal::array();
            a.push(v->x); a.push(v->y);
            return a;
        }
        case PropType::Vec3: {
            const Vec3* v = reinterpret_cast<const Vec3*>(addr);
            JVal a = JVal::array();
            a.push(v->x); a.push(v->y); a.push(v->z);
            return a;
        }
        case PropType::Vec4: {
            const Vec4* v = reinterpret_cast<const Vec4*>(addr);
            JVal a = JVal::array();
            a.push(v->x); a.push(v->y); a.push(v->z); a.push(v->w);
            return a;
        }
        case PropType::IntList: {
            const auto* list = reinterpret_cast<const std::vector<int>*>(addr);
            JVal a = JVal::array();
            for (int x : *list) a.push(x);
            return a;
        }
        case PropType::Vec3List: {
            const auto* list = reinterpret_cast<const std::vector<Vec3>*>(addr);
            JVal a = JVal::array();
            for (const Vec3& v : *list) {
                JVal p = JVal::array();
                p.push(v.x); p.push(v.y); p.push(v.z);
                a.push(std::move(p));
            }
            return a;
        }
        case PropType::FloatList: {
            const auto* list = reinterpret_cast<const std::vector<float>*>(addr);
            JVal a = JVal::array();
            for (float x : *list) a.push(x);
            return a;
        }
    }
    return JVal();
}

static bool readVec(const JVal& v, float* out, int n) {
    if (v.isArray() && (int)v.a.size() >= n) {
        for (int i = 0; i < n; ++i) out[i] = v.a[i].asFloat();
        return true;
    }
    if (v.isObject()) {
        const char* keys[4] = {"x", "y", "z", "w"};
        for (int i = 0; i < n; ++i) {
            const JVal* k = v.find(keys[i]);
            if (!k) return false;
            out[i] = k->asFloat();
        }
        return true;
    }
    return false;
}

Result<void> writePropValue(void* component, const PropDesc& p, const JVal& v) {
    char* base = static_cast<char*>(component);
    char* addr = base + p.offset;

    auto typeErr = [&](const char* expected) {
        return Result<void>::Fail("INVALID_PROPERTY_VALUE",
            "Property '" + p.name + "' expects " + expected + ".",
            "Check the component schema via component.registry.");
    };

    switch (p.type) {
        case PropType::Float:
            if (!v.isNumber()) return typeErr("a number");
            *reinterpret_cast<float*>(addr) = v.asFloat();
            break;
        case PropType::Int:
            if (!v.isNumber()) return typeErr("an integer");
            *reinterpret_cast<int*>(addr) = v.asInt();
            break;
        case PropType::Bool:
            if (v.type != JVal::Bool && !v.isNumber()) return typeErr("a boolean");
            *reinterpret_cast<bool*>(addr) = v.asBool();
            break;
        case PropType::String:
            if (!v.isString()) return typeErr("a string");
            *reinterpret_cast<std::string*>(addr) = v.s;
            break;
        case PropType::Enum: {
            int value = -1;
            if (v.isNumber()) value = v.asInt();
            else if (v.isString()) {
                for (int i = 0; i < (int)p.options.size(); ++i)
                    if (p.options[i] == v.s) { value = i; break; }
                if (value < 0)
                    return Result<void>::Fail("INVALID_ENUM",
                        "'" + v.s + "' is not a valid value for " + p.name,
                        "Valid: " + [&] {
                            std::string s;
                            for (auto& o : p.options) { if (!s.empty()) s += ", "; s += o; }
                            return s;
                        }());
            } else return typeErr("an enum name or index");
            *reinterpret_cast<int*>(addr) = value;
            break;
        }
        case PropType::Vec2: {
            float f[2];
            if (!readVec(v, f, 2)) return typeErr("a [x,y] array or {x,y}");
            *reinterpret_cast<Vec2*>(addr) = Vec2{f[0], f[1]};
            break;
        }
        case PropType::Vec3: {
            float f[3];
            if (!readVec(v, f, 3)) return typeErr("a [x,y,z] array or {x,y,z}");
            *reinterpret_cast<Vec3*>(addr) = Vec3{f[0], f[1], f[2]};
            break;
        }
        case PropType::Vec4: {
            float f[4];
            if (!readVec(v, f, 4)) return typeErr("a [x,y,z,w] array");
            *reinterpret_cast<Vec4*>(addr) = Vec4{f[0], f[1], f[2], f[3]};
            break;
        }
        case PropType::IntList: {
            if (!v.isArray()) return typeErr("an array of integers");
            auto* list = reinterpret_cast<std::vector<int>*>(addr);
            list->clear();
            for (const JVal& x : v.a) list->push_back(x.asInt());
            break;
        }
        case PropType::Vec3List: {
            if (!v.isArray()) return typeErr("an array of [x,y,z]");
            auto* list = reinterpret_cast<std::vector<Vec3>*>(addr);
            list->clear();
            for (const JVal& x : v.a) {
                float f[3];
                if (!readVec(x, f, 3)) return typeErr("vec3 entries");
                list->push_back({f[0], f[1], f[2]});
            }
            break;
        }
        case PropType::FloatList: {
            if (!v.isArray()) return typeErr("an array of numbers");
            auto* list = reinterpret_cast<std::vector<float>*>(addr);
            list->clear();
            for (const JVal& x : v.a) list->push_back(x.asFloat());
            break;
        }
    }
    return Result<void>::Ok();
}

static PropDesc enm(const char* name, size_t off, std::vector<std::string> opts,
                    const char* desc = "") {
    PropDesc p(name, PropType::Enum, off, desc);
    p.options = std::move(opts);
    return p;
}

ComponentRegistry& ComponentRegistry::instance() {
    static ComponentRegistry R;
    return R;
}

void ComponentRegistry::registerBuiltins() {
    if (!types.empty()) return;

    reg<Transform>("Transform", "Position, rotation (euler radians) and scale.", {
        XEM_PROP(Transform, position, Vec3, "World/local position"),
        XEM_PROP(Transform, rotation, Vec3, "Euler rotation in radians"),
        XEM_PROP(Transform, scale, Vec3, "Scale per axis"),
    });

    reg<MeshRenderer>("MeshRenderer", "Renders a 3D mesh with a material.", {
        XEM_PROP(MeshRenderer, mesh, String, "Primitive (cube/sphere/plane/cylinder/cone/capsule) or asset mesh name"),
        XEM_PROP(MeshRenderer, material, String, "Material asset name"),
        XEM_PROP(MeshRenderer, visible, Bool, "Visibility toggle"),
        XEM_PROP(MeshRenderer, castShadow, Bool, "Casts directional shadow"),
    });

    reg<SpriteRenderer>("SpriteRenderer", "Renders a 2D sprite in world space.", {
        XEM_PROP(SpriteRenderer, texture, String, "Texture asset name"),
        XEM_PROP(SpriteRenderer, color, Vec4, "Tint RGBA"),
        XEM_PROP(SpriteRenderer, size, Vec2, "World size"),
        XEM_PROP(SpriteRenderer, layer, Int, "Sorting layer (higher on top)"),
        XEM_PROP(SpriteRenderer, flipX, Bool, "Flip horizontally"),
        XEM_PROP(SpriteRenderer, flipY, Bool, "Flip vertically"),
    });

    reg<CameraComp>("Camera", "Camera component (perspective or orthographic).", {
        XEM_PROP(CameraComp, primary, Bool, "Primary camera used for rendering"),
        XEM_PROP(CameraComp, orthographic, Bool, "Orthographic projection"),
        XEM_PROP(CameraComp, fov, Float, "Vertical field of view in degrees"),
        XEM_PROP(CameraComp, orthoSize, Float, "Orthographic half-height"),
        XEM_PROP(CameraComp, nearPlane, Float, "Near clip"),
        XEM_PROP(CameraComp, farPlane, Float, "Far clip"),
        XEM_PROP(CameraComp, priority, Int, "Selection priority"),
    });

    reg<LightComp>("Light", "Directional, point or spot light.", {
        enm("type", offsetof(LightComp, type), {"directional", "point", "spot"}, "Light type"),
        XEM_PROP(LightComp, color, Vec3, "Light color"),
        XEM_PROP(LightComp, intensity, Float, "Intensity multiplier"),
        XEM_PROP(LightComp, range, Float, "Point/spot range"),
        XEM_PROP(LightComp, spotAngle, Float, "Spot cone angle degrees"),
        XEM_PROP(LightComp, castShadow, Bool, "Cast shadow map (directional)"),
    });

    reg<RigidBody>("RigidBody", "Rigid body simulated by the 3D physics world.", {
        enm("bodyType", offsetof(RigidBody, bodyType), {"static", "dynamic", "kinematic"}, "Body type"),
        XEM_PROP(RigidBody, mass, Float, "Mass in kg"),
        XEM_PROP(RigidBody, velocity, Vec3, "Linear velocity"),
        XEM_PROP(RigidBody, angularVelocity, Vec3, "Angular velocity"),
        XEM_PROP(RigidBody, restitution, Float, "Bounciness 0..1"),
        XEM_PROP(RigidBody, friction, Float, "Friction coefficient"),
        XEM_PROP(RigidBody, linearDamping, Float, "Velocity damping"),
        XEM_PROP(RigidBody, useGravity, Bool, "Affected by gravity"),
        XEM_PROP(RigidBody, freezeRotation, Bool, "Do not integrate rotation"),
    });

    reg<Collider>("Collider", "Collision shape attached to an entity.", {
        enm("shape", offsetof(Collider, shape), {"box", "sphere", "capsule"}, "Shape type"),
        XEM_PROP(Collider, center, Vec3, "Local center offset"),
        XEM_PROP(Collider, halfExtents, Vec3, "Box half extents"),
        XEM_PROP(Collider, radius, Float, "Sphere/capsule radius"),
        XEM_PROP(Collider, height, Float, "Capsule total height"),
        XEM_PROP(Collider, trigger, Bool, "Trigger volume (no physical response)"),
    });

    reg<AudioSourceComp>("AudioSource", "Plays an audio clip in 2D or 3D.", {
        XEM_PROP(AudioSourceComp, clip, String, "Audio asset name (.wav)"),
        XEM_PROP(AudioSourceComp, volume, Float, "Volume 0..1"),
        XEM_PROP(AudioSourceComp, loop, Bool, "Loop playback"),
        XEM_PROP(AudioSourceComp, playOnAwake, Bool, "Start on scene load"),
        XEM_PROP(AudioSourceComp, spatial, Bool, "3D spatial attenuation"),
        XEM_PROP(AudioSourceComp, minDistance, Float, "Full-volume distance"),
        XEM_PROP(AudioSourceComp, maxDistance, Float, "Inaudible distance"),
        XEM_PROP(AudioSourceComp, pitch, Float, "Pitch / playback rate"),
    });

    reg<AudioListenerComp>("AudioListener", "Audio listener (usually on the player/camera).", {
        XEM_PROP(AudioListenerComp, enabled, Bool, "Listener enabled"),
    });

    reg<AnimatorComp>("Animator", "Keyframe clip / state-machine animation driver.", {
        XEM_PROP(AnimatorComp, clip, String, "Default animation clip name"),
        XEM_PROP(AnimatorComp, controller, String, "Optional state machine name"),
        XEM_PROP(AnimatorComp, speed, Float, "Playback speed multiplier"),
        XEM_PROP(AnimatorComp, playing, Bool, "Playing"),
        XEM_PROP(AnimatorComp, state, String, "Current state machine state"),
        XEM_PROP(AnimatorComp, time, Float, "Clip time"),
        XEM_PROP(AnimatorComp, stateTime, Float, "Time in current state"),
    });

    reg<CharacterControllerComp>("CharacterController", "Kinematic capsule character with move-and-slide.", {
        XEM_PROP(CharacterControllerComp, radius, Float, "Capsule radius"),
        XEM_PROP(CharacterControllerComp, height, Float, "Capsule height"),
        XEM_PROP(CharacterControllerComp, moveSpeed, Float, "Max horizontal speed"),
        XEM_PROP(CharacterControllerComp, jumpSpeed, Float, "Jump impulse speed"),
        XEM_PROP(CharacterControllerComp, velocity, Vec3, "Current velocity"),
        XEM_PROP(CharacterControllerComp, grounded, Bool, "Is grounded"),
        XEM_PROP(CharacterControllerComp, skin, Float, "Skin width"),
    });

    reg<NavAgentComp>("NavigationAgent", "Grid A* navigation follower.", {
        XEM_PROP(NavAgentComp, radius, Float, "Agent radius"),
        XEM_PROP(NavAgentComp, speed, Float, "Movement speed"),
        XEM_PROP(NavAgentComp, repathInterval, Float, "Seconds between repaths"),
        XEM_PROP(NavAgentComp, target, Vec3, "Navigation target"),
        XEM_PROP(NavAgentComp, hasTarget, Bool, "Has active target"),
        XEM_PROP(NavAgentComp, repathTimer, Float, "Repath timer"),
        XEM_PROP(NavAgentComp, path, Vec3List, "Current path waypoints"),
        XEM_PROP(NavAgentComp, pathIndex, Int, "Current waypoint index"),
    });

    reg<ParticleEmitterComp>("ParticleEmitter", "CPU particle emitter rendered as camera-facing quads.", {
        XEM_PROP(ParticleEmitterComp, emitting, Bool, "Emitting"),
        XEM_PROP(ParticleEmitterComp, maxParticles, Int, "Particle cap"),
        XEM_PROP(ParticleEmitterComp, rate, Float, "Particles per second"),
        XEM_PROP(ParticleEmitterComp, lifetime, Float, "Particle lifetime seconds"),
        XEM_PROP(ParticleEmitterComp, velocity, Vec3, "Base velocity"),
        XEM_PROP(ParticleEmitterComp, velocityRandom, Vec3, "Random velocity spread"),
        XEM_PROP(ParticleEmitterComp, colorStart, Vec4, "Start color"),
        XEM_PROP(ParticleEmitterComp, colorEnd, Vec4, "End color"),
        XEM_PROP(ParticleEmitterComp, sizeStart, Float, "Start size"),
        XEM_PROP(ParticleEmitterComp, sizeEnd, Float, "End size"),
    });

    reg<ScriptComp>("Script", "Lua script attached to the entity.", {
        XEM_PROP(ScriptComp, path, String, "Project-relative .lua path"),
        XEM_PROP(ScriptComp, enabled, Bool, "Script enabled"),
    });

    reg<UIElementComp>("UIElement", "Screen-space UI widget.", {
        enm("kind", offsetof(UIElementComp, kind), {"panel", "label", "button"}, "Widget kind"),
        XEM_PROP(UIElementComp, text, String, "Label/button text"),
        XEM_PROP(UIElementComp, anchor, Vec2, "Normalized anchor 0..1"),
        XEM_PROP(UIElementComp, position, Vec2, "Pixel offset from anchor"),
        XEM_PROP(UIElementComp, size, Vec2, "Pixel size"),
        XEM_PROP(UIElementComp, color, Vec4, "Background color"),
        XEM_PROP(UIElementComp, textColor, Vec4, "Text color"),
        XEM_PROP(UIElementComp, fontSize, Int, "Font size in pixels"),
        XEM_PROP(UIElementComp, onClick, String, "Lua global callback for buttons"),
        XEM_PROP(UIElementComp, interactable, Bool, "Receives input"),
        XEM_PROP(UIElementComp, visible, Bool, "Visibility"),
    });

    reg<TilemapComp>("Tilemap", "Grid tile map rendered with a tile texture.", {
        XEM_PROP(TilemapComp, texture, String, "Tileset texture name"),
        XEM_PROP(TilemapComp, tileWorldSize, Vec2, "World size of one tile"),
        XEM_PROP(TilemapComp, width, Int, "Tile columns"),
        XEM_PROP(TilemapComp, height, Int, "Tile rows"),
        XEM_PROP(TilemapComp, tiles, IntList, "Tile indices, row-major, -1 empty"),
    });

    reg<TerrainComp>("Terrain", "Deterministic heightmap terrain (heights drive collision).", {
        XEM_PROP(TerrainComp, resolution, Int, "Vertices per side"),
        XEM_PROP(TerrainComp, size, Float, "World size X/Z"),
        XEM_PROP(TerrainComp, maxHeight, Float, "Maximum height"),
        XEM_PROP(TerrainComp, seed, Int, "Generation seed"),
        XEM_PROP(TerrainComp, heights, FloatList, "World-space heights, row-major"),
    });

    reg<HealthComp>("Health", "Health/damage state used by combat.", {
        XEM_PROP(HealthComp, current, Float, "Current health"),
        XEM_PROP(HealthComp, max, Float, "Maximum health"),
        XEM_PROP(HealthComp, invincible, Bool, "Ignore damage"),
    });

    reg<InventoryComp>("Inventory", "Item stack inventory.", {
        XEM_PROP(InventoryComp, capacity, Int, "Slot capacity"),
        XEM_PROP(InventoryComp, gold, Int, "Gold count"),
    },
    [](const InventoryComp& inv) -> JVal {
        JVal ex = JVal::object();
        JVal items = JVal::array();
        for (const ItemStack& it : inv.items) {
            JVal o = JVal::object();
            o.set("id", it.id);
            o.set("count", it.count);
            items.push(std::move(o));
        }
        ex.set("items", std::move(items));
        return ex;
    },
    [](InventoryComp& inv, const JVal& j) {
        if (const JVal* items = j.find("items")) {
            inv.items.clear();
            for (const JVal& it : items->a) {
                ItemStack s;
                s.id = it.find("id") ? it.find("id")->asString() : "";
                s.count = it.find("count") ? it.find("count")->asInt(1) : 1;
                if (!s.id.empty()) inv.items.push_back(s);
            }
        }
    },
    [](InventoryComp& inv, const std::string& key, const JVal& v) -> Result<void> {
        if (key == "items" && v.isArray()) {
            inv.items.clear();
            for (const JVal& it : v.a) {
                ItemStack s;
                s.id = it.find("id") ? it.find("id")->asString() : "";
                s.count = it.find("count") ? it.find("count")->asInt(1) : 1;
                inv.items.push_back(s);
            }
            return Result<void>::Ok();
        }
        return Result<void>::Fail("UNKNOWN_PROPERTY", "Unknown inventory property: " + key);
    });

    reg<PickupComp>("Pickup", "Collectible pickup state.", {
        XEM_PROP(PickupComp, itemId, String, "Item id granted on pickup"),
        XEM_PROP(PickupComp, count, Int, "Amount granted"),
        XEM_PROP(PickupComp, collected, Bool, "Already collected"),
        XEM_PROP(PickupComp, bobPhase, Float, "Animation phase"),
    });

    reg<HierarchyComp>("Hierarchy", "Parent/child transform hierarchy.", {},
    [](const HierarchyComp& h) -> JVal {
        JVal ex = JVal::object();
        ex.set("parent", (int)h.parent.id);
        JVal ch = JVal::array();
        for (Entity c : h.children) ch.push((int)c.id);
        ex.set("children", std::move(ch));
        return ex;
    },
    [](HierarchyComp& h, const JVal& j) {
        if (const JVal* p = j.find("parent")) h.parent = Entity{(u32)p->asInt(0)};
        if (const JVal* ch = j.find("children")) {
            h.children.clear();
            for (const JVal& c : ch->a) h.children.push_back(Entity{(u32)c.asInt()});
        }
    },
    [](HierarchyComp& h, const std::string& key, const JVal& v) -> Result<void> {
        if (key == "parent") { h.parent = Entity{(u32)v.asInt()}; return Result<void>::Ok(); }
        if (key == "children" && v.isArray()) {
            h.children.clear();
            for (const JVal& c : v.a) h.children.push_back(Entity{(u32)c.asInt()});
            return Result<void>::Ok();
        }
        return Result<void>::Fail("UNKNOWN_PROPERTY", "Unknown hierarchy property: " + key);
    });
}

const CompType* ComponentRegistry::get(const std::string& name) const {
    auto it = types.find(name);
    return it == types.end() ? nullptr : &it->second;
}

std::vector<std::string> ComponentRegistry::names() const {
    std::vector<std::string> out;
    for (auto& [n, t] : types) out.push_back(n);
    std::sort(out.begin(), out.end());
    return out;
}

JVal ComponentRegistry::schemaJson() const {
    JVal arr = JVal::array();
    for (const auto& [name, ct] : types) {
        JVal c = JVal::object();
        c.set("name", name);
        c.set("description", ct.description);
        JVal props = JVal::array();
        for (const PropDesc& p : ct.props) {
            JVal pr = JVal::object();
            pr.set("name", p.name);
            pr.set("type", typeName(p.type));
            pr.set("description", p.description);
            if (!p.options.empty()) {
                JVal opts = JVal::array();
                for (auto& o : p.options) opts.push(o);
                pr.set("options", std::move(opts));
            }
            props.push(std::move(pr));
        }
        // Extra (non-offset) properties are documented per component here.
        if (name == "Inventory") {
            JVal pr = JVal::object();
            pr.set("name", "items"); pr.set("type", "itemStack[]");
            pr.set("description", "Array of {id,count} item stacks.");
            props.push(std::move(pr));
        }
        if (name == "Hierarchy") {
            for (auto [pn, pt, pd] : {std::tuple{"parent", "entityId", "Parent entity id (0 = root)."},
                                      {"children", "entityId[]", "Child entity ids."}}) {
                JVal pr = JVal::object();
                pr.set("name", pn); pr.set("type", pt); pr.set("description", pd);
                props.push(std::move(pr));
            }
        }
        c.set("properties", std::move(props));
        arr.push(std::move(c));
    }
    return arr;
}

JVal ComponentRegistry::componentToJson(const Registry& r, Entity e,
                                        const std::string& typeName) const {
    const CompType* ct = get(typeName);
    if (!ct) return JVal();
    return ct->toJson(r, e);
}

Result<void> ComponentRegistry::applyComponentJson(Registry& r, Entity e,
                                                   const std::string& typeName,
                                                   const JVal& json) const {
    const CompType* ct = get(typeName);
    if (!ct)
        return Result<void>::Fail("INVALID_COMPONENT",
                                  "Unknown component type: " + typeName,
                                  "Call component.registry for the list of valid components.");
    ct->applyJson(r, e, json);
    return Result<void>::Ok();
}

} // namespace xem
