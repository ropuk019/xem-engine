#include "diagnostics/Diagnostics.h"
#include "scene/Manifest.h"
#include "scene/Scene.h"
#include "scripting/LuaEngine.h"
#include "core/Fs.h"

namespace xem {

JVal Diagnostic::toJson() const {
    JVal o = JVal::object();
    o.set("id", id);
    o.set("severity", severity);
    o.set("module", module);
    o.set("message", message);
    if (!entity.empty()) o.set("entity", entity);
    if (!source.empty()) o.set("source", source);
    if (!suggestion.empty()) o.set("suggested_action", suggestion);
    return o;
}

void DiagnosticCollector::add(Diagnostic d) { items.push_back(std::move(d)); }

void DiagnosticCollector::error(const std::string& id, const std::string& module,
                                const std::string& msg, const std::string& suggestion,
                                const std::string& entity, const std::string& source) {
    add({id, "error", module, msg, entity, source, suggestion});
}
void DiagnosticCollector::warning(const std::string& id, const std::string& module,
                                  const std::string& msg, const std::string& suggestion,
                                  const std::string& entity, const std::string& source) {
    add({id, "warning", module, msg, entity, source, suggestion});
}
void DiagnosticCollector::info(const std::string& id, const std::string& module,
                               const std::string& msg) {
    add({id, "info", module, msg, "", "", ""});
}

int DiagnosticCollector::errorCount() const {
    int n = 0;
    for (auto& d : items) if (d.severity == "error") ++n;
    return n;
}
int DiagnosticCollector::warningCount() const {
    int n = 0;
    for (auto& d : items) if (d.severity == "warning") ++n;
    return n;
}

JVal DiagnosticCollector::toJson() const {
    JVal root = JVal::object();
    root.set("error_count", errorCount());
    root.set("warning_count", warningCount());
    JVal arr = JVal::array();
    for (const Diagnostic& d : items) arr.push(d.toJson());
    root.set("diagnostics", std::move(arr));
    return root;
}

std::string DiagnosticCollector::reportText() const {
    std::string out;
    for (const Diagnostic& d : items) {
        out += "[" + d.severity + "] " + d.id + " " + d.module + ": " + d.message;
        if (!d.entity.empty()) out += " (entity " + d.entity + ")";
        if (!d.source.empty()) out += " at " + d.source;
        out += "\n";
        if (!d.suggestion.empty()) out += "    -> " + d.suggestion + "\n";
    }
    return out;
}

static bool isPrimitiveMesh(const std::string& n) {
    static const char* names[] = {"cube", "sphere", "plane", "quad", "cylinder", "cone", "capsule"};
    for (auto* x : names) if (n == x) return true;
    return false;
}

static bool isProceduralTexture(const std::string& n) {
    return n == "white" || n == "checker" || n == "grid" || n == "ground" || n == "crate" ||
           n == "missing" || n.rfind("proc:", 0) == 0;
}

static bool meshFileExists(const std::string& root, const std::string& name) {
    if (isPrimitiveMesh(name)) return true;
    if (fs::extension(name).size()) return fs::isFile(fs::join(root, "assets/" + name));
    const char* exts[] = {".xemmesh", ".gltf", ".glb"};
    for (const char* e : exts) {
        if (fs::isFile(fs::join(root, "assets/" + name + e))) return true;
        if (fs::isFile(fs::join(root, "assets/meshes/" + name + e))) return true;
    }
    return false;
}

static bool textureFileExists(const std::string& root, const std::string& name) {
    if (isProceduralTexture(name)) return true;
    if (fs::extension(name).size()) return fs::isFile(fs::join(root, "assets/" + name));
    for (const char* e : {".png", ".jpg", ".jpeg", ".bmp", ".tga"})
        if (fs::isFile(fs::join(root, "assets/" + name + e))) return true;
    return false;
}

static bool materialExists(const std::string& root, const std::string& name) {
    static const char* builtin[] = {"default", "red", "green", "blue", "yellow", "orange",
                                     "purple", "cyan", "white", "black", "skin", "wood",
                                     "enemy", "player", "ground", "stone", "gold"};
    for (auto* b : builtin) if (name == b) return true;
    return fs::isFile(fs::join(root, "assets/materials/" + name + ".json")) ||
           fs::isFile(fs::join(root, "assets/" + name + ".json"));
}

void Validator::validateProject(const std::string& root, DiagnosticCollector& out) {
    if (!fs::isDirectory(root)) {
        out.error("XEM-PROJECT-001", "project", "Project directory does not exist: " + root);
        return;
    }

    auto manifestR = ProjectManifest::load(root);
    if (!manifestR) {
        out.error("XEM-MANIFEST-001", "manifest", manifestR.error.message,
                  "Run `xem new <name>` or add xem.project.json.");
        return;
    }
    ProjectManifest& manifest = manifestR.value;
    manifest.rescan();

    // Start scene presence.
    std::string startPath = manifest.startScenePath();
    if (!fs::isFile(fs::join(root, startPath)))
        out.error("XEM-SCENE-002", "scene", "Start scene not found: " + startPath,
                  "Create the scene or fix startScene in xem.project.json.");

    // Validate every scene file (manifest registry + any on disk).
    std::vector<std::string> scenePaths;
    if (const JVal* scenes = manifest.doc.find("scenes"))
        for (const JVal& s : scenes->a)
            if (s.find("path")) scenePaths.push_back(s.find("path")->asString());

    LuaEngine lua(16u * 1024 * 1024); // syntax checking only

    for (const std::string& relPath : scenePaths) {
        std::string abs = fs::join(root, relPath);
        auto text = fs::readText(abs);
        if (!text) {
            out.error("XEM-SCENE-001", "scene", "Cannot read scene: " + relPath);
            continue;
        }
        auto parsed = JVal::parse(text.value);
        if (!parsed) {
            out.error("XEM-SCENE-003", "scene", "Scene JSON invalid: " + parsed.error.message,
                      "Fix the JSON syntax.", "", relPath);
            continue;
        }
        Scene scene;
        auto loadR = scene.loadJson(parsed.value);
        if (!loadR) {
            out.error("XEM-SCENE-004", "scene", "Scene failed to load: " + loadR.error.message,
                      "", "", relPath);
            continue;
        }

        bool hasCamera = false, hasListener = false;
        std::unordered_map<u32, std::string> names;
        for (Entity e : scene.registry.allEntities()) {
            std::string ename = scene.registry.getName(e);
            std::string handle = entityHandle(e) + (ename.empty() ? "" : " (" + ename + ")");
            if (!ename.empty()) {
                if (names.count(e.id) && names[e.id] == ename) {}
                for (auto& [id, n] : names)
                    if (n == ename && id != e.id)
                        out.warning("XEM-SCENE-005", "scene", "Duplicate entity name '" + ename + "'.",
                                    "Give entities unique names for script lookups.", handle);
                names[e.id] = ename;
            }

            if (scene.registry.has<CameraComp>(e)) hasCamera = true;
            if (scene.registry.has<AudioListenerComp>(e)) hasListener = true;

            if (auto* mr = scene.registry.get<MeshRenderer>(e)) {
                if (!meshFileExists(root, mr->mesh))
                    out.error("XEM-ASSET-001", "assets", "Missing mesh '" + mr->mesh + "'.",
                              "Import the mesh or use a primitive name.", handle);
                if (!materialExists(root, mr->material))
                    out.warning("XEM-ASSET-002", "assets", "Material '" + mr->material +
                                  "' has no asset and is not a built-in color.",
                              "Create assets/materials/" + mr->material + ".json.", handle);
            }
            if (auto* sr = scene.registry.get<SpriteRenderer>(e)) {
                if (!sr->texture.empty() && !textureFileExists(root, sr->texture))
                    out.error("XEM-ASSET-003", "assets", "Missing texture '" + sr->texture + "'.",
                              "Add the image under assets/ or use a procedural texture.", handle);
            }
            if (auto* au = scene.registry.get<AudioSourceComp>(e)) {
                if (!au->clip.empty() &&
                    !fs::isFile(fs::join(root, "assets/" + au->clip + ".wav")) &&
                    !fs::isFile(fs::join(root, "assets/" + au->clip)))
                    out.error("XEM-ASSET-004", "audio", "Missing audio clip '" + au->clip + "'.",
                              "Add a WAV under assets/.", handle);
            }
            if (auto* sc = scene.registry.get<ScriptComp>(e)) {
                if (!sc->path.empty()) {
                    std::string sp = fs::join(root, sc->path);
                    auto src = fs::readText(sp);
                    if (!src)
                        out.error("XEM-SCRIPT-001", "scripting", "Script file missing: " + sc->path,
                                  "Create the file or fix the Script path.", handle);
                    else {
                        auto syntax = lua.checkSyntax(src.value, sc->path);
                        if (!syntax)
                            out.error("XEM-SCRIPT-002", "scripting", syntax.error.message,
                                      "Fix the Lua syntax error.", handle, sc->path);
                    }
                }
            }
            if (auto* col = scene.registry.get<Collider>(e)) {
                if (col->shape == 1 && col->radius <= 0)
                    out.error("XEM-PHYS-001", "physics", "Sphere collider radius must be > 0.",
                              "", handle);
                if (col->shape == 2 && (col->radius <= 0 || col->height <= col->radius * 2))
                    out.warning("XEM-PHYS-002", "physics", "Capsule height should exceed 2*radius.",
                               "", handle);
                if (col->shape == 0 &&
                    (col->halfExtents.x <= 0 || col->halfExtents.y <= 0 || col->halfExtents.z <= 0))
                    out.error("XEM-PHYS-003", "physics", "Box halfExtents must be positive.", "", handle);
            }
            if (auto* rb = scene.registry.get<RigidBody>(e)) {
                if (rb->bodyType == 1 && rb->mass <= 0)
                    out.error("XEM-PHYS-004", "physics", "Dynamic rigid body mass must be > 0.",
                              "", handle);
            }
            if (auto* h = scene.registry.get<HierarchyComp>(e)) {
                if (h->parent.valid() && !scene.registry.alive(h->parent))
                    out.error("XEM-SCENE-006", "scene",
                              "Hierarchy parent entity_" + std::to_string(h->parent.id) +
                                  " does not exist.",
                              "Reparent to a valid entity or 0.", handle);
            }
        }

        if (!hasCamera)
            out.warning("XEM-RENDER-001", "renderer", "Scene has no Camera component.",
                        "Add a Camera entity or the runtime uses a default view.");
        bool hasAudio = false;
        for (Entity e : scene.registry.allEntities())
            if (scene.registry.has<AudioSourceComp>(e)) hasAudio = true;
        if (hasAudio && !hasListener)
            out.warning("XEM-AUDIO-001", "audio", "Audio sources exist but no AudioListener.",
                        "Add an AudioListener to the player/camera.");
    }

    // Manifest script registry vs disk is already rescanned; check script files
    // referenced by the manifest exist.
    if (const JVal* scripts = manifest.doc.find("scripts"))
        for (const JVal& s : scripts->a) {
            std::string p = s.find("path") ? s.find("path")->asString() : "";
            if (!p.empty() && !fs::isFile(fs::join(root, p)))
                out.error("XEM-SCRIPT-003", "scripting", "Manifest lists missing script: " + p);
        }

    if (!out.hasErrors())
        out.info("XEM-OK", "validator",
                 "Validation passed for '" + manifest.name() + "': " +
                     std::to_string(scenePaths.size()) + " scene(s).");
}

} // namespace xem
