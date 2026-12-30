#pragma once
#include "core/Json.h"

namespace xem {

// xem.project.json — the machine-readable project manifest. Scene/script/
// asset registries are re-scanned from disk, so it cannot drift from the
// actual files.
class ProjectManifest {
public:
    std::string root;
    JVal doc = JVal::object();

    static constexpr const char* FILE_NAME = "xem.project.json";
    static constexpr const char* ENGINE_VERSION = "0.1.0";
    static constexpr const char* SCHEMA = "xem.project/1";

    static Result<ProjectManifest> load(const std::string& projectRoot);
    // Loads if present, otherwise returns a default manifest (not saved).
    static ProjectManifest loadOrDefault(const std::string& projectRoot,
                                         const std::string& name = "Project");

    Result<void> save();
    // Re-scans scenes/, scripts/, assets/ and rewrites the registries.
    Result<void> rescan();

    std::string name() const;
    std::string startSceneName() const;
    std::string startScenePath() const; // project-relative
    std::string path(const std::string& relative) const;

    JVal& operator*() { return doc; }
    const JVal& operator*() const { return doc; }

    // Canonical engine systems + dependencies (mirrors runtime scheduler).
    static JVal defaultSystems();
    static JVal defaultInput();
};

} // namespace xem
