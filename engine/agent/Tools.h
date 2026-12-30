#pragma once
#include "core/Json.h"
#include "runtime/Engine.h"

namespace xem {

struct ToolError {
    std::string code;
    std::string message;
    std::string suggestion;
};

struct ToolDef {
    std::string name;
    std::string description;
    JVal schema; // JSON-schema-ish parameter description
    std::function<JVal(Engine&, const JVal&)> run;
};

class ToolRegistry {
public:
    static ToolRegistry& instance();
    void registerDefaults();

    // Dispatches one tool call and always returns a structured envelope:
    // {success:true, operation, ...} or {success:false, error_code,...}.
    JVal call(Engine& engine, const std::string& name, const JVal& params);

    std::vector<std::string> names() const;
    JVal listToolsJson() const;
    const ToolDef* get(const std::string& name) const;

private:
    ToolRegistry() = default;
    std::unordered_map<std::string, ToolDef> tools;
    bool registered = false;
};

// Resolves an entity from entity_id / entity / name / target parameters.
Entity resolveEntityParam(Engine& e, const JVal& p);

// Parameter helpers (throw ToolError on missing/invalid input).
const JVal& requireParam(const JVal& p, const char* key);
std::string requireString(const JVal& p, const char* key);

} // namespace xem
