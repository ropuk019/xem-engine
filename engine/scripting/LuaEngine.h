#pragma once
#include "core/Common.h"
#include "core/Json.h"

struct lua_State;

namespace xem {

// Sandboxed Lua 5.4 runtime. Only safe standard libraries are opened
// (base/table/string/math/utf8/coroutine); io/os/debug/package are absent
// and dofile/loadfile are removed. A capped allocator enforces a memory
// limit and an instruction hook enforces an execution deadline.
class LuaEngine {
public:
    explicit LuaEngine(size_t memoryLimitBytes = 64u * 1024 * 1024);
    ~LuaEngine();
    LuaEngine(const LuaEngine&) = delete;
    LuaEngine& operator=(const LuaEngine&) = delete;

    lua_State* state() { return L; }
    size_t memoryUsed() const { return alloc.used; }
    size_t memoryLimit() const { return alloc.limit; }

    // Sets a wall-clock deadline relative to now (microseconds). 0 disables.
    void setDeadline(u64 microsecondsFromNow);
    void clearDeadline() { deadline = 0; timeoutFlag = false; }
    bool timedOut() const { return timeoutFlag; }
    void notifyTimeout() { timeoutFlag = true; }
    bool deadlineExceeded() const { return deadline != 0 && nowMicros() > deadline; }

    // Parses without executing (used by script.compile / validation).
    Result<void> checkSyntax(const std::string& source, const std::string& name = "script");
    Result<void> doString(const std::string& source, const std::string& name = "chunk");

    // Converts the Lua value at stack index to JSON (tables -> arrays/objects).
    static JVal toJson(lua_State* L, int index);

private:
    struct AllocState {
        size_t used = 0;
        size_t limit;
    };
    AllocState alloc;
    lua_State* L = nullptr;
    u64 deadline = 0;
    bool timeoutFlag = false;

    static void* luaAlloc(void* ud, void* ptr, size_t osize, size_t nsize);
};

} // namespace xem
