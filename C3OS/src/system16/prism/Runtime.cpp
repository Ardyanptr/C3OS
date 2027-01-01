#include "Prism.h"
extern "C" {
#include <lauxlib.h>
#include <lua.h>
}

namespace Prism {
static Instance& owner(lua_State* L) {
    void* context;
    lua_getallocf(L, &context);
    return *static_cast<Instance*>(context);
}

static void* allocate(void* context, void* block, size_t old, size_t n) {
    auto& v = static_cast<Instance*>(context)->view;
    if (!block) old = 0;
    if (!n) {
        free(block);
        v.used -= old;
        return nullptr;
    }
    if (n > v.limit - (v.used - old) || (n > old && ESP.getFreeHeap() < Reserve + n - old))
        return nullptr;
    void* result = realloc(block, n);
    if (result) v.used = v.used - old + n;
    return result;
}

static void budget(lua_State* L, lua_Debug* ar) {
    if (ar->event == LUA_HOOKCOUNT) luaL_error(L, "Instruction limit");
    lua_Debug frame;
    if (lua_getstack(L, 24, &frame)) luaL_error(L, "Call depth limit");
}

static int output(lua_State* L) {
    owner(L).log(luaL_checkstring(L, 1));
    return 0;
}

static int text(lua_State* L) {
    auto& c = owner(L);
    auto& v = c.view;
    if (!c.visible || v.count >= 7) return 0;
    int x = luaL_checkinteger(L, 1), y = luaL_checkinteger(L, 2);
    const char* msg = luaL_checkstring(L, 3);
    if (x < 0 || x >= 128 || y < 0 || y >= 64) return luaL_error(L, "Bad coordinates");
    Line& line = v.lines[v.count++];
    line.x = x;
    line.y = y;
    snprintf(line.text, sizeof(line.text), "%.25s", msg);
    return 0;
}

// A single bounded value per private volume. No script-provided file paths.
static int save(lua_State* L) {
    size_t size;
    const char* data = luaL_checklstring(L, 1, &size);
    if (size > 256) return luaL_error(L, "Value too large");
    File f = LittleFS.open(pathFor(Volumes, owner(L).view.id) + "/value", "w");
    lua_pushboolean(L, f && f.write((const uint8_t*)data, size) == size);
    return 1;
}

static int restore(lua_State* L) {
    char data[256];
    size_t n = 0;
    {
        File f = LittleFS.open(pathFor(Volumes, owner(L).view.id) + "/value");
        if (f && f.size() <= sizeof(data)) n = f.read((uint8_t*)data, f.size());
    }
    lua_pushlstring(L, data, n);
    return 1;
}

static void field(lua_State* L, const char* name, lua_CFunction fn) {
    lua_pushcfunction(L, fn);
    lua_setfield(L, -2, name);
}

// No standard libraries, dynamic loaders, debug hooks or protected calls.
static int init(lua_State* L) {
    uint8_t grants = owner(L).spec.grants;
    lua_register(L, "tostring", [](lua_State* s) -> int {
        luaL_tolstring(s, 1, nullptr);
        return 1;
    });
    lua_newtable(L);
    field(L, "exit", [](lua_State* s) -> int {
        owner(s).completed = true;
        return 0;
    });
    if (grants & Notify)
        field(L, "notify", [](lua_State* s) -> int {
            snprintf(owner(s).notice, sizeof(owner(s).notice), "%.25s", luaL_checkstring(s, 1));
            return 0;
        });
    if (grants & Sensor)
        field(L, "distance", [](lua_State* s) -> int {
            lua_pushinteger(s, distance());
            return 1;
        });
    if (grants & System) {
        field(L, "uptime", [](lua_State* s) -> int {
            lua_pushinteger(s, millis() / 1000);
            return 1;
        });
        field(L, "disk", [](lua_State* s) -> int {
            lua_pushinteger(s, LittleFS.usedBytes());
            lua_pushinteger(s, LittleFS.totalBytes());
            return 2;
        });
    }
    field(L, "log", output);
    if (grants & System)
        field(L, "heap", [](lua_State* s) -> int {
            lua_pushinteger(s, ESP.getFreeHeap());
            return 1;
        });
    if (grants & Storage) {
        field(L, "save", save);
        field(L, "load", restore);
    }
    if (grants & Screen) {
        lua_newtable(L);
        field(L, "text", text);
        field(L, "clear", [](lua_State* s) -> int {
            owner(s).view.count = 0;
            return 0;
        });
        lua_setfield(L, -2, "display");
    }
    lua_setglobal(L, "prism");
    return 0;
}

static bool check(Instance& c, int result) {
    if (result == LUA_OK) return true;
    auto* L = static_cast<lua_State*>(c.vm);
    const char* msg = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : nullptr;
    c.log(msg ? msg : "Lua error");
    lua_pop(L, 1);
    return false;
}

static int invoke(lua_State* L) {
    const char** args = static_cast<const char**>(lua_touserdata(L, 1));
    lua_getglobal(L, args[0]);
    if (!lua_isnil(L, -1)) {
        if (args[1]) lua_pushstring(L, args[1]);
        lua_call(L, args[1] ? 1 : 0, 0);
    }
    return 0;
}

bool luaCall(Instance& c, const char* callback, const char* arg) {
    auto* L = static_cast<lua_State*>(c.vm);
    const char* args[] = {callback, arg};
    lua_sethook(L, budget, LUA_MASKCOUNT | LUA_MASKCALL, c.spec.budget);
    lua_pushcfunction(L, invoke);
    lua_pushlightuserdata(L, args);
    return check(c, lua_pcall(L, 1, 0, 0));
}

bool luaStart(Instance& c) {
#if LUA_VERSION_NUM >= 505
    auto* L = lua_newstate(allocate, &c, esp_random());
#else
    auto* L = lua_newstate(allocate, &c);
#endif
    if (!L) return false;
    c.vm = L;
    lua_pushcfunction(L, init);
    if (!check(c, lua_pcall(L, 0, 0, 0))) return false;
    File f = LittleFS.open(pathFor(Images, c.spec.id) + "/" + c.spec.entry);
    if (!f || !f.size() || f.size() > 16384) return false;
    struct Reader {
        File* file;
        char data[256];
    } reader{&f, {}};
    int result = lua_load(
        L,
        [](lua_State*, void* p, size_t* n) -> const char* {
            auto& r = *static_cast<Reader*>(p);
            *n = r.file->read((uint8_t*)r.data, sizeof(r.data));
            return *n ? r.data : nullptr;
        },
        &reader, "=app", "t");
    if (!check(c, result)) return false;
    lua_sethook(L, budget, LUA_MASKCOUNT | LUA_MASKCALL, c.spec.budget);
    return check(c, lua_pcall(L, 0, 0, 0)) && luaCall(c, "onStart");
}

void luaStop(Instance& c) {
    lua_close(static_cast<lua_State*>(c.vm));
    c.vm = nullptr;
}

}  // namespace Prism
