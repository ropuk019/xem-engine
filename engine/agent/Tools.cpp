#include "agent/Tools.h"
#include "core/Fs.h"
#include "core/Log.h"
#include "scripting/LuaEngine.h"
#include <thread>

namespace xem {

const JVal& requireParam(const JVal& p, const char* key) {
    const JVal* v = p.find(key);
    if (!v)
        throw ToolError{"INVALID_PARAMS", std::string("Missing required parameter: ") + key,
                        "Check the tool schema via tool.list."};
    return *v;
}

std::string requireString(const JVal& p, const char* key) {
    return requireParam(p, key).asString();
}

Entity resolveEntityParam(Engine& e, const JVal& p) {
    for (const char* key : {"entity_id", "entity", "target", "name"}) {
        const JVal* v = p.find(key);
        if (!v) continue;
        if (v->isNumber()) return Entity{(u32)v->asInt()};
        if (v->isString()) {
            Entity en = e.scene.resolveEntity(v->s);
            if (en.valid()) return en;
        }
    }
    return INVALID_ENTITY;
}

static Vec3 vec3Param(const JVal& p, const char* key, Vec3 fallback = {}) {
    const JVal* v = p.find(key);
    if (!v || !v->isArray() || v->a.size() < 3) return fallback;
    return {v->a[0].asFloat(), v->a[1].asFloat(), v->a[2].asFloat()};
}

static JVal entityJson(Engine& e, Entity en) {
    const auto& cr = ComponentRegistry::instance();
    JVal o = JVal::object();
    o.set("entity_id", entityHandle(en));
    o.set("id", (int)en.id);
    o.set("name", e.scene.registry.getName(en));
    JVal comps = JVal::object();
    for (const std::string& cn : cr.names()) {
        const CompType* ct = cr.get(cn);
        if (ct && ct->has(e.scene.registry, en))
            comps.set(cn, ct->toJson(e.scene.registry, en));
    }
    o.set("components", std::move(comps));
    return o;
}

ToolRegistry& ToolRegistry::instance() {
    static ToolRegistry R;
    return R;
}

const ToolDef* ToolRegistry::get(const std::string& name) const {
    auto it = tools.find(name);
    return it == tools.end() ? nullptr : &it->second;
}

std::vector<std::string> ToolRegistry::names() const {
    if (!registered) const_cast<ToolRegistry*>(this)->registerDefaults();
    std::vector<std::string> out;
    for (auto& [n, d] : tools) out.push_back(n);
    std::sort(out.begin(), out.end());
    return out;
}

JVal ToolRegistry::listToolsJson() const {
    if (!registered) const_cast<ToolRegistry*>(this)->registerDefaults();
    JVal arr = JVal::array();
    for (const auto& [name, def] : tools) {
        JVal t = JVal::object();
        t.set("name", name);
        t.set("description", def.description);
        t.set("schema", def.schema);
        arr.push(std::move(t));
    }
    return arr;
}

JVal ToolRegistry::call(Engine& engine, const std::string& name, const JVal& params) {
    if (!registered) registerDefaults();
    const ToolDef* def = get(name);
    if (!def) {
        JVal err = JVal::object();
        err.set("success", false);
        err.set("operation", name);
        err.set("error_code", "TOOL_NOT_FOUND");
        err.set("message", "Unknown tool: " + name);
        err.set("suggested_action", "Call tool.list for available tools.");
        return err;
    }
    try {
        JVal p = params.isObject() ? params : JVal::object();
        JVal out = def->run(engine, p);
        if (!out.isObject()) {
            JVal wrap = JVal::object();
            wrap.set("result", std::move(out));
            out = std::move(wrap);
        }
        out.set("success", true);
        out.set("operation", name);
        return out;
    } catch (const ToolError& te) {
        JVal err = JVal::object();
        err.set("success", false);
        err.set("operation", name);
        err.set("error_code", te.code);
        err.set("message", te.message);
        if (!te.suggestion.empty()) err.set("suggested_action", te.suggestion);
        return err;
    } catch (const std::exception& ex) {
        JVal err = JVal::object();
        err.set("success", false);
        err.set("operation", name);
        err.set("error_code", "INTERNAL_ERROR");
        err.set("message", ex.what());
        return err;
    }
}

static JVal schema(std::initializer_list<std::pair<std::string, JVal>> fields) {
    JVal s = JVal::object();
    JVal props = JVal::object();
    JVal required = JVal::array();
    for (auto& f : fields) {
        props.set(f.first, f.second);
        if (f.second.isObject() && f.second.find("required") && f.second.find("required")->asBool())
            required.push(f.first);
    }
    s.set("parameters", std::move(props));
    s.set("required", std::move(required));
    return s;
}
static JVal P(const char* type, const char* desc, bool required = false) {
    JVal p = JVal::object();
    p.set("type", type);
    p.set("description", desc);
    p.set("required", required);
    return p;
}

void ToolRegistry::registerDefaults() {
    if (registered) return;
    registered = true;
    auto reg = [&](const std::string& name, std::string desc, JVal sch,
                   std::function<JVal(Engine&, const JVal&)> fn) {
        // NB: build the value before touching the map key; moving `name` into
        // the struct first would leave the key empty (C++17 RHS-before-LHS).
        ToolDef def;
        def.name = name;
        def.description = std::move(desc);
        def.schema = std::move(sch);
        def.run = std::move(fn);
        tools.emplace(name, std::move(def));
    };

    // ---- project ----------------------------------------------------------
    reg("project.create", "Create a new XEM project on disk and open it.",
        schema({{"name", P("string", "Project name", true)},
                {"path", P("string", "Directory (default ./<name>)")},
                {"template", P("string", "empty | 2d (default empty)")}}),
        [](Engine& e, const JVal& p) {
            std::string name = requireString(p, "name");
            std::string path = p.find("path") ? p.find("path")->asString()
                                              : fs::join(fs::cwd(), name);
            std::string tmpl = p.find("template") ? p.find("template")->asString("empty") : "empty";
            auto cr = e.createProject(path, name, tmpl);
            if (!cr) throw ToolError{cr.error.code, cr.error.message, cr.error.suggestedAction};
            auto op = e.openProject(path);
            if (!op) throw ToolError{op.error.code, op.error.message};
            JVal r = JVal::object();
            r.set("project", name);
            r.set("path", path);
            r.set("scene", e.activeScenePath);
            return r;
        });

    reg("project.open", "Open an existing project directory.",
        schema({{"path", P("string", "Project root containing xem.project.json", true)}}),
        [](Engine& e, const JVal& p) {
            auto r = e.openProject(requireString(p, "path"));
            if (!r) throw ToolError{r.error.code, r.error.message, r.error.suggestedAction};
            JVal o = JVal::object();
            o.set("project", e.manifest.name());
            o.set("scene", e.activeScenePath);
            o.set("entities", (int)e.scene.registry.entityCount());
            return o;
        });

    reg("project.inspect", "Inspect project metadata, registries, settings and live counts.",
        schema({}), [](Engine& e, const JVal&) {
            JVal o = e.manifest.doc;
            o.set("root", e.manifest.root);
            o.set("active_scene", e.activeScenePath);
            o.set("entity_count", (int)e.scene.registry.entityCount());
            o.set("playing", e.playing);
            o.set("engine_version", ProjectManifest::ENGINE_VERSION);
            o.set("platform",
#if defined(__ANDROID__)
                "android"
#elif defined(__linux__)
                "linux"
#elif defined(_WIN32)
                "windows"
#elif defined(__APPLE__)
                "macos"
#else
                "unknown"
#endif
            );
            o.set("cpu_threads", (int)std::thread::hardware_concurrency());
            return o;
        });

    reg("manifest.inspect", "Return the raw machine-readable project manifest.", schema({}),
        [](Engine& e, const JVal&) { return e.manifest.doc; });

    // ---- scenes -----------------------------------------------------------
    reg("scene.create", "Create and open a new empty scene.",
        schema({{"name", P("string", "Scene name", true)}}),
        [](Engine& e, const JVal& p) {
            auto r = e.newScene(requireString(p, "name"));
            if (!r) throw ToolError{r.error.code, r.error.message};
            return JVal::object();
        });

    reg("scene.load", "Load a scene by name or project-relative path.",
        schema({{"scene", P("string", "Scene name or scenes/x.json path", true)}}),
        [](Engine& e, const JVal& p) {
            std::string s = requireString(p, "scene");
            auto r = e.loadSceneFile(s);
            if (!r) throw ToolError{r.error.code, r.error.message};
            return JVal::object();
        });

    reg("scene.save", "Save the active scene and rescan the manifest.", schema({}),
        [](Engine& e, const JVal&) {
            auto r = e.saveProject();
            if (!r) throw ToolError{r.error.code, r.error.message};
            JVal o = JVal::object();
            o.set("path", e.activeScenePath);
            o.set("entities", (int)e.scene.registry.entityCount());
            return o;
        });

    reg("scene.inspect", "Inspect the full scene hierarchy and every component.", schema({}),
        [](Engine& e, const JVal&) {
            JVal o = JVal::object();
            o.set("name", e.scene.name);
            o.set("path", e.activeScenePath);
            o.set("settings", e.scene.settings);
            JVal ents = JVal::array();
            for (Entity en : e.scene.registry.allEntities()) {
                JVal ej = entityJson(e, en);
                if (auto* h = e.scene.registry.get<HierarchyComp>(en)) {
                    ej.set("parent", (int)h->parent.id);
                    JVal ch = JVal::array();
                    for (Entity c : h->children) ch.push((int)c.id);
                    ej.set("children", std::move(ch));
                }
                ents.push(std::move(ej));
            }
            o.set("entities", std::move(ents));
            return o;
        });

    // ---- entities ---------------------------------------------------------
    reg("entity.create", "Create an entity, optionally with parent and components.",
        schema({{"name", P("string", "Entity name")},
                {"parent", P("string", "Parent entity id/name")},
                {"components", P("object", "Initial component data")}}),
        [](Engine& e, const JVal& p) {
            std::string name = p.find("name") ? p.find("name")->asString("Entity") : "Entity";
            Entity en = e.scene.createEntity(name);
            if (const JVal* par = p.find("parent")) {
                Entity pe = par->isNumber() ? Entity{(u32)par->asInt()}
                                            : e.scene.resolveEntity(par->asString());
                if (pe.valid()) e.scene.setParent(en, pe);
            }
            if (const JVal* comps = p.find("components"); comps && comps->isObject()) {
                for (auto& kv : comps->o) {
                    auto r = ComponentRegistry::instance().applyComponentJson(
                        e.scene.registry, en, kv.first, kv.second);
                    if (!r) throw ToolError{r.error.code, r.error.message};
                }
            }
            e.scene.updateTransforms();
            JVal o = JVal::object();
            o.set("entity_id", entityHandle(en));
            o.set("id", (int)en.id);
            o.set("name", name);
            return o;
        });

    reg("entity.delete", "Delete an entity and its children.",
        schema({{"entity_id", P("string", "entity_N, id or name", true)}}),
        [](Engine& e, const JVal& p) {
            Entity en = resolveEntityParam(e, p);
            if (!en.valid()) throw ToolError{"ENTITY_NOT_FOUND", "Entity not found."};
            e.scene.destroyEntity(en);
            return JVal::object();
        });

    reg("entity.list", "List all entities with ids, names and component types.", schema({}),
        [](Engine& e, const JVal&) {
            JVal arr = JVal::array();
            for (Entity en : e.scene.registry.allEntities()) {
                JVal o = JVal::object();
                o.set("entity_id", entityHandle(en));
                o.set("name", e.scene.registry.getName(en));
                JVal cs = JVal::array();
                for (const std::string& cn : ComponentRegistry::instance().names())
                    if (ComponentRegistry::instance().get(cn)->has(e.scene.registry, en))
                        cs.push(cn);
                o.set("components", std::move(cs));
                arr.push(std::move(o));
            }
            JVal r = JVal::object();
            int count = (int)arr.a.size();
            r.set("entities", std::move(arr));
            r.set("count", count);
            return r;
        });

    reg("entity.inspect", "Inspect one entity and all its component data.",
        schema({{"entity_id", P("string", "entity_N, id or name", true)}}),
        [](Engine& e, const JVal& p) {
            Entity en = resolveEntityParam(e, p);
            if (!en.valid()) throw ToolError{"ENTITY_NOT_FOUND", "Entity not found."};
            return entityJson(e, en);
        });

    // ---- components -------------------------------------------------------
    reg("component.registry", "List every component type and its property schema.", schema({}),
        [](Engine&, const JVal&) {
            JVal o = JVal::object();
            o.set("components", ComponentRegistry::instance().schemaJson());
            return o;
        });

    reg("component.add", "Add a component to an entity.",
        schema({{"entity_id", P("string", "Target entity", true)},
                {"component", P("string", "Component type name", true)}}),
        [](Engine& e, const JVal& p) {
            Entity en = resolveEntityParam(e, p);
            std::string cn = requireString(p, "component");
            if (!en.valid()) throw ToolError{"ENTITY_NOT_FOUND", "Entity not found."};
            const CompType* ct = ComponentRegistry::instance().get(cn);
            if (!ct) throw ToolError{"INVALID_COMPONENT", "Unknown component: " + cn,
                                     "Call component.registry."};
            ct->add(e.scene.registry, en);
            return entityJson(e, en);
        });

    reg("component.remove", "Remove a component from an entity.",
        schema({{"entity_id", P("string", "Target entity", true)},
                {"component", P("string", "Component type", true)}}),
        [](Engine& e, const JVal& p) {
            Entity en = resolveEntityParam(e, p);
            std::string cn = requireString(p, "component");
            const CompType* ct = ComponentRegistry::instance().get(cn);
            if (!en.valid() || !ct) throw ToolError{"INVALID_REQUEST", "Entity/component invalid."};
            ct->remove(e.scene.registry, en);
            return JVal::object();
        });

    reg("component.inspect", "Read one component (or all) of an entity.",
        schema({{"entity_id", P("string", "Target entity", true)},
                {"component", P("string", "Optional component name")}}),
        [](Engine& e, const JVal& p) {
            Entity en = resolveEntityParam(e, p);
            if (!en.valid()) throw ToolError{"ENTITY_NOT_FOUND", "Entity not found."};
            if (const JVal* c = p.find("component")) {
                JVal v = ComponentRegistry::instance().componentToJson(e.scene.registry, en, c->asString());
                if (v.type == JVal::Null)
                    throw ToolError{"COMPONENT_MISSING", "Entity has no such component."};
                JVal o = JVal::object();
                o.set("component", v);
                return o;
            }
            return entityJson(e, en);
        });

    reg("component.update", "Update component properties with validation.",
        schema({{"entity_id", P("string", "Target entity", true)},
                {"component", P("string", "Component type", true)},
                {"properties", P("object", "Key/value property updates")},
                {"property", P("string", "Single property name (with value)")},
                {"value", P("any", "Single property value")}}),
        [](Engine& e, const JVal& p) {
            Entity en = resolveEntityParam(e, p);
            std::string cn = requireString(p, "component");
            if (!en.valid()) throw ToolError{"ENTITY_NOT_FOUND", "Entity not found."};
            const CompType* ct = ComponentRegistry::instance().get(cn);
            if (!ct) throw ToolError{"INVALID_COMPONENT", "Unknown component: " + cn};
            if (!ct->has(e.scene.registry, en)) ct->add(e.scene.registry, en);

            if (const JVal* props = p.find("properties"); props && props->isObject()) {
                for (auto& kv : props->o) {
                    auto r = ct->setProp(e.scene.registry, en, kv.first, kv.second);
                    if (!r) throw ToolError{r.error.code, r.error.message, r.error.suggestedAction};
                }
            } else if (const JVal* prop = p.find("property")) {
                const JVal* val = p.find("value");
                if (!val) throw ToolError{"INVALID_PARAMS", "component.update needs value."};
                auto r = ct->setProp(e.scene.registry, en, prop->asString(), *val);
                if (!r) throw ToolError{r.error.code, r.error.message, r.error.suggestedAction};
            } else {
                throw ToolError{"INVALID_PARAMS", "Provide properties{} or property+value."};
            }
            e.scene.updateTransforms();
            JVal o = JVal::object();
            o.set("component", ct->toJson(e.scene.registry, en));
            return o;
        });

    // ---- assets / materials / scripts ------------------------------------
    reg("asset.import", "Copy an external file into the project assets/ directory.",
        schema({{"source", P("string", "Absolute source file path", true)},
                {"destination", P("string", "Optional assets-relative destination")}}),
        [](Engine& e, const JVal& p) {
            std::string src = requireString(p, "source");
            std::string destRel = p.find("destination")
                                      ? p.find("destination")->asString()
                                      : fs::join("assets", fs::baseName(src));
            auto confined = fs::confine(fs::join(e.manifest.root, "assets"),
                                        fs::baseName(destRel) == destRel ? destRel
                                                                         : fs::baseName(destRel));
            std::string dest = confined.success ? confined.value
                                                : fs::join3(e.manifest.root, "assets",
                                                            fs::baseName(destRel));
            auto cp = fs::copyFile(src, dest);
            if (!cp) throw ToolError{cp.error.code, cp.error.message};
            e.manifest.rescan();
            e.manifest.save();
            JVal o = JVal::object();
            o.set("path", "assets/" + fs::baseName(dest));
            o.set("size", (int64_t)fs::fileSize(dest));
            return o;
        });

    reg("asset.inspect", "List imported assets or inspect one asset's metadata.",
        schema({{"path", P("string", "Optional asset path")}}),
        [](Engine& e, const JVal& p) {
            e.manifest.rescan();
            if (const JVal* path = p.find("path")) {
                std::string abs = fs::join(e.manifest.root, path->asString());
                JVal o = JVal::object();
                o.set("path", path->asString());
                o.set("exists", fs::isFile(abs));
                o.set("size", (int64_t)fs::fileSize(abs));
                return o;
            }
            JVal o = JVal::object();
            o.set("assets", e.manifest.doc.find("assets") ? *e.manifest.doc.find("assets")
                                                          : JVal::array());
            return o;
        });

    reg("material.create", "Create or overwrite a material asset JSON.",
        schema({{"name", P("string", "Material name", true)},
                {"albedo", P("array", "[r,g,b] or [r,g,b,a]")},
                {"map", P("string", "Texture asset name")},
                {"roughness", P("number", "0..1")},
                {"unlit", P("boolean", "Unlit material")},
                {"emissive", P("array", "[r,g,b]")}}),
        [](Engine& e, const JVal& p) {
            std::string name = requireString(p, "name");
            JVal m = JVal::object();
            m.set("name", name);
            if (const JVal* a = p.find("albedo")) m.set("albedo", *a);
            if (const JVal* mp = p.find("map")) m.set("map", *mp);
            if (const JVal* r = p.find("roughness")) m.set("roughness", *r);
            if (const JVal* u = p.find("unlit")) m.set("unlit", *u);
            if (const JVal* em = p.find("emissive")) m.set("emissive", *em);
            std::string path = fs::join3(e.manifest.root, "assets/materials", name + ".json");
            auto w = fs::writeText(path, m.dump(2));
            if (!w) throw ToolError{w.error.code, w.error.message};
            e.renderer.cache.materials.erase(name);
            e.manifest.rescan();
            e.manifest.save();
            JVal o = JVal::object();
            o.set("path", "assets/materials/" + name + ".json");
            return o;
        });

    reg("script.create", "Create a Lua script from content or a starter template.",
        schema({{"path", P("string", "scripts/name.lua (or use name)")},
                {"name", P("string", "Script name")},
                {"content", P("string", "Lua source")}}),
        [](Engine& e, const JVal& p) {
            std::string rel;
            if (const JVal* path = p.find("path")) rel = path->asString();
            else rel = "scripts/" + requireString(p, "name") + ".lua";
            if (rel.rfind("scripts/", 0) != 0) rel = "scripts/" + rel;
            std::string content;
            if (const JVal* c = p.find("content")) content = c->asString();
            else
                content = "-- " + fs::baseName(rel) +
                          "\nfunction Start()\n    xem.log(\"script started\")\nend\n\n"
                          "function Update(dt)\nend\n";
            std::string abs = fs::join(e.manifest.root, rel);
            auto w = fs::writeText(abs, content);
            if (!w) throw ToolError{w.error.code, w.error.message};
            e.manifest.rescan();
            e.manifest.save();
            JVal o = JVal::object();
            o.set("path", rel);
            o.set("bytes", (int)content.size());
            return o;
        });

    reg("script.compile", "Syntax-check a Lua script without running it.",
        schema({{"path", P("string", "Project-relative script path", true)}}),
        [](Engine& e, const JVal& p) {
            std::string rel = requireString(p, "path");
            auto src = fs::readText(fs::join(e.manifest.root, rel));
            if (!src) throw ToolError{"FILE_NOT_FOUND", src.error.message};
            LuaEngine checker(16u * 1024 * 1024);
            auto r = checker.checkSyntax(src.value, rel);
            JVal o = JVal::object();
            o.set("path", rel);
            o.set("valid", r.success);
            if (!r) o.set("error", r.error.message);
            return o;
        });

    // ---- world generation -------------------------------------------------
    reg("world.generate", "Deterministically generate a field, dungeon or terrain world.",
        schema({{"mode", P("string", "field | dungeon | terrain")},
                {"seed", P("number", "Deterministic seed")},
                {"area", P("number", "World size")},
                {"density", P("number", "Scatter density")},
                {"rooms", P("number", "Dungeon room count")},
                {"clear_existing", P("boolean", "Replace generated content (default true)")}}),
        [](Engine& e, const JVal& p) {
            GenConfig cfg;
            cfg.mode = p.find("mode") ? p.find("mode")->asString("field") : "field";
            cfg.seed = p.find("seed") ? (u64)p.find("seed")->asInt(1337) : 1337;
            cfg.area = p.find("area") ? p.find("area")->asFloat(44) : 44;
            cfg.density = p.find("density") ? p.find("density")->asInt(16) : 16;
            cfg.rooms = p.find("rooms") ? p.find("rooms")->asInt(7) : 7;
            cfg.clearExisting = p.find("clear_existing") ? p.find("clear_existing")->asBool(true) : true;
            GenResult gr = WorldGenerator::generate(e.scene, cfg,
                                                     fs::join(e.manifest.root, "assets"));
            e.saveScene();
            JVal o = gr.toJson();
            o.set("mode", cfg.mode);
            o.set("seed", (int64_t)cfg.seed);
            return o;
        });

    // ---- physics / animation / audio -------------------------------------
    reg("physics.inspect", "Inspect gravity, body/contact counts and dynamic body state.",
        schema({}), [](Engine& e, const JVal&) {
            JVal o = JVal::object();
            JVal g = JVal::array();
            g.push(e.physics.gravity.x); g.push(e.physics.gravity.y); g.push(e.physics.gravity.z);
            o.set("gravity", std::move(g));
            o.set("body_count", e.physics.bodyCount);
            o.set("contact_count", e.physics.contactCount);
            JVal bodies = JVal::array();
            for (Entity en : e.scene.registry.allEntities()) {
                auto* rb = e.scene.registry.get<RigidBody>(en);
                auto* tr = e.scene.registry.get<Transform>(en);
                if (!rb || !tr) continue;
                JVal b = JVal::object();
                b.set("entity_id", entityHandle(en));
                b.set("body_type", rb->bodyType == 0 ? "static" : rb->bodyType == 1 ? "dynamic" : "kinematic");
                JVal pos = JVal::array(); pos.push(tr->position.x); pos.push(tr->position.y); pos.push(tr->position.z);
                JVal vel = JVal::array(); vel.push(rb->velocity.x); vel.push(rb->velocity.y); vel.push(rb->velocity.z);
                b.set("position", std::move(pos));
                b.set("velocity", std::move(vel));
                bodies.push(std::move(b));
            }
            o.set("bodies", std::move(bodies));
            return o;
        });

    reg("physics.raycast", "Cast a ray against colliders and terrain.",
        schema({{"origin", P("array", "[x,y,z]", true)},
                {"direction", P("array", "[x,y,z]", true)},
                {"max_distance", P("number", "Default 100")}}),
        [](Engine& e, const JVal& p) {
            Vec3 o = vec3Param(p, "origin"), d = vec3Param(p, "direction", {0, 0, 1});
            float md = p.find("max_distance") ? p.find("max_distance")->asFloat(100) : 100;
            RayHit hit = e.physics.raycast(e.scene, o, d, md);
            JVal r = JVal::object();
            r.set("hit", hit.hit);
            if (hit.hit) {
                r.set("entity_id", entityHandle(Entity{(u32)hit.entity}));
                r.set("distance", hit.distance);
                JVal pt = JVal::array(); pt.push(hit.point.x); pt.push(hit.point.y); pt.push(hit.point.z);
                JVal nm = JVal::array(); nm.push(hit.normal.x); nm.push(hit.normal.y); nm.push(hit.normal.z);
                r.set("point", std::move(pt));
                r.set("normal", std::move(nm));
            }
            return r;
        });

    reg("animation.play", "Play (and crossfade to) an animation clip on an entity.",
        schema({{"entity_id", P("string", "Target entity", true)},
                {"clip", P("string", "Clip name from scene animations", true)},
                {"crossfade", P("number", "Seconds")}}),
        [](Engine& e, const JVal& p) {
            Entity en = resolveEntityParam(e, p);
            std::string clip = requireString(p, "clip");
            if (!en.valid()) throw ToolError{"ENTITY_NOT_FOUND", "Entity not found."};
            auto* anim = e.scene.registry.get<AnimatorComp>(en);
            if (!anim) anim = &e.scene.registry.add<AnimatorComp>(en);
            float fade = p.find("crossfade") ? p.find("crossfade")->asFloat(.2f) : .2f;
            AnimSystem::play(*anim, clip, fade);
            JVal o = JVal::object();
            o.set("clip", anim->clip);
            o.set("crossfade", fade);
            return o;
        });

    reg("audio.play", "Play an audio clip (2D or spatial).",
        schema({{"clip", P("string", "Asset clip name", true)},
                {"volume", P("number", "0..1")},
                {"loop", P("boolean", "Loop")},
                {"x", P("number", "Spatial x")}, {"y", P("number", "Spatial y")}, {"z", P("number", "Spatial z")}}),
        [](Engine& e, const JVal& p) {
            AudioPlayOptions opts;
            opts.volume = p.find("volume") ? p.find("volume")->asFloat(1) : 1;
            opts.loop = p.find("loop") ? p.find("loop")->asBool(false) : false;
            if (p.find("x")) {
                opts.spatial = true;
                opts.position = {p.find("x")->asFloat(), p.find("y")->asFloat(), p.find("z")->asFloat()};
            }
            e.audio.play(requireString(p, "clip"), opts);
            return JVal::object();
        });

    // ---- runtime / testing -----------------------------------------------
    reg("game.run", "Start play mode, or run a scripted scenario and return its report.",
        schema({{"scenario", P("object", "Inline scenario definition")},
                {"scenario_path", P("string", "Project-relative scenario JSON")},
                {"frames", P("number", "Simple timed run length")}}),
        [](Engine& e, const JVal& p) {
            if (const JVal* path = p.find("scenario_path")) {
                auto txt = fs::readText(fs::join(e.manifest.root, path->asString()));
                if (!txt) throw ToolError{"SCENARIO_NOT_FOUND", txt.error.message};
                auto parsed = JVal::parse(txt.value);
                if (!parsed) throw ToolError{"SCENARIO_INVALID", parsed.error.message};
                ScenarioResult sr = e.runScenario(parsed.value,
                                                  fs::join(e.manifest.root, ".xem/test-runs"));
                e.stop();
                JVal o = JVal::object();
                o.set("success", sr.success);
                o.set("frames_run", sr.framesRun);
                o.set("assertions", sr.assertions);
                o.set("screenshots", sr.screenshots);
                o.set("errors", [&] { JVal a = JVal::array(); for (auto& x : sr.errors) a.push(x); return a; }());
                return o;
            }
            if (const JVal* sc = p.find("scenario")) {
                ScenarioResult sr = e.runScenario(*sc, "");
                e.stop();
                JVal o = JVal::object();
                o.set("success", sr.success);
                o.set("frames_run", sr.framesRun);
                o.set("assertions", sr.assertions);
                o.set("screenshots", sr.screenshots);
                return o;
            }
            auto r = e.play();
            if (!r) throw ToolError{r.error.code, r.error.message};
            JVal o = JVal::object();
            o.set("playing", true);
            o.set("state", e.gameState);
            return o;
        });

    reg("game.stop", "Stop play mode and restore the edited scene.", schema({}),
        [](Engine& e, const JVal&) { e.stop(); return JVal::object(); });

    reg("game.input", "Inject an input action/key (for automated play).",
        schema({{"key", P("string", "Key or action name", true)},
                {"down", P("boolean", "true=held, false=released")}}),
        [](Engine& e, const JVal& p) {
            std::string k = requireString(p, "key");
            bool down = p.find("down") ? p.find("down")->asBool(true) : true;
            std::string key = k;
            auto it = e.input.actions.find(k);
            if (it != e.input.actions.end() && !it->second.empty()) key = it->second[0];
            e.input.setKey(key, down);
            return JVal::object();
        });

    reg("game.capture", "Render the current frame and save a PNG screenshot.",
        schema({{"path", P("string", "Output PNG path")}}),
        [](Engine& e, const JVal& p) {
            std::string path = p.find("path")
                                   ? p.find("path")->asString()
                                   : fs::join3(e.manifest.root, "captures",
                                               "capture_" + std::to_string(e.frameCount) + ".png");
            auto r = e.capture(path);
            if (!r) throw ToolError{r.error.code, r.error.message};
            JVal o = JVal::object();
            o.set("path", path);
            o.set("width", e.renderer.width);
            o.set("height", e.renderer.height);
            return o;
        });

    reg("game.telemetry", "Live performance and runtime telemetry.", schema({}),
        [](Engine& e, const JVal&) {
            JVal o = e.telemetry.toJson();
            o.set("playing", e.playing);
            o.set("render_stats", [&] {
                JVal r = JVal::object();
                r.set("draw_calls", e.renderer.stats.drawCalls);
                r.set("triangles", e.renderer.stats.triangles);
                r.set("entities_drawn", e.renderer.stats.entitiesDrawn);
                r.set("entities_culled", e.renderer.stats.entitiesCulled);
                r.set("particles", e.renderer.stats.particles);
                r.set("cpu_ms", e.renderer.stats.cpuMs);
                return r;
            }());
            return o;
        });

    reg("test.run", "Run playtest scenario(s): one path/object, or every tests/*.json.",
        schema({{"scenario_path", P("string", "Optional scenario file")},
                {"scenario", P("object", "Optional inline scenario")}}),
        [](Engine& e, const JVal& p) {
            std::vector<std::pair<std::string, JVal>> jobs;
            if (const JVal* sc = p.find("scenario")) jobs.push_back({"inline", *sc});
            else if (const JVal* path = p.find("scenario_path")) {
                auto txt = fs::readText(fs::join(e.manifest.root, path->asString()));
                if (!txt) throw ToolError{"NOT_FOUND", txt.error.message};
                jobs.push_back({path->asString(), JVal::parseOr(txt.value)});
            } else {
                auto files = fs::listDir(fs::join(e.manifest.root, "tests"));
                if (files)
                    for (const std::string& f : files.value)
                        if (f.size() > 5 && f.substr(f.size() - 5) == ".json") {
                            auto txt = fs::readText(fs::join3(e.manifest.root, "tests", f));
                            if (txt) jobs.push_back({f, JVal::parseOr(txt.value)});
                        }
            }
            JVal reports = JVal::array();
            int passed = 0, failed = 0;
            for (auto& [name, sc] : jobs) {
                std::string dir = fs::join3(e.manifest.root, ".xem/test-runs", fs::stem(name));
                ScenarioResult sr = e.runScenario(sc, dir);
                e.stop();
                JVal r = JVal::object();
                r.set("scenario", name);
                r.set("success", sr.success);
                r.set("frames", sr.framesRun);
                r.set("assertions", sr.assertions);
                reports.push(std::move(r));
                if (sr.success) ++passed; else ++failed;
            }
            JVal o = JVal::object();
            o.set("total", (int)jobs.size());
            o.set("passed", passed);
            o.set("failed", failed);
            o.set("reports", std::move(reports));
            o.set("success", failed == 0);
            return o;
        });

    reg("diagnostics.inspect", "Validate the project and return structured diagnostics.",
        schema({}), [](Engine& e, const JVal&) {
            e.runValidation();
            return e.diagnostics.toJson();
        });

    reg("build.export", "Package the project with the runtime, or build an Android APK.",
        schema({{"target", P("string", "package | linux | android")},
                {"output", P("string", "Output directory")}}),
        [](Engine& e, const JVal& p) {
            std::string target = p.find("target") ? p.find("target")->asString("package") : "package";
            std::string out = p.find("output") ? p.find("output")->asString() : "";
            auto r = e.exportBuild(target, out);
            if (!r) throw ToolError{r.error.code, r.error.message, r.error.suggestedAction};
            return r.value;
        });

    reg("system.doctor", "Report engine features and environment.", schema({}),
        [](Engine& e, const JVal&) {
            JVal o = JVal::object();
            o.set("engine_version", ProjectManifest::ENGINE_VERSION);
            o.set("cpp", "C++20");
            o.set("scripting", "Lua 5.4 (sandboxed)");
            o.set("renderer", "XEM Software Rasterizer (perspective-correct, z-buffer, shadows)");
            o.set("physics_3d", "XEM Physics (rigid bodies, capsules, raycast, terrain)");
            o.set("physics_2d", "XEM Physics2D (AABB/circle, joints)");
            o.set("nav", "Grid A* + string pulling");
            o.set("audio", "Software mixer + WAV");
            o.set("networking", "UDP sockets");
            o.set("cpu_threads", (int)std::thread::hardware_concurrency());
            o.set("project_open", !e.manifest.root.empty());
            return o;
        });
}

} // namespace xem
