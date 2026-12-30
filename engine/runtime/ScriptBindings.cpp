#include "runtime/Engine.h"
#include "core/Fs.h"
#include "core/Log.h"

extern "C" {
#include "lua.h"
#include "lualib.h"
#include "lauxlib.h"
}

namespace xem {

// ---------------------------------------------------------------------------
// Lua <-> engine helpers
// ---------------------------------------------------------------------------
static Engine* eng(lua_State* L) {
    return static_cast<Engine*>(lua_touserdata(L, lua_upvalueindex(1)));
}

static void pushJVal(lua_State* L, const JVal& v) {
    switch (v.type) {
        case JVal::Null: lua_pushnil(L); break;
        case JVal::Bool: lua_pushboolean(L, v.b); break;
        case JVal::Num: lua_pushnumber(L, v.n); break;
        case JVal::Str: lua_pushstring(L, v.s.c_str()); break;
        case JVal::Arr: {
            lua_newtable(L);
            for (size_t i = 0; i < v.a.size(); ++i) {
                pushJVal(L, v.a[i]);
                lua_rawseti(L, -2, (lua_Integer)i + 1);
            }
            break;
        }
        case JVal::Obj: {
            lua_newtable(L);
            for (auto& kv : v.o) {
                pushJVal(L, kv.second);
                lua_setfield(L, -2, kv.first.c_str());
            }
            break;
        }
    }
}

static Vec3 readVec3(lua_State* L, int idx) {
    Vec3 v;
    if (lua_istable(L, idx)) {
        lua_geti(L, idx, 1); v.x = (float)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_geti(L, idx, 2); v.y = (float)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_geti(L, idx, 3); v.z = (float)lua_tonumber(L, -1); lua_pop(L, 1);
        if (v.x == 0 && v.y == 0 && v.z == 0) {
            lua_getfield(L, idx, "x"); v.x = (float)lua_tonumber(L, -1); lua_pop(L, 1);
            lua_getfield(L, idx, "y"); v.y = (float)lua_tonumber(L, -1); lua_pop(L, 1);
            lua_getfield(L, idx, "z"); v.z = (float)lua_tonumber(L, -1); lua_pop(L, 1);
        }
    }
    return v;
}

static void pushVec3(lua_State* L, const Vec3& v) {
    lua_newtable(L);
    lua_pushnumber(L, v.x); lua_rawseti(L, -2, 1);
    lua_pushnumber(L, v.y); lua_rawseti(L, -2, 2);
    lua_pushnumber(L, v.z); lua_rawseti(L, -2, 3);
}

static Entity checkEntity(lua_State* L, int idx, Engine& e) {
    if (lua_isnumber(L, idx)) return Entity{(u32)lua_tointeger(L, idx)};
    if (lua_isstring(L, idx)) return e.scene.resolveEntity(lua_tostring(L, idx));
    if (lua_istable(L, idx)) {
        lua_getfield(L, idx, "id");
        if (lua_isnumber(L, -1)) {
            Entity en{(u32)lua_tointeger(L, -1)};
            lua_pop(L, 1);
            return en;
        }
        lua_pop(L, 1);
        lua_getfield(L, idx, "entity_id");
        if (lua_isstring(L, -1)) {
            Entity en = e.scene.resolveEntity(lua_tostring(L, -1));
            lua_pop(L, 1);
            return en;
        }
        lua_pop(L, 1);
    }
    return INVALID_ENTITY;
}

static int l_log(lua_State* L) {
    Engine* e = eng(L);
    int n = lua_gettop(L);
    std::string msg;
    for (int i = 1; i <= n; ++i) {
        if (lua_isstring(L, i)) msg += lua_tostring(L, i);
        else {
            luaL_tolstring(L, i, nullptr);
            msg += lua_tostring(L, -1);
            lua_pop(L, 1);
        }
        if (i < n) msg += "\t";
    }
    if (e) e->scriptLog(msg);
    return 0;
}

static int l_time(lua_State* L) { lua_pushnumber(L, eng(L)->elapsed); return 1; }
static int l_frame(lua_State* L) { lua_pushinteger(L, eng(L)->frameCount); return 1; }

// ---- entity ---------------------------------------------------------------
static int l_entityFind(lua_State* L) {
    Engine* e = eng(L);
    Entity en = e->scene.resolveEntity(luaL_checkstring(L, 1));
    if (!en.valid()) lua_pushnil(L);
    else lua_pushinteger(L, en.id);
    return 1;
}
static int l_entityCreate(lua_State* L) {
    Engine* e = eng(L);
    std::string name = luaL_optstring(L, 1, "Entity");
    Entity en = e->scene.createEntity(name);
    lua_pushinteger(L, en.id);
    return 1;
}
static int l_entityDestroy(lua_State* L) {
    Engine* e = eng(L);
    Entity en = checkEntity(L, 1, *e);
    if (en.valid()) e->scene.destroyEntity(en);
    return 0;
}
static int l_entityList(lua_State* L) {
    Engine* e = eng(L);
    lua_newtable(L);
    int i = 1;
    for (Entity en : e->scene.registry.allEntities()) {
        lua_newtable(L);
        lua_pushinteger(L, en.id); lua_setfield(L, -2, "id");
        lua_pushstring(L, e->scene.registry.getName(en).c_str()); lua_setfield(L, -2, "name");
        lua_seti(L, -2, i++);
    }
    return 1;
}
static int l_entityExists(lua_State* L) {
    Engine* e = eng(L);
    Entity en = checkEntity(L, 1, *e);
    lua_pushboolean(L, en.valid() && e->scene.registry.alive(en));
    return 1;
}

// ---- transform ------------------------------------------------------------
static int l_tfGetPos(lua_State* L) {
    Engine* e = eng(L);
    Entity en = checkEntity(L, 1, *e);
    auto* t = e->scene.registry.get<Transform>(en);
    if (!t) { lua_pushnil(L); return 1; }
    pushVec3(L, t->position);
    return 1;
}
static int l_tfSetPos(lua_State* L) {
    Engine* e = eng(L);
    Entity en = checkEntity(L, 1, *e);
    auto* t = e->scene.registry.get<Transform>(en);
    if (t) {
        if (lua_gettop(L) >= 4 && lua_isnumber(L, 2))
            t->position = {(float)lua_tonumber(L, 2), (float)lua_tonumber(L, 3),
                           (float)lua_tonumber(L, 4)};
        else
            t->position = readVec3(L, 2);
    }
    return 0;
}
static int l_tfGetRot(lua_State* L) {
    Engine* e = eng(L);
    auto* t = e->scene.registry.get<Transform>(checkEntity(L, 1, *e));
    if (!t) { lua_pushnil(L); return 1; }
    pushVec3(L, t->rotation);
    return 1;
}
static int l_tfSetRot(lua_State* L) {
    Engine* e = eng(L);
    auto* t = e->scene.registry.get<Transform>(checkEntity(L, 1, *e));
    if (t) t->rotation = lua_gettop(L) >= 4 && lua_isnumber(L, 2)
                             ? Vec3{(float)lua_tonumber(L, 2), (float)lua_tonumber(L, 3),
                                    (float)lua_tonumber(L, 4)}
                             : readVec3(L, 2);
    return 0;
}
static int l_tfGetScale(lua_State* L) {
    Engine* e = eng(L);
    auto* t = e->scene.registry.get<Transform>(checkEntity(L, 1, *e));
    if (!t) { lua_pushnil(L); return 1; }
    pushVec3(L, t->scale);
    return 1;
}
static int l_tfSetScale(lua_State* L) {
    Engine* e = eng(L);
    auto* t = e->scene.registry.get<Transform>(checkEntity(L, 1, *e));
    if (t) t->scale = readVec3(L, 2);
    return 0;
}

// ---- components -----------------------------------------------------------
static int l_compGet(lua_State* L) {
    Engine* e = eng(L);
    Entity en = checkEntity(L, 1, *e);
    std::string type = luaL_checkstring(L, 2);
    JVal j = ComponentRegistry::instance().componentToJson(e->scene.registry, en, type);
    if (j.type == JVal::Null) lua_pushnil(L);
    else pushJVal(L, j);
    return 1;
}
static int l_compSet(lua_State* L) {
    Engine* e = eng(L);
    Entity en = checkEntity(L, 1, *e);
    std::string type = luaL_checkstring(L, 2);
    std::string key = luaL_checkstring(L, 3);
    JVal value = LuaEngine::toJson(L, 4);
    auto r = ComponentRegistry::instance().get(type)
                 ? ComponentRegistry::instance().get(type)->setProp(e->scene.registry, en, key, value)
                 : Result<void>::Fail("NO_COMP", "unknown component");
    if (!r) luaL_error(L, "%s", r.error.message.c_str());
    return 0;
}
static int l_compAdd(lua_State* L) {
    Engine* e = eng(L);
    Entity en = checkEntity(L, 1, *e);
    std::string type = luaL_checkstring(L, 2);
    auto* ct = ComponentRegistry::instance().get(type);
    if (!ct) luaL_error(L, "unknown component %s", type.c_str());
    ct->add(e->scene.registry, en);
    return 0;
}

// ---- input ----------------------------------------------------------------
static int l_inputDown(lua_State* L) {
    lua_pushboolean(L, eng(L)->input.actionDown(luaL_checkstring(L, 1)));
    return 1;
}
static int l_inputPressed(lua_State* L) {
    lua_pushboolean(L, eng(L)->input.actionPressed(luaL_checkstring(L, 1)));
    return 1;
}
static int l_inputAxis(lua_State* L) {
    Vec2 a = eng(L)->input.moveAxis();
    lua_pushnumber(L, a.x);
    lua_pushnumber(L, a.y);
    return 2;
}

// ---- character / physics / nav -------------------------------------------
static int l_charMove(lua_State* L) {
    Engine* e = eng(L);
    Entity en = checkEntity(L, 1, *e);
    float x = (float)luaL_optnumber(L, 2, 0);
    float z = (float)luaL_optnumber(L, 3, 0);
    bool jump = lua_toboolean(L, 4);
    e->physics.moveCharacter(e->scene, en, {x, 0, z}, jump, e->currentDt);
    return 0;
}
static int l_raycast(lua_State* L) {
    Engine* e = eng(L);
    Vec3 o = readVec3(L, 1), d = readVec3(L, 2);
    float maxD = (float)luaL_optnumber(L, 3, 100);
    RayHit hit = e->physics.raycast(e->scene, o, d, maxD);
    if (!hit.hit) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    lua_pushinteger(L, hit.entity); lua_setfield(L, -2, "entity");
    lua_pushnumber(L, hit.distance); lua_setfield(L, -2, "distance");
    pushVec3(L, hit.point); lua_setfield(L, -2, "point");
    pushVec3(L, hit.normal); lua_setfield(L, -2, "normal");
    return 1;
}
static int l_navPath(lua_State* L) {
    Engine* e = eng(L);
    Vec3 s = readVec3(L, 1), g = readVec3(L, 2);
    auto path = e->nav.findPath(s, g);
    lua_newtable(L);
    for (size_t i = 0; i < path.size(); ++i) {
        pushVec3(L, path[i]);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}

// ---- health / inventory ---------------------------------------------------
static int l_healthGet(lua_State* L) {
    Engine* e = eng(L);
    auto* h = e->scene.registry.get<HealthComp>(checkEntity(L, 1, *e));
    if (!h) { lua_pushnumber(L, 0); return 1; }
    lua_pushnumber(L, h->current);
    lua_pushnumber(L, h->max);
    return 2;
}
static int l_healthSet(lua_State* L) {
    Engine* e = eng(L);
    auto* h = e->scene.registry.get<HealthComp>(checkEntity(L, 1, *e));
    if (h) h->current = clampv((float)luaL_checknumber(L, 2), 0.f, h->max);
    return 0;
}
static int l_damage(lua_State* L) {
    Engine* e = eng(L);
    Entity target = checkEntity(L, 1, *e);
    float amount = (float)luaL_checknumber(L, 2);
    auto* h = e->scene.registry.get<HealthComp>(target);
    if (h && !h->invincible) h->current = clampv(h->current - amount, 0.f, h->max);
    lua_pushnumber(L, h ? h->current : 0);
    return 1;
}
static InventoryComp* inventoryOf(Engine& e, Entity en) {
    auto* inv = e.scene.registry.get<InventoryComp>(en);
    if (!inv) inv = &e.scene.registry.add<InventoryComp>(en);
    return inv;
}
static int l_invAdd(lua_State* L) {
    Engine* e = eng(L);
    Entity en = checkEntity(L, 1, *e);
    std::string id = luaL_checkstring(L, 2);
    int count = (int)luaL_optinteger(L, 3, 1);
    auto* inv = inventoryOf(*e, en);
    for (auto& it : inv->items) if (it.id == id) { it.count += count; return 0; }
    inv->items.push_back({id, count});
    return 0;
}
static int l_invCount(lua_State* L) {
    Engine* e = eng(L);
    Entity en = checkEntity(L, 1, *e);
    std::string id = luaL_checkstring(L, 2);
    int n = 0;
    if (auto* inv = e->scene.registry.get<InventoryComp>(en))
        for (auto& it : inv->items) if (it.id == id) n += it.count;
    lua_pushinteger(L, n);
    return 1;
}

// ---- audio ----------------------------------------------------------------
static int l_audioPlay(lua_State* L) {
    Engine* e = eng(L);
    std::string clip = luaL_checkstring(L, 1);
    AudioPlayOptions opts;
    if (lua_istable(L, 2)) {
        lua_getfield(L, 2, "volume"); if (lua_isnumber(L, -1)) opts.volume = lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, 2, "loop"); if (lua_isboolean(L, -1)) opts.loop = lua_toboolean(L, -1); lua_pop(L, 1);
        lua_getfield(L, 2, "spatial"); if (lua_isboolean(L, -1)) opts.spatial = lua_toboolean(L, -1); lua_pop(L, 1);
        lua_getfield(L, 2, "x"); if (lua_isnumber(L, -1)) { opts.spatial = true; opts.position.x = lua_tonumber(L, -1); } lua_pop(L, 1);
        lua_getfield(L, 2, "y"); if (lua_isnumber(L, -1)) opts.position.y = lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, 2, "z"); if (lua_isnumber(L, -1)) opts.position.z = lua_tonumber(L, -1); lua_pop(L, 1);
    }
    e->audio.play(clip, opts);
    return 0;
}

// ---- UI -------------------------------------------------------------------
static int l_uiSetText(lua_State* L) {
    Engine* e = eng(L);
    std::string target = luaL_checkstring(L, 1);
    std::string text = luaL_checkstring(L, 2);
    Entity en = e->scene.resolveEntity(target);
    if (auto* ui = e->scene.registry.get<UIElementComp>(en)) ui->text = text;
    return 0;
}
static int l_uiSetVisible(lua_State* L) {
    Engine* e = eng(L);
    Entity en = checkEntity(L, 1, *e);
    bool vis = lua_toboolean(L, 2);
    if (auto* ui = e->scene.registry.get<UIElementComp>(en)) ui->visible = vis;
    return 0;
}

// ---- game flow / debug ----------------------------------------------------
static int l_gameWin(lua_State* L) { eng(L)->gameState = "won"; return 0; }
static int l_gameLose(lua_State* L) { eng(L)->gameState = "lost"; return 0; }
static int l_gameState(lua_State* L) { lua_pushstring(L, eng(L)->gameState.c_str()); return 1; }
static int l_gameRestart(lua_State* L) { eng(L)->restartRequested = true; return 0; }
static int l_worldSetTimeOfDay(lua_State* L) {
    eng(L)->renderer.timeOfDay = clampv((float)luaL_checknumber(L, 1), 0.f, 1.f);
    return 0;
}
static int l_worldGetTimeOfDay(lua_State* L) {
    lua_pushnumber(L, eng(L)->renderer.timeOfDay);
    return 1;
}
static int l_debugLine(lua_State* L) {
    Engine* e = eng(L);
    Vec3 a = readVec3(L, 1), b = readVec3(L, 2);
    e->renderer.debug.line(a, b);
    return 0;
}
static int l_debugText(lua_State* L) {
    Engine* e = eng(L);
    Vec3 p = readVec3(L, 1);
    e->renderer.debug.text(p, luaL_checkstring(L, 2));
    return 0;
}

// ---- registration ---------------------------------------------------------
static void reg(lua_State* L, Engine* e, const char* name, lua_CFunction fn) {
    lua_pushlightuserdata(L, e);
    lua_pushcclosure(L, fn, 1);
    lua_setfield(L, -2, name);
}

void Engine::registerBindings() {
    lua_State* L = lua->state();

    // Route print() into the engine log so stdout stays JSON-clean.
    lua_pushlightuserdata(L, this);
    lua_pushcclosure(L, [](lua_State* LL) -> int {
        Engine* e = static_cast<Engine*>(lua_touserdata(LL, lua_upvalueindex(1)));
        int n = lua_gettop(LL);
        std::string msg;
        for (int i = 1; i <= n; ++i) {
            if (lua_isstring(LL, i)) msg += lua_tostring(LL, i);
            else { luaL_tolstring(LL, i, nullptr); msg += lua_tostring(LL, -1); lua_pop(LL, 1); }
            if (i < n) msg += " ";
        }
        if (e) e->scriptLog(msg);
        return 0;
    }, 1);
    lua_setglobal(L, "print");

    lua_newtable(L); // xem

    reg(L, this, "log", l_log);
    reg(L, this, "time", l_time);
    reg(L, this, "frame", l_frame);

    // xem.project
    lua_newtable(L);
    reg(L, this, "name", [](lua_State* LL) -> int {
        lua_pushstring(LL, eng(LL)->manifest.name().c_str());
        return 1;
    });
    lua_setfield(L, -2, "project");

    // xem.entity
    lua_newtable(L);
    reg(L, this, "find", l_entityFind);
    reg(L, this, "create", l_entityCreate);
    reg(L, this, "destroy", l_entityDestroy);
    reg(L, this, "list", l_entityList);
    reg(L, this, "exists", l_entityExists);
    lua_setfield(L, -2, "entity");

    // xem.transform
    lua_newtable(L);
    reg(L, this, "getPosition", l_tfGetPos);
    reg(L, this, "setPosition", l_tfSetPos);
    reg(L, this, "getRotation", l_tfGetRot);
    reg(L, this, "setRotation", l_tfSetRot);
    reg(L, this, "getScale", l_tfGetScale);
    reg(L, this, "setScale", l_tfSetScale);
    lua_setfield(L, -2, "transform");

    // xem.component
    lua_newtable(L);
    reg(L, this, "get", l_compGet);
    reg(L, this, "set", l_compSet);
    reg(L, this, "add", l_compAdd);
    lua_setfield(L, -2, "component");

    // xem.input
    lua_newtable(L);
    reg(L, this, "down", l_inputDown);
    reg(L, this, "pressed", l_inputPressed);
    reg(L, this, "axis", l_inputAxis);
    lua_setfield(L, -2, "input");

    // xem.character
    lua_newtable(L);
    reg(L, this, "move", l_charMove);
    lua_setfield(L, -2, "character");

    // xem.physics
    lua_newtable(L);
    reg(L, this, "raycast", l_raycast);
    lua_setfield(L, -2, "physics");

    // xem.nav
    lua_newtable(L);
    reg(L, this, "findPath", l_navPath);
    lua_setfield(L, -2, "nav");

    // xem.health
    lua_newtable(L);
    reg(L, this, "get", l_healthGet);
    reg(L, this, "set", l_healthSet);
    reg(L, this, "damage", l_damage);
    lua_setfield(L, -2, "health");

    // xem.inventory
    lua_newtable(L);
    reg(L, this, "add", l_invAdd);
    reg(L, this, "count", l_invCount);
    lua_setfield(L, -2, "inventory");

    // xem.audio
    lua_newtable(L);
    reg(L, this, "play", l_audioPlay);
    lua_setfield(L, -2, "audio");

    // xem.ui
    lua_newtable(L);
    reg(L, this, "setText", l_uiSetText);
    reg(L, this, "setVisible", l_uiSetVisible);
    lua_setfield(L, -2, "ui");

    // xem.game
    lua_newtable(L);
    reg(L, this, "win", l_gameWin);
    reg(L, this, "lose", l_gameLose);
    reg(L, this, "state", l_gameState);
    reg(L, this, "restart", l_gameRestart);
    lua_setfield(L, -2, "game");

    // xem.world
    lua_newtable(L);
    reg(L, this, "setTimeOfDay", l_worldSetTimeOfDay);
    reg(L, this, "getTimeOfDay", l_worldGetTimeOfDay);
    lua_setfield(L, -2, "world");

    // xem.debug
    lua_newtable(L);
    reg(L, this, "line", l_debugLine);
    reg(L, this, "text", l_debugText);
    lua_setfield(L, -2, "debug");

    lua_setglobal(L, "xem");
}

// ---------------------------------------------------------------------------
// Script lifecycle
// ---------------------------------------------------------------------------
void Engine::startScripts() {
    lua_State* L = lua->state();
    for (Entity e : scene.registry.allEntities()) {
        auto* sc = scene.registry.get<ScriptComp>(e);
        if (!sc || !sc->enabled || sc->path.empty()) continue;

        std::string abs = fs::join(manifest.root, sc->path);
        auto src = fs::readText(abs);
        if (!src) {
            diagnostics.error("XEM-SCRIPT-001", "scripting", "Missing script: " + sc->path,
                              "Create the file or fix the Script path.", entityHandle(e));
            continue;
        }
        lua->setDeadline(100 * 1000);
        int r = luaL_loadbufferx(L, src.value.data(), src.value.size(), sc->path.c_str(), nullptr);
        if (r != LUA_OK) {
            std::string err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "compile error";
            diagnostics.error("XEM-SCRIPT-002", "scripting", err, "Fix the Lua syntax.",
                              entityHandle(e), sc->path);
            XEM_WARN("script", sc->path + ": " + err);
            lua_pop(L, 1);
            continue;
        }
        r = lua_pcall(L, 0, 1, 0);
        if (r != LUA_OK) {
            std::string err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "runtime error";
            diagnostics.error("XEM-SCRIPT-003", "scripting", err, "", entityHandle(e), sc->path);
            XEM_WARN("script", sc->path + " start: " + err);
            lua_pop(L, 1);
            continue;
        }
        if (!lua_istable(L, -1)) {
            lua_pop(L, 1);
            lua_newtable(L);
        }
        lua_pushinteger(L, e.id);
        lua_setfield(L, -2, "entity");
        // Scripts conventionally define global Start/Update/OnCollision.
        // Copy any missing handlers from the globals into the instance table
        // (before this, updateScripts found no Update and nothing ever ran).
        for (const char* fn : {"Start", "Update", "OnCollision"}) {
            lua_getfield(L, -1, fn);
            bool present = lua_isfunction(L, -1);
            lua_pop(L, 1);
            if (!present) {
                lua_getglobal(L, fn);
                if (lua_isfunction(L, -1)) lua_setfield(L, -2, fn);
                else lua_pop(L, 1);
            }
        }

        // Call Start(self) if present.
        lua_getfield(L, -1, "Start");
        if (lua_isfunction(L, -1)) {
            lua_pushvalue(L, -2);
            if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
                std::string err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "Start error";
                XEM_WARN("script", sc->path + " Start: " + err);
                lua_pop(L, 1);
            }
        } else lua_pop(L, 1);

        int ref = luaL_ref(L, LUA_REGISTRYINDEX); // pops the instance table
        scriptRefs[e.id] = ref;
    }
}

void Engine::updateScripts(float dt) {
    if (!lua) return;
    lua_State* L = lua->state();
    for (auto& [id, ref] : scriptRefs) {
        Entity e{id};
        if (!scene.registry.alive(e)) continue;
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref); // instance table
        if (!lua_istable(L, -1)) { lua_pop(L, 1); continue; }

        lua_getfield(L, -1, "Update");
        if (lua_isfunction(L, -1)) {
            lua_pushvalue(L, -2); // self
            lua_pushnumber(L, dt);
            if (lua_pcall(L, 2, 0, 0) != LUA_OK) {
                std::string err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "Update error";
                XEM_WARN("script", "entity_" + std::to_string(id) + " Update: " + err);
                diagnostics.error("XEM-SCRIPT-RT", "scripting", err, "",
                                  "entity_" + std::to_string(id));
                lua_pop(L, 1);
            }
        } else lua_pop(L, 1);
        lua_pop(L, 1); // instance table
    }
}

void Engine::dispatchCollision(Entity scriptEntity, Entity other, bool trigger) {
    if (!lua || !scriptRefs.count(scriptEntity.id)) return;
    lua_State* L = lua->state();
    int ref = scriptRefs[scriptEntity.id];
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    lua_getfield(L, -1, "OnCollision");
    if (lua_isfunction(L, -1)) {
        lua_pushvalue(L, -2);
        lua_pushinteger(L, other.id);
        lua_pushboolean(L, trigger);
        if (lua_pcall(L, 3, 0, 0) != LUA_OK) {
            std::string err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "collision error";
            XEM_WARN("script", "OnCollision: " + err);
            lua_pop(L, 1);
        }
    } else lua_pop(L, 1);
    lua_pop(L, 1);
}

} // namespace xem
