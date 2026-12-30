#include "scripting/LuaEngine.h"
#include "core/Log.h"

extern "C" {
#include "lua.h"
#include "lualib.h"
#include "lauxlib.h"
}

namespace xem {

void* LuaEngine::luaAlloc(void* ud, void* ptr, size_t osize, size_t nsize) {
    AllocState* a = static_cast<AllocState*>(ud);
    if (nsize == 0) {
        if (ptr) {
            free(ptr);
            a->used -= osize;
        }
        return nullptr;
    }
    size_t old = ptr ? osize : 0;
    size_t next = a->used - old + nsize;
    if (next > a->limit) return nullptr;
    void* p = realloc(ptr, nsize);
    if (p) a->used = next;
    return p;
}

static void luaHookImpl(lua_State* L, lua_Debug*) {
    LuaEngine** selfPtr = static_cast<LuaEngine**>(lua_getextraspace(L));
    LuaEngine* self = selfPtr ? *selfPtr : nullptr;
    if (self && self->deadlineExceeded()) {
        self->notifyTimeout();
        luaL_error(L, "XEM_SCRIPT_TIMEOUT: script exceeded its execution deadline");
    }
}

LuaEngine::LuaEngine(size_t memoryLimitBytes) {
    alloc.limit = memoryLimitBytes;
    L = lua_newstate(luaAlloc, &alloc);
    if (!L) {
        XEM_ERR("lua", "Failed to create Lua state (memory limit?)");
        return;
    }
    *static_cast<LuaEngine**>(lua_getextraspace(L)) = this;

    // Open only the safe libraries.
    const luaL_Reg safeLibs[] = {
        {LUA_GNAME, luaopen_base},
        {LUA_TABLIBNAME, luaopen_table},
        {LUA_STRLIBNAME, luaopen_string},
        {LUA_MATHLIBNAME, luaopen_math},
        {LUA_UTF8LIBNAME, luaopen_utf8},
        {LUA_COLIBNAME, luaopen_coroutine},
        {nullptr, nullptr}};
    for (const luaL_Reg* lib = safeLibs; lib->func; ++lib) {
        luaL_requiref(L, lib->name, lib->func, 1);
        lua_pop(L, 1);
    }
    // Remove code-loading / OS escape hatches from base.
    for (const char* name : {"dofile", "loadfile", "load", "require"}) {
        lua_pushnil(L);
        lua_setglobal(L, name);
    }
    lua_sethook(L, luaHookImpl, LUA_MASKCOUNT, 4000);
}

LuaEngine::~LuaEngine() {
    if (L) lua_close(L);
}

void LuaEngine::setDeadline(u64 microsecondsFromNow) {
    deadline = microsecondsFromNow ? nowMicros() + microsecondsFromNow : 0;
    timeoutFlag = false;
}

Result<void> LuaEngine::checkSyntax(const std::string& source, const std::string& name) {
    if (!L) return Result<void>::Fail("SCRIPT_NO_STATE", "Lua state unavailable.");
    int r = luaL_loadbufferx(L, source.data(), source.size(), name.c_str(), nullptr);
    if (r != LUA_OK) {
        std::string msg = lua_tostring(L, -1) ? lua_tostring(L, -1) : "syntax error";
        lua_pop(L, 1);
        return Result<void>::Fail("SCRIPT_SYNTAX_ERROR", msg,
                                  "Fix the Lua syntax error and call script.compile again.");
    }
    lua_pop(L, 1);
    return Result<void>::Ok();
}

Result<void> LuaEngine::doString(const std::string& source, const std::string& name) {
    if (!L) return Result<void>::Fail("SCRIPT_NO_STATE", "Lua state unavailable.");
    int r = luaL_loadbufferx(L, source.data(), source.size(), name.c_str(), nullptr);
    if (r != LUA_OK) {
        std::string msg = lua_tostring(L, -1) ? lua_tostring(L, -1) : "compile error";
        lua_pop(L, 1);
        return Result<void>::Fail("SCRIPT_COMPILE_ERROR", msg);
    }
    r = lua_pcall(L, 0, LUA_MULTRET, 0);
    if (r != LUA_OK) {
        std::string msg = lua_tostring(L, -1) ? lua_tostring(L, -1) : "runtime error";
        lua_pop(L, 1);
        return Result<void>::Fail("SCRIPT_RUNTIME_ERROR", msg);
    }
    return Result<void>::Ok();
}

JVal LuaEngine::toJson(lua_State* L, int index) {
    int abs = lua_absindex(L, index);
    int type = lua_type(L, abs);
    switch (type) {
        case LUA_TNIL: return JVal();
        case LUA_TBOOLEAN: return JVal(lua_toboolean(L, abs) != 0);
        case LUA_TNUMBER: return JVal(lua_tonumber(L, abs));
        case LUA_TSTRING: return JVal(std::string(lua_tostring(L, abs)));
        case LUA_TTABLE: break;
        default: return JVal(std::string("<") + lua_typename(L, type) + ">");
    }

    struct Entry {
        bool intKey;
        long iKey;
        std::string sKey;
        JVal value;
    };
    std::vector<Entry> entries;
    bool arrayLike = true;
    long maxInt = 0;

    lua_pushnil(L);
    while (lua_next(L, abs) != 0) {
        Entry e;
        if (lua_isinteger(L, -2)) {
            e.intKey = true;
            e.iKey = (long)lua_tointeger(L, -2);
            maxInt = std::max(maxInt, e.iKey);
            if (e.iKey < 1) arrayLike = false;
        } else if (lua_type(L, -2) == LUA_TSTRING) {
            e.intKey = false;
            e.sKey = lua_tostring(L, -2);
            arrayLike = false;
        } else {
            e.intKey = false;
            e.sKey = "?";
            arrayLike = false;
        }
        e.value = toJson(L, -1);
        entries.push_back(std::move(e));
        lua_pop(L, 1);
    }

    if (arrayLike && maxInt == (long)entries.size()) {
        std::sort(entries.begin(), entries.end(),
                  [](const Entry& a, const Entry& b) { return a.iKey < b.iKey; });
        JVal arr = JVal::array();
        for (auto& e : entries) arr.push(std::move(e.value));
        return arr;
    }

    JVal obj = JVal::object();
    for (auto& e : entries) {
        std::string key = e.intKey ? std::to_string(e.iKey) : e.sKey;
        obj.set(key, std::move(e.value));
    }
    return obj;
}

} // namespace xem
