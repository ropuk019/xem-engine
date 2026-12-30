#pragma once
#include "core/Json.h"

namespace xem {

struct Diagnostic {
    std::string id;          // stable code, e.g. XEM-SCENE-001
    std::string severity;    // error | warning | info
    std::string module;
    std::string message;
    std::string entity;      // optional entity handle/name
    std::string source;      // optional file:line
    std::string suggestion;

    JVal toJson() const;
};

class DiagnosticCollector {
public:
    std::vector<Diagnostic> items;

    void add(Diagnostic d);
    void error(const std::string& id, const std::string& module, const std::string& msg,
               const std::string& suggestion = "", const std::string& entity = "",
               const std::string& source = "");
    void warning(const std::string& id, const std::string& module, const std::string& msg,
                 const std::string& suggestion = "", const std::string& entity = "",
                 const std::string& source = "");
    void info(const std::string& id, const std::string& module, const std::string& msg);

    int errorCount() const;
    int warningCount() const;
    bool hasErrors() const { return errorCount() > 0; }
    JVal toJson() const;
    std::string reportText() const;
    void clear() { items.clear(); }
};

// Static project validation. Every check reads real files/scenes/scripts;
// nothing is assumed valid because a manifest claims it.
class Validator {
public:
    static void validateProject(const std::string& projectRoot, DiagnosticCollector& out);
};

} // namespace xem
