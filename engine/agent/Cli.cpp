#include "agent/Cli.h"
#include "agent/Tools.h"
#include "agent/AgentServer.h"
#include "diagnostics/Diagnostics.h"
#include "core/Fs.h"
#include "audio/Audio.h"

#include <iostream>
#include <unordered_set>
#include <thread>

namespace xem {

struct ParsedArgs {
    std::vector<std::string> pos;
    std::unordered_map<std::string, std::string> opt;
    bool has(const std::string& k) const { return opt.count(k) != 0; }
    std::string get(const std::string& k, const std::string& d = "") const {
        auto it = opt.find(k);
        return it == opt.end() ? d : it->second;
    }
};

static ParsedArgs parseArgs(int argc, char** argv) {
    ParsedArgs a;
    static const std::unordered_set<std::string> valueOpts = {
        "port", "frames", "scenario", "record", "out", "target", "template",
        "dir", "bot", "path", "report", "web-root", "play-frames", "seed"};
    for (int i = 2; i < argc; ++i) {
        std::string tok = argv[i];
        if (tok.rfind("--", 0) == 0) {
            std::string body = tok.substr(2);
            size_t eq = body.find('=');
            if (eq != std::string::npos) {
                a.opt[body.substr(0, eq)] = body.substr(eq + 1);
            } else if (valueOpts.count(body) && i + 1 < argc) {
                a.opt[body] = argv[++i];
            } else {
                a.opt[body] = "true";
            }
        } else {
            a.pos.push_back(tok);
        }
    }
    return a;
}

static std::string projectPath(const ParsedArgs& a) {
    if (!a.pos.empty()) return fs::absolute(a.pos[0]);
    return fs::cwd();
}

static void printHelp() {
    std::cout <<
        "XEM ENGINE " << ProjectManifest::ENGINE_VERSION << " - AI-native lightweight game engine\n"
        "\n"
        "Usage: xem <command> [project] [options]\n"
        "\n"
        "Commands:\n"
        "  new <name> [--template empty|2d] [--dir DIR]\n"
        "      Create a new project.\n"
        "  serve [project] [--port 8787] [--web-root DIR]\n"
        "      Start the web editor + agent HTTP API.\n"
        "  agent [project]\n"
        "      JSON-lines tool protocol on stdin/stdout.\n"
        "  run [project] [--frames N] [--bot survival] [--scenario F] [--record DIR] [--out DIR]\n"
        "      Headless run / playtest.\n"
        "  test [project]\n"
        "      Run every tests/*.json scenario and print a report.\n"
        "  inspect [project] [--json]\n"
        "      Print project/manifest summary.\n"
        "  validate [project] [--json]\n"
        "      Validate scenes, assets, scripts and physics config.\n"
        "  shot [project] <out.png> [--play-frames N]\n"
        "      Render the scene (or a short play) to a PNG.\n"
        "  export [project] --target package|android [--out DIR]\n"
        "      Package a distributable runtime or Android APK.\n"
        "  make-assets [project]\n"
        "      Generate demo audio + material assets.\n"
        "  tools\n"
        "      List all agent tools.\n"
        "  doctor\n"
        "      Environment and feature report.\n"
        "  version\n"
        "\n"
        "Agent protocol example:\n"
        "  echo '{\"tool\":\"entity.list\",\"params\":{}}' | xem agent /path/to/project\n";
}

static int cmdNew(const ParsedArgs& a) {
    if (a.pos.empty()) {
        std::cerr << "xem new: missing project name\n";
        return 2;
    }
    std::string name = a.pos[0];
    std::string dir = a.get("dir", fs::join(fs::cwd(), name));
    std::string tmpl = a.get("template", "empty");
    Engine e;
    auto r = e.createProject(dir, name, tmpl);
    if (!r) {
        std::cerr << "create failed: " << r.error.message << "\n";
        return 2;
    }
    std::cout << "Created XEM project '" << name << "' at " << dir << "\n"
              << "  next: xem serve " << dir << "   (editor)\n"
              << "        xem run " << dir << " --frames 300\n";
    return 0;
}

static int cmdValidate(const ParsedArgs& a) {
    std::string path = projectPath(a);
    DiagnosticCollector dc;
    Validator::validateProject(path, dc);
    if (a.has("json")) {
        std::cout << dc.toJson().dump(2) << "\n";
    } else {
        std::cout << "Validating " << path << "\n";
        std::cout << dc.reportText();
        std::cout << dc.errorCount() << " error(s), " << dc.warningCount() << " warning(s)\n";
    }
    return dc.hasErrors() ? 1 : 0;
}

static int cmdInspect(const ParsedArgs& a) {
    std::string path = projectPath(a);
    Engine e;
    auto op = e.openProject(path);
    if (!op) {
        auto m = ProjectManifest::load(path);
        if (m) {
            std::cout << m.value.doc.dump(2) << "\n";
            return 0;
        }
        std::cerr << "Cannot open project: " << op.error.message << "\n";
        return 2;
    }
    JVal info = ToolRegistry::instance().call(e, "project.inspect", JVal::object());
    if (a.has("json")) std::cout << info.dump(2) << "\n";
    else {
        std::cout << "Project: " << e.manifest.name() << "  v" << e.manifest.doc.find("version")->asString()
                  << " (engine " << ProjectManifest::ENGINE_VERSION << ")\n";
        std::cout << "Root:    " << e.manifest.root << "\n";
        std::cout << "Scene:   " << e.activeScenePath << " (" << e.scene.registry.entityCount()
                  << " entities)\n";
        std::cout << "Scenes:  ";
        if (auto* ss = e.manifest.doc.find("scenes"))
            for (auto& s : ss->a) std::cout << s.find("name")->asString() << " ";
        std::cout << "\nScripts: ";
        if (auto* ss = e.manifest.doc.find("scripts")) std::cout << ss->a.size();
        std::cout << "\nAssets:  ";
        if (auto* aa = e.manifest.doc.find("assets")) std::cout << aa->a.size();
        std::cout << "\n";
    }
    return 0;
}

static int cmdRun(const ParsedArgs& a) {
    std::string path = projectPath(a);
    Engine e;
    auto op = e.openProject(path);
    if (!op) {
        std::cerr << "Cannot open project: " << op.error.message << "\n";
        return 2;
    }

    JVal scenario = JVal::object();
    std::string reportDir = a.get("out", fs::join(path, ".xem/run"));

    if (a.has("scenario")) {
        std::string sp = a.get("scenario");
        if (!fs::isFile(sp)) sp = fs::join(path, sp);
        auto txt = fs::readText(sp);
        if (!txt) {
            std::cerr << "scenario not found: " << sp << "\n";
            return 2;
        }
        auto parsed = JVal::parse(txt.value);
        if (!parsed) {
            std::cerr << "scenario JSON invalid: " << parsed.error.message << "\n";
            return 2;
        }
        scenario = std::move(parsed.value);
    } else {
        int frames = std::atoi(a.get("frames", "600").c_str());
        scenario.set("max_frames", frames);
        scenario.set("fixed_dt", 1.0 / 60.0);
        if (a.has("bot")) scenario.set("bot", a.get("bot"));
        JVal shots = JVal::array();
        JVal last = JVal::object();
        last.set("frame", std::max(0, frames - 2));
        last.set("path", "final.png");
        shots.push(std::move(last));
        scenario.set("screenshots", std::move(shots));
    }

    if (a.has("record")) scenario.set("record_frames", a.get("record"));
    if (a.has("bot") && !scenario.has("bot")) scenario.set("bot", a.get("bot"));

    fs::makeDirs(reportDir);
    ScenarioResult sr = e.runScenario(scenario, reportDir);
    e.stop();

    int passed = 0, failed = 0;
    for (auto& ar : sr.assertions.a) ar.find("ok")->asBool() ? ++passed : ++failed;

    JVal summary = JVal::object();
    summary.set("success", sr.success);
    summary.set("frames_run", sr.framesRun);
    summary.set("assertions_passed", passed);
    summary.set("assertions_failed", failed);
    summary.set("screenshots", sr.screenshots);
    summary.set("report_dir", reportDir);
    summary.set("audio", fs::join(reportDir, "gameplay-audio.wav"));
    std::cout << summary.dump(2) << "\n";
    return sr.success ? 0 : 1;
}

static int cmdTest(const ParsedArgs& a) {
    std::string path = projectPath(a);
    Engine e;
    auto op = e.openProject(path);
    if (!op) {
        std::cerr << "Cannot open project: " << op.error.message << "\n";
        return 2;
    }
    JVal r = ToolRegistry::instance().call(e, "test.run", JVal::object());
    std::cout << r.dump(2) << "\n";
    return r.find("success") && r.find("success")->asBool() ? 0 : 1;
}

static int cmdShot(const ParsedArgs& a) {
    std::string path = projectPath(a);
    std::string out = a.pos.size() > 1 ? a.pos[1] : fs::join(path, "shot.png");
    Engine e;
    auto op = e.openProject(path);
    if (!op) {
        std::cerr << "Cannot open project: " << op.error.message << "\n";
        return 2;
    }
    if (a.has("play-frames")) {
        int n = std::atoi(a.get("play-frames").c_str());
        e.play();
        for (int i = 0; i < n; ++i) e.tick(1 / 60.f);
    }
    auto r = e.capture(out);
    if (!r) {
        std::cerr << "capture failed: " << r.error.message << "\n";
        return 1;
    }
    std::cout << out << "\n";
    return 0;
}

static int cmdExport(const ParsedArgs& a) {
    std::string path = projectPath(a);
    Engine e;
    auto op = e.openProject(path);
    if (!op) {
        std::cerr << "Cannot open project: " << op.error.message << "\n";
        return 2;
    }
    std::string target = a.get("target", "package");
    auto r = e.exportBuild(target, a.get("out", ""));
    if (!r) {
        std::cerr << "export failed [" << r.error.code << "]: " << r.error.message << "\n";
        if (!r.error.suggestedAction.empty()) std::cerr << "  -> " << r.error.suggestedAction << "\n";
        return 1;
    }
    std::cout << r.value.dump(2) << "\n";
    return 0;
}

static int cmdServe(const ParsedArgs& a) {
    Engine e;
    if (!a.pos.empty() || fs::isFile(fs::join(fs::cwd(), ProjectManifest::FILE_NAME))) {
        std::string path = projectPath(a);
        if (fs::isFile(fs::join(path, ProjectManifest::FILE_NAME))) {
            auto op = e.openProject(path);
            if (!op) std::cerr << "warning: " << op.error.message << "\n";
        }
    }
    int port = std::atoi(a.get("port", "8787").c_str());
    return AgentServer::serveHttp(e, port, a.get("web-root", ""));
}

static int cmdAgent(const ParsedArgs& a) {
    Engine e;
    if (!a.pos.empty()) {
        auto op = e.openProject(projectPath(a));
        if (!op) {
            JVal err = JVal::object();
            err.set("success", false);
            err.set("error_code", "PROJECT_OPEN_FAILED");
            err.set("message", op.error.message);
            std::cout << err.dumpCompact() << "\n";
            return 2;
        }
    }
    return AgentServer::runJsonl(e, std::cin, std::cout);
}

static int cmdTools() {
    auto& reg = ToolRegistry::instance();
    reg.registerDefaults();
    for (const std::string& n : reg.names()) {
        const ToolDef* t = reg.get(n);
        std::cout << n << "\n    " << t->description << "\n";
    }
    return 0;
}

static int cmdDoctor() {
    std::cout << "XEM Engine doctor\n";
    std::cout << "  version:      " << ProjectManifest::ENGINE_VERSION << "\n";
    std::cout << "  platform:     ";
#if defined(__ANDROID__)
    std::cout << "android (aarch64)\n";
#elif defined(__linux__)
    std::cout << "linux\n";
#elif defined(_WIN32)
    std::cout << "windows\n";
#else
    std::cout << "unknown\n";
#endif
    std::cout << "  cpus:         " << std::thread::hardware_concurrency() << "\n";
    std::cout << "  scripting:    Lua 5.4 vendored (sandboxed)\n";
    std::cout << "  images:       stb_image / stb_image_write vendored\n";
    std::cout << "  renderer:     software rasterizer (no GPU required)\n";
    std::cout << "  audio:        software mixer + WAV\n";
    std::cout << "  project cwd:  " << fs::cwd() << "\n";
    std::cout << "  external tools (for evidence/APK): ffmpeg, chromium, Xvfb, aapt2, d8, apksigner\n";
    return 0;
}

static int cmdMakeAssets(const ParsedArgs& a) {
    std::string root = projectPath(a);
    std::string assets = fs::join(root, "assets");
    fs::makeDirs(fs::join(assets, "materials"));

    // Audio clips synthesized by the engine (real WAV files).
    struct Sfx { const char* file; const char* kind; float freq; float dur; };
    Sfx sfx[] = {
        {"jump.wav", "jump", 300, .18f}, {"pickup.wav", "pickup", 660, .20f},
        {"hit.wav", "hit", 170, .16f},   {"hurt.wav", "hurt", 150, .28f},
        {"die.wav", "die", 220, .55f},   {"win.wav", "win", 523, .70f},
        {"lose.wav", "lose", 320, .80f}, {"attack.wav", "hit", 240, .12f},
        {"step.wav", "beep", 120, .06f},
    };
    AudioEngine audio;
    for (const Sfx& s : sfx) {
        AudioClip clip = AudioEngine::synthesize(s.kind, s.freq, s.dur);
        std::vector<float> stereo;
        stereo.reserve(clip.samples.size() * 2);
        for (float v : clip.samples) { stereo.push_back(v); stereo.push_back(v); }
        AudioEngine::saveWav(fs::join(assets, s.file), stereo, clip.sampleRate);
    }

    // Materials (JSON assets; textures are procedural or PNG).
    struct Mat { const char* name; const char* json; };
    Mat mats[] = {
        {"ground", R"({"name":"ground","albedo":[0.5,0.6,0.4,1],"map":"ground","roughness":1.0})"},
        {"stone", R"({"name":"stone","albedo":[0.52,0.54,0.6,1],"roughness":0.95})"},
        {"wood", R"({"name":"wood","albedo":[0.55,0.36,0.2,1],"roughness":0.9})"},
        {"crate", R"({"name":"crate","albedo":[1,1,1,1],"map":"crate","roughness":0.85})"},
        {"player", R"({"name":"player","albedo":[0.2,0.55,0.95,1],"roughness":0.5})"},
        {"enemy", R"({"name":"enemy","albedo":[0.8,0.16,0.2,1],"roughness":0.6,"emissive":[0.25,0.02,0.03]})"},
        {"skin", R"({"name":"skin","albedo":[0.93,0.75,0.62,1],"roughness":0.8})"},
        {"gold", R"({"name":"gold","albedo":[1,0.82,0.25,1],"roughness":0.3,"emissive":[0.35,0.25,0.02]})"},
        {"dark", R"({"name":"dark","albedo":[0.12,0.13,0.18,1],"roughness":0.9})"},
        {"leaf", R"({"name":"leaf","albedo":[0.22,0.5,0.2,1],"roughness":1})"},
    };
    for (const Mat& m : mats)
        fs::writeText(fs::join3(assets, "materials", std::string(m.name) + ".json"), m.json);

    std::cout << "Generated " << (int)(sizeof(sfx) / sizeof(sfx[0])) << " WAV clips and "
              << (int)(sizeof(mats) / sizeof(mats[0])) << " materials in " << assets << "\n";
    return 0;
}

int runCli(int argc, char** argv) {
    if (argc < 2) { printHelp(); return 0; }
    std::string cmd = argv[1];
    ParsedArgs args = parseArgs(argc, argv);

    if (cmd == "help" || cmd == "--help" || cmd == "-h") { printHelp(); return 0; }
    if (cmd == "version" || cmd == "--version" || cmd == "-v") {
        std::cout << "xem " << ProjectManifest::ENGINE_VERSION << "\n";
        return 0;
    }
    if (cmd == "new") return cmdNew(args);
    if (cmd == "serve") return cmdServe(args);
    if (cmd == "agent") return cmdAgent(args);
    if (cmd == "run") return cmdRun(args);
    if (cmd == "test") return cmdTest(args);
    if (cmd == "inspect") return cmdInspect(args);
    if (cmd == "validate") return cmdValidate(args);
    if (cmd == "shot") return cmdShot(args);
    if (cmd == "export") return cmdExport(args);
    if (cmd == "tools") return cmdTools();
    if (cmd == "doctor") return cmdDoctor();
    if (cmd == "make-assets") return cmdMakeAssets(args);

    std::cerr << "Unknown command: " << cmd << "\nRun `xem help`.\n";
    return 2;
}

} // namespace xem
