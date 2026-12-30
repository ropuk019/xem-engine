#pragma once
// Runtime reflection for built-in components. Every property exposed here is
// readable/writable by the agent tools and serialized by scenes, so the agent
// API and the on-disk format can never drift apart.
#include "core/Json.h"
#include "ecs/Registry.h"

namespace xem {

enum class PropType {
    Float, Int, Bool, String, Vec2, Vec3, Vec4, Enum, IntList, Vec3List, FloatList
};

struct PropDesc {
    std::string name;
    PropType type = PropType::Float;
    size_t offset = 0;
    float minV = 0, maxV = 0;
    bool hasRange = false;
    std::vector<std::string> options; // Enum option names, index == stored int
    std::string description;

    PropDesc() = default;
    PropDesc(std::string n, PropType t, size_t off, std::string desc = "")
        : name(std::move(n)), type(t), offset(off), description(std::move(desc)) {}
};

struct CompType {
    std::string name;
    std::string description;
    std::vector<PropDesc> props;

    std::function<void(Registry&, Entity)> add;
    std::function<bool(const Registry&, Entity)> has;
    std::function<void(Registry&, Entity)> remove;
    std::function<JVal(const Registry&, Entity)> toJson;
    std::function<void(Registry&, Entity, const JVal&)> applyJson;
    std::function<JVal(const Registry&, Entity, const std::string&)> getProp;
    std::function<Result<void>(Registry&, Entity, const std::string&, const JVal&)> setProp;
};

JVal readPropValue(const void* component, const PropDesc& p);
Result<void> writePropValue(void* component, const PropDesc& p, const JVal& v);

class ComponentRegistry {
public:
    static ComponentRegistry& instance();

    void registerBuiltins();
    const CompType* get(const std::string& name) const;
    bool has(const std::string& name) const { return get(name) != nullptr; }
    std::vector<std::string> names() const;
    JVal schemaJson() const;

    // Serialize one component of an entity by type name.
    JVal componentToJson(const Registry& r, Entity e, const std::string& typeName) const;
    // Add (if missing) and apply JSON.
    Result<void> applyComponentJson(Registry& r, Entity e, const std::string& typeName,
                                    const JVal& json) const;

private:
    ComponentRegistry() = default;
    std::unordered_map<std::string, CompType> types;

    template <class T>
    void reg(std::string name, std::string description, std::vector<PropDesc> props,
             std::function<JVal(const T&)> extraEncode = nullptr,
             std::function<void(T&, const JVal&)> extraDecode = nullptr,
             std::function<Result<void>(T&, const std::string&, const JVal&)> extraSet = nullptr) {
        CompType ct;
        ct.name = name;
        ct.description = std::move(description);
        // NOTE: do not move `props` yet - the lambdas below capture it by value.

        ct.add = [](Registry& r, Entity e) {
            if (!r.has<T>(e)) r.add<T>(e);
        };
        ct.has = [](const Registry& r, Entity e) { return r.has<T>(e); };
        ct.remove = [](Registry& r, Entity e) { r.remove<T>(e); };

        ct.toJson = [props, extraEncode](const Registry& r, Entity e) -> JVal {
            const T* c = r.get<T>(e);
            JVal o = JVal::object();
            if (!c) return o;
            for (const PropDesc& p : props) o.set(p.name, readPropValue(c, p));
            if (extraEncode) {
                JVal ex = extraEncode(*c);
                for (auto& kv : ex.o) o.set(kv.first, kv.second);
            }
            return o;
        };

        ct.applyJson = [props, extraDecode](Registry& r, Entity e, const JVal& j) {
            if (!r.has<T>(e)) r.add<T>(e);
            T* c = r.get<T>(e);
            if (!c) return;
            for (const PropDesc& p : props) {
                if (const JVal* v = j.find(p.name)) writePropValue(c, p, *v);
            }
            if (extraDecode) extraDecode(*c, j);
        };

        ct.getProp = [props, extraEncode](const Registry& r, Entity e,
                                          const std::string& key) -> JVal {
            const T* c = r.get<T>(e);
            if (!c) return JVal();
            for (const PropDesc& p : props)
                if (p.name == key) return readPropValue(c, p);
            if (extraEncode) {
                JVal ex = extraEncode(*c);
                if (const JVal* v = ex.find(key)) return *v;
            }
            return JVal();
        };

        ct.setProp = [props, extraSet](Registry& r, Entity e, const std::string& key,
                                       const JVal& v) -> Result<void> {
            T* c = r.get<T>(e);
            if (!c)
                return Result<void>::Fail("COMPONENT_MISSING",
                                          "Entity does not have this component.");
            for (const PropDesc& p : props)
                if (p.name == key) return writePropValue(c, p, v);
            if (extraSet) return extraSet(*c, key, v);
            return Result<void>::Fail("UNKNOWN_PROPERTY",
                                      "Property '" + key + "' does not exist on component.");
        };

        ct.props = std::move(props);
        types.emplace(name, std::move(ct));
    }
};

// Shorthand for offsets.
#define XEM_PROP(Type, Field, Kind, Desc) \
    PropDesc(#Field, PropType::Kind, offsetof(Type, Field), Desc)

} // namespace xem
