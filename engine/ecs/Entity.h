#pragma once
#include "core/Common.h"

namespace xem {

// Entities are monotonic 32-bit ids (1-based; 0 = invalid). Deleted ids are
// never reused within a scene session, so agent-facing "entity_12" handles
// stay unambiguous.
struct Entity {
    u32 id = 0;
    bool valid() const { return id != 0; }
    bool operator==(const Entity& o) const { return id == o.id; }
    bool operator!=(const Entity& o) const { return id != o.id; }
    bool operator<(const Entity& o) const { return id < o.id; }
};

constexpr Entity INVALID_ENTITY{0};

inline std::string entityHandle(Entity e) { return "entity_" + std::to_string(e.id); }
inline Entity entityFromHandle(const std::string& h) {
    // Accept "entity_12", "#12", or plain "12".
    std::string digits;
    for (char c : h) if (c >= '0' && c <= '9') digits.push_back(c);
    if (digits.empty()) return INVALID_ENTITY;
    return Entity{(u32)std::stoul(digits)};
}

} // namespace xem

namespace std {
template <> struct hash<xem::Entity> {
    size_t operator()(const xem::Entity& e) const noexcept { return std::hash<xem::u32>{}(e.id); }
};
} // namespace std
