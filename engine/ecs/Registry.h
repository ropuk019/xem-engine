#pragma once
#include "core/Common.h"
#include "ecs/Entity.h"
#include "ecs/Components.h"
#include <typeindex>
#include <tuple>

namespace xem {

class IPool {
public:
    virtual ~IPool() = default;
    virtual void removeEntity(Entity e) = 0;
    virtual bool has(Entity e) const = 0;
    virtual size_t size() const = 0;
    virtual std::vector<Entity> entities() const = 0;
};

template <class T> class Pool final : public IPool {
public:
    std::vector<T> data;
    std::vector<Entity> ents;
    std::unordered_map<u32, size_t> index;

    bool has(Entity e) const override { return index.find(e.id) != index.end(); }
    size_t size() const override { return data.size(); }
    std::vector<Entity> entities() const override { return ents; }

    T* get(Entity e) {
        auto it = index.find(e.id);
        return it == index.end() ? nullptr : &data[it->second];
    }
    const T* get(Entity e) const {
        auto it = index.find(e.id);
        return it == index.end() ? nullptr : &data[it->second];
    }
    T& add(Entity e, T value = {}) {
        auto it = index.find(e.id);
        if (it != index.end()) { data[it->second] = std::move(value); return data[it->second]; }
        size_t at = data.size();
        index[e.id] = at;
        ents.push_back(e);
        data.push_back(std::move(value));
        return data.back();
    }
    void remove(Entity e) {
        auto it = index.find(e.id);
        if (it == index.end()) return;
        size_t at = it->second;
        size_t last = data.size() - 1;
        if (at != last) {
            data[at] = std::move(data[last]);
            ents[at] = ents[last];
            index[ents[at].id] = at;
        }
        data.pop_back();
        ents.pop_back();
        index.erase(it);
    }
    void removeEntity(Entity e) override { remove(e); }
};

class Registry {
public:
    Registry() = default;
    ~Registry() = default;
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;
    Registry(Registry&&) noexcept = default;
    Registry& operator=(Registry&&) noexcept = default;

    Entity create();
    // Deserialization: reserve a specific id (ids are monotonic).
    Entity createWithId(u32 id);
    void destroy(Entity e);
    bool alive(Entity e) const;
    void clear();

    std::vector<Entity> allEntities() const;
    size_t entityCount() const { return aliveCount; }

    // Names
    void setName(Entity e, std::string name);
    std::string getName(Entity e) const;
    Entity findByName(const std::string& name) const;

    // Components
    template <class T> Pool<T>& pool() {
        auto key = std::type_index(typeid(T));
        auto it = pools.find(key);
        if (it == pools.end()) {
            auto p = std::make_unique<Pool<T>>();
            Pool<T>* raw = p.get();
            pools[key] = std::move(p);
            return *raw;
        }
        return *static_cast<Pool<T>*>(it->second.get());
    }

    template <class T> bool has(Entity e) const {
        auto it = pools.find(std::type_index(typeid(T)));
        return it != pools.end() && it->second->has(e);
    }

    template <class T> T& add(Entity e, T value = {}) {
        return pool<T>().add(e, std::move(value));
    }

    template <class T> T* get(Entity e) { return pool<T>().get(e); }
    template <class T> const T* get(Entity e) const {
        auto it = pools.find(std::type_index(typeid(T)));
        if (it == pools.end()) return nullptr;
        return static_cast<const Pool<T>*>(it->second.get())->get(e);
    }

    template <class T> void remove(Entity e) { pool<T>().remove(e); }

    // Visit every entity carrying all of Cs. Signature: void(Entity, Cs&...).
    template <class... Cs, class F> void each(F&& f) {
        using First = std::tuple_element_t<0, std::tuple<Cs...>>;
        Pool<First>& p = pool<First>();
        for (size_t i = 0; i < p.ents.size(); ++i) {
            Entity e = p.ents[i];
            if ((has<Cs>(e) && ...)) {
                f(e, *get<Cs>(e)...);
            }
        }
    }

    // Type-erased pool access for the reflection layer.
    IPool* poolByTypeIndex(std::type_index ti) {
        auto it = pools.find(ti);
        return it == pools.end() ? nullptr : it->second.get();
    }

private:
    u32 nextId = 1;
    size_t aliveCount = 0;
    std::vector<u32> order;                 // creation order ids
    std::vector<char> aliveFlags;           // indexed by id
    std::unordered_map<u32, std::string> names;
    std::unordered_map<std::type_index, std::unique_ptr<IPool>> pools;
};

} // namespace xem
