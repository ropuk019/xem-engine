#pragma once
#include "core/Common.h"
#include <cmath>
#include <iostream>

namespace xemtest {
struct Case {
    const char* name;
    void (*fn)();
};
inline std::vector<Case>& cases() {
    static std::vector<Case> v;
    return v;
}
inline int failures = 0;
inline std::string current;
inline void fail(const char* expr, const char* file, int line) {
    ++failures;
    std::cerr << "FAIL [" << current << "] " << file << ":" << line << ": " << expr << "\n";
}
inline bool near(float a, float b, float eps = 1e-4f) { return std::abs(a - b) <= eps; }
inline int runAll(const std::string& filter = "") {
    int passed = 0;
    int selected = 0;
    for (const Case& c : cases()) {
        if (!filter.empty() && std::string(c.name).find(filter) == std::string::npos) continue;
        ++selected;
        current = c.name;
        int before = failures;
        try { c.fn(); } catch (const std::exception& e) {
            ++failures;
            std::cerr << "EXCEPTION [" << current << "]: " << e.what() << "\n";
        } catch (...) {
            ++failures;
            std::cerr << "UNKNOWN EXCEPTION [" << current << "]\n";
        }
        if (failures == before) { ++passed; std::cout << "PASS " << c.name << "\n"; }
    }
    std::cout << passed << "/" << selected << " tests passed, " << failures << " assertion failure(s)\n";
    return failures ? 1 : 0;
}
struct Registrar {
    Registrar(const char* n, void (*f)()) { cases().push_back({n, f}); }
};
} // namespace xemtest

#define TEST_CASE(name) \
    static void name(); \
    static ::xemtest::Registrar registrar_##name(#name, &name); \
    static void name()
#define CHECK(expr) do { if (!(expr)) ::xemtest::fail(#expr, __FILE__, __LINE__); } while (0)
#define CHECK_NEAR(a, b) CHECK(::xemtest::near((a), (b)))
