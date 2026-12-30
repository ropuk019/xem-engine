#include "runtime/Engine.h"
#include "core/Fs.h"

#include <cstdlib>
#if defined(__linux__)
#include <unistd.h>
#include <limits.h>
#endif

namespace xem {

static std::string currentExePath() {
#if defined(__linux__)
    char buf[PATH_MAX];
    ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) { buf[n] = 0; return buf; }
#endif
    return "xem";
}

static void copyTree(const std::string& src, const std::string& dst,
                     const std::vector<std::string>& skipDirs, int& files, u64& bytes) {
    fs::makeDirs(dst);
    auto kids = fs::listDir(src);
    if (!kids) return;
    for (const std::string& k : kids.value) {
        bool isDir = !k.empty() && k.back() == '/';
        std::string name = isDir ? k.substr(0, k.size() - 1) : k;
        if (name == "." || name == "..") continue;
        if (isDir) {
            bool skip = false;
            for (auto& s : skipDirs) if (name == s) skip = true;
            if (skip) continue;
            copyTree(fs::join(src, name), fs::join(dst, name), skipDirs, files, bytes);
        } else {
            fs::copyFile(fs::join(src, name), fs::join(dst, name));
            ++files;
            bytes += fs::fileSize(fs::join(src, name));
        }
    }
}

Result<JVal> Engine::exportBuild(const std::string& target, const std::string& outDirIn) {
    std::string root = manifest.root;
    std::string name = manifest.name();
    std::string outRoot = outDirIn.empty() ? fs::join(root, "dist") : outDirIn;
    fs::makeDirs(outRoot);

    if (target == "android") {
        // The APK is produced by the on-device toolchain script (aapt2/d8/
        // apksigner). The script is part of the engine repo.
        std::string exe = currentExePath();
        std::string engineRoot = fs::dirName(fs::dirName(exe)); // build/bin -> repo root
        std::string script = fs::join3(engineRoot, "scripts", "build_android_apk.sh");
        if (!fs::isFile(script))
            script = fs::join("/data/user/0/ai.antigem/files/home/projects/xem-engine",
                              "scripts/build_android_apk.sh");
        if (!fs::isFile(script))
            return Result<JVal>::Fail("ANDROID_TOOLCHAIN_MISSING",
                                      "Android packaging script not found: " + script,
                                      "Build from the xem-engine repository or set XEM_ENGINE_ROOT.");
        std::string cmd = "bash \"" + script + "\" \"" + root + "\" 2>&1";
        int rc = std::system(cmd.c_str());
        std::string apk = fs::join3(root, "dist", name + "-android-arm64.apk");
        JVal r = JVal::object();
        r.set("target", "android");
        r.set("exit_code", rc);
        r.set("apk", apk);
        r.set("apk_exists", fs::isFile(apk));
        r.set("apk_size", (int64_t)fs::fileSize(apk));
        if (rc != 0 || !fs::isFile(apk))
            return Result<JVal>::Fail("ANDROID_BUILD_FAILED",
                                      "Android packaging failed (exit " + std::to_string(rc) +
                                          "). See build log output.");
        return Result<JVal>::Ok(std::move(r));
    }

    // Default: portable package with the native runtime + project.
    std::string stage = fs::join(outRoot, name + "-runtime");
    fs::makeDirs(stage);
    int files = 0;
    u64 bytes = 0;

    std::string exe = currentExePath();
    std::string exeDst = fs::join(stage, "xem");
    fs::copyFile(exe, exeDst);
    ++files;
    bytes += fs::fileSize(exe);

    std::string projDst = fs::join(stage, "project");
    copyTree(root, projDst, {"build", "dist", ".git", "node_modules", "frames", "__pycache__"},
             files, bytes);

    std::string runSh = "#!/data/user/0/ai.antigem/files/usr/bin/bash\n"
                        "# XEM Engine exported runtime\n"
                        "DIR=\"$(cd \"$(dirname \"$0\")\" && pwd)\"\n"
                        "cd \"$DIR\"\n"
                        "exec ./xem run project \"$@\"\n";
    fs::writeText(fs::join(stage, "run.sh"), runSh);
    std::system(("chmod +x \"" + exeDst + "\" \"" + fs::join(stage, "run.sh") + "\"").c_str());

    // Zip it (zip is available in the Termux toolchain).
    std::string zipPath = fs::join(outRoot, name + "-runtime.zip");
    std::string zipCmd = "cd \"" + outRoot + "\" && zip -rq \"" + fs::baseName(zipPath) +
                         "\" \"" + fs::baseName(stage) + "\"";
    int zrc = std::system(zipCmd.c_str());

    JVal r = JVal::object();
    r.set("target", target.empty() ? "package" : target);
    r.set("stage_dir", stage);
    r.set("zip", zipPath);
    r.set("zip_created", zrc == 0 && fs::isFile(zipPath));
    r.set("files", files);
    r.set("bytes", (int64_t)bytes);
    r.set("zip_bytes", (int64_t)fs::fileSize(zipPath));
    return Result<JVal>::Ok(std::move(r));
}

} // namespace xem
