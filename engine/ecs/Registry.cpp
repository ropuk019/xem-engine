#include "ecs/Registry.h"

namespace xem {

Entity Registry::create() {
    Entity e{nextId++};
    if (e.id >= aliveFlags.size()) aliveFlags.resize(e.id + 1, 0);
    aliveFlags[e.id] = 1;
    order.push_back(e.id);
    ++aliveCount;
    return e;
}

Entity Registry::createWithId(u32 id) {
    if (id == 0) return create();
    while (nextId <= id) {
        if (nextId >= aliveFlags.size()) aliveFlags.resize(nextId + 1, 0);
        ++nextId;
    }
    if (id >= aliveFlags.size()) aliveFlags.resize(id + 1, 0);
    if (!aliveFlags[id]) {
        aliveFlags[id] = 1;
        order.push_back(id);
        ++aliveCount;
    }
    return Entity{id};
}

void Registry::destroy(Entity e) {
    if (!alive(e)) return;
    for (auto& [ti, pool] : pools) pool->removeEntity(e);
    names.erase(e.id);
    aliveFlags[e.id] = 0;
    --aliveCount;
}

bool Registry::alive(Entity e) const {
    return e.id != 0 && e.id < aliveFlags.size() && aliveFlags[e.id];
}

void Registry::clear() {
    for (auto& [ti, pool] : pools) {
        auto ents = pool->entities();
        for (Entity e : ents) pool->removeEntity(e);
    }
    pools.clear();
    names.clear();
    order.clear();
    aliveFlags.clear();
    nextId = 1;
    aliveCount = 0;
}

std::vector<Entity> Registry::allEntities() const {
    std::vector<Entity> out;
    out.reserve(aliveCount);
    for (u32 id : order)
        if (id < aliveFlags.size() && aliveFlags[id]) out.push_back(Entity{id});
    return out;
}

void Registry::setName(Entity e, std::string name) {
    if (!alive(e)) return;
    names[e.id] = std::move(name);
}

std::string Registry::getName(Entity e) const {
    auto it = names.find(e.id);
    return it == names.end() ? "" : it->second;
}

Entity Registry::findByName(const std::string& name) const {
    if (name.empty()) return INVALID_ENTITY;
    for (const auto& [id, n] : names)
        if (n == name) return Entity{id};
    return INVALID_ENTITY;
}

} // namespace xem
