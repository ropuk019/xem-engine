#include "scene/Manifest.h"
#include "core/Fs.h"
#include "core/Log.h"

namespace xem {

static u64 fnv1a(const std::vector<u8>& data) {
    u64 h = 1469598103934665603ULL;
    for (u8 b : data) {
        h ^= b;
        h *= 1099511628211ULL;
    }
    return h;
}

static std::string assetType(const std::string& ext) {
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga")
        return "texture";
    if (ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac")
        return "audio";
    if (ext == ".gltf" || ext == ".glb" || ext == ".xemmesh" || ext == ".obj")
        return "mesh";
    if (ext == ".json") return "data";
    if (ext == ".lua") return "script";
    return "other";
}

JVal ProjectManifest::defaultSystems() {
    // name + explicit dependencies. The runtime scheduler topologically sorts.
    JVal arr = JVal::array();
    auto sys = [](const char* n, std::initializer_list<const char*> deps) {
        JVal s = JVal::object();
        s.set("name", n);
        JVal d = JVal::array();
        for (auto* x : deps) d.push(x);
        s.set("dependencies", std::move(d));
        return s;
    };
    arr.push(sys("TransformSystem", {}));
    arr.push(sys("AnimationSystem", {"TransformSystem"}));
    arr.push(sys("ScriptSystem", {"TransformSystem"}));
    arr.push(sys("PhysicsSystem", {"TransformSystem"}));
    arr.push(sys("CharacterSystem", {"PhysicsSystem", "TransformSystem"}));
    arr.push(sys("NavigationSystem", {"TransformSystem"}));
    arr.push(sys("ParticleSystem", {"TransformSystem"}));
    arr.push(sys("UISystem", {}));
    arr.push(sys("AudioSystem", {"TransformSystem"}));
    return arr;
}

JVal ProjectManifest::defaultInput() {
    JVal input = JVal::object();
    JVal actions = JVal::array();
    auto act = [](const char* name, std::initializer_list<const char*> keys) {
        JVal a = JVal::object();
        a.set("name", name);
        JVal ks = JVal::array();
        for (auto* k : keys) ks.push(k);
        a.set("keys", std::move(ks));
        return a;
    };
    actions.push(act("MoveForward", {"W", "Up"}));
    actions.push(act("MoveBackward", {"S", "Down"}));
    actions.push(act("MoveLeft", {"A", "Left"}));
    actions.push(act("MoveRight", {"D", "Right"}));
    actions.push(act("Jump", {"Space"}));
    actions.push(act("Attack", {"J", "LeftMouse"}));
    actions.push(act("Interact", {"E"}));
    actions.push(act("Sprint", {"Shift"}));
    actions.push(act("Restart", {"R"}));
    input.set("actions", std::move(actions));
    return input;
}

ProjectManifest ProjectManifest::loadOrDefault(const std::string& projectRoot,
                                               const std::string& name) {
    auto loaded = load(projectRoot);
    if (loaded) return std::move(loaded.value);

    ProjectManifest m;
    m.root = projectRoot;
    m.doc = JVal::object();
    m.doc.set("schema", SCHEMA);
    m.doc.set("name", name);
    m.doc.set("version", "0.1.0");
    m.doc.set("engine", ENGINE_VERSION);
    m.doc.set("description", "");
    m.doc.set("startScene", "Main");
    m.doc.set("scenes", JVal::array());
    m.doc.set("scripts", JVal::array());
    m.doc.set("assets", JVal::array());
    m.doc.set("systems", defaultSystems());
    m.doc.set("input", defaultInput());
    JVal build = JVal::object();
    build.set("output", "dist");
    JVal targets = JVal::array();
    targets.push("linux");
    targets.push("android");
    targets.push("web");
    build.set("targets", std::move(targets));
    m.doc.set("build", std::move(build));
    return m;
}

Result<ProjectManifest> ProjectManifest::load(const std::string& projectRoot) {
    std::string mp = fs::join(projectRoot, FILE_NAME);
    auto text = fs::readText(mp);
    if (!text)
        return Result<ProjectManifest>::Fail("MANIFEST_NOT_FOUND",
                                             "No xem.project.json in " + projectRoot);
    auto parsed = JVal::parse(text.value);
    if (!parsed)
        return Result<ProjectManifest>::Fail("MANIFEST_INVALID", parsed.error.message);
    ProjectManifest m;
    m.root = projectRoot;
    m.doc = std::move(parsed.value);
    return Result<ProjectManifest>::Ok(std::move(m));
}

Result<void> ProjectManifest::save() {
    doc.set("engine", ENGINE_VERSION);
    doc.set("schema", SCHEMA);
    std::string mp = fs::join(root, FILE_NAME);
    return fs::writeText(mp, doc.dump(2) + "\n");
}

static void collectFiles(const std::string& dir, const std::string& relPrefix,
                         std::vector<std::string>& out) {
    auto kids = fs::listDir(dir);
    if (!kids) return;
    for (const std::string& k : kids.value) {
        bool isDir = !k.empty() && k.back() == '/';
        std::string name = isDir ? k.substr(0, k.size() - 1) : k;
        std::string rel = relPrefix.empty() ? name : relPrefix + "/" + name;
        if (isDir) collectFiles(fs::join(dir, name), rel, out);
        else out.push_back(rel);
    }
}

Result<void> ProjectManifest::rescan() {
    // Scenes
    JVal scenes = JVal::array();
    std::vector<std::string> sceneFiles;
    std::string sceneDir = fs::join(root, "scenes");
    if (fs::isDirectory(sceneDir)) collectFiles(sceneDir, "scenes", sceneFiles);
    std::sort(sceneFiles.begin(), sceneFiles.end());
    for (const std::string& rel : sceneFiles) {
        if (fs::extension(rel) != ".json") continue;
        JVal entry = JVal::object();
        std::string sceneName = fs::stem(rel);
        auto text = fs::readText(fs::join(root, rel));
        if (text) {
            auto j = JVal::parse(text.value);
            if (j && j.value.find("name")) sceneName = j.value.find("name")->asString(sceneName);
        }
        entry.set("name", sceneName);
        entry.set("path", rel);
        scenes.push(std::move(entry));
    }
    doc.set("scenes", std::move(scenes));

    // Scripts
    JVal scripts = JVal::array();
    std::vector<std::string> scriptFiles;
    std::string scriptDir = fs::join(root, "scripts");
    if (fs::isDirectory(scriptDir)) collectFiles(scriptDir, "scripts", scriptFiles);
    std::sort(scriptFiles.begin(), scriptFiles.end());
    for (const std::string& rel : scriptFiles) {
        if (fs::extension(rel) != ".lua") continue;
        JVal entry = JVal::object();
        entry.set("path", rel);
        scripts.push(std::move(entry));
    }
    doc.set("scripts", std::move(scripts));

    // Assets
    JVal assets = JVal::array();
    std::vector<std::string> assetFiles;
    std::string assetDir = fs::join(root, "assets");
    if (fs::isDirectory(assetDir)) collectFiles(assetDir, "assets", assetFiles);
    std::sort(assetFiles.begin(), assetFiles.end());
    for (const std::string& rel : assetFiles) {
        std::string ext = fs::extension(rel);
        if (ext == ".meta") continue;
        std::string abs = fs::join(root, rel);
        JVal entry = JVal::object();
        entry.set("path", rel);
        entry.set("type", assetType(ext));
        entry.set("size", (int64_t)fs::fileSize(abs));
        auto bytes = fs::readBinary(abs);
        if (bytes) entry.set("hash", std::to_string(fnv1a(bytes.value)));
        assets.push(std::move(entry));
    }
    doc.set("assets", std::move(assets));

    if (!doc.has("systems")) doc.set("systems", defaultSystems());
    if (!doc.has("input")) doc.set("input", defaultInput());
    if (!doc.has("startScene")) doc.set("startScene", "Main");
    return Result<void>::Ok();
}

std::string ProjectManifest::name() const { return doc.find("name") ? doc.find("name")->asString("Project") : "Project"; }

std::string ProjectManifest::startSceneName() const {
    return doc.find("startScene") ? doc.find("startScene")->asString("Main") : "Main";
}

std::string ProjectManifest::startScenePath() const {
    std::string start = startSceneName();
    if (const JVal* scenes = doc.find("scenes"); scenes && scenes->isArray()) {
        for (const JVal& s : scenes->a) {
            if (s.find("name") && s.find("name")->asString() == start && s.find("path"))
                return s.find("path")->asString();
        }
        if (!scenes->a.empty() && scenes->a[0].find("path"))
            return scenes->a[0].find("path")->asString();
    }
    return "scenes/" + start + ".json";
}

std::string ProjectManifest::path(const std::string& relative) const {
    return fs::join(root, relative);
}

} // namespace xem
