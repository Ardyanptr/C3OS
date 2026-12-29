/* Host smoke test. Only the snapshot files passed by the publisher are readable. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

static size_t used;
static void *limited(void *ud, void *ptr, size_t old, size_t size) {
    (void)ud;
    if (!ptr) old = 0;
    if (!size) {
        free(ptr);
        used -= old;
        return NULL;
    }
    if (size > 1024 * 1024 - (used - old)) return NULL;
    void *out = realloc(ptr, size);
    if (out) used = used - old + size;
    return out;
}
static void runaway(lua_State *L, lua_Debug *ar) {
    (void)L; (void)ar;
    fputs("Boot exceeded 1 million Lua instructions\n", stderr);
    exit(2);
}
static int read_file(lua_State *L) {
    const char *path = luaL_checkstring(L, 1);
    lua_getfield(L, LUA_REGISTRYINDEX, path);
    return 1;
}
static int load_file(lua_State *L, const char *name) {
    FILE *file = fopen(name + 1, "rb");
    if (!file) return 0;
    static char buf[262145];
    size_t len = fread(buf, 1, sizeof(buf), file);
    int ok = len && len < sizeof(buf) && !ferror(file);
    fclose(file);
    if (!ok) return 0;
    lua_pushlstring(L, buf, len);
    lua_setfield(L, LUA_REGISTRYINDEX, name);
    if (luaL_loadbufferx(L, buf, len, name, "t")) {
        fprintf(stderr, "%s\n", lua_tostring(L, -1));
        return 0;
    }
    lua_pop(L, 1);
    return 1;
}
int main(int argc, char **argv) {
    lua_State *L = lua_newstate(limited, NULL, 1);
    if (!L) return 1;
    luaL_requiref(L, "_G", luaopen_base, 1);
    luaL_requiref(L, "string", luaopen_string, 1);
    luaL_requiref(L, "table", luaopen_table, 1);
    luaL_requiref(L, "math", luaopen_math, 1);
    lua_settop(L, 0);
    lua_pushcfunction(L, read_file);
    lua_setglobal(L, "snapshot");
    for (int i=1; i<argc; ++i)
        if (!load_file(L, argv[i])) return 1;

    lua_sethook(L, runaway, LUA_MASKCOUNT, 1000000);
    const char *test =
        "local source,compile,check,log=snapshot,load,assert,print\n"
        "snapshot=nil; dofile=nil; loadfile=nil; string.dump=nil\n"
        "local seen,bad,now={},false,0\n"
        "function load(s,n,m,e) if e==nil then e=_G end return compile(s,n,'t',e) end\n"
        "function c3_file_read(p) seen[p]=true; return source(p) end\n"
        "function c3_file_exists(p) return p=='/cfg/update.json' or source(p)~=nil end\n"
        "function c3_get_heap_kb() return 96 end\n"
        "function c3_get_uptime() return now end\n"
        "function c3_sleep(ms) now=now+ms; check(now<30000,'boot delay too long') end\n"
        "local function noop() end\n"
        "c3_cls=noop; c3_set_font=noop; c3_draw_line=noop; c3_draw_box=noop\n"
        "c3_draw_frame=noop; c3_update=noop; c3_print=noop\n"
        "function print(s) if tostring(s):find('[INIT/WARN]',1,true) then bad=true end log(s) end\n"
        "check(compile(source('/init.lua'),'@/init.lua','t'))()\n"
        "check(not bad,'init reported boot warning')\n"
        "for _,p in ipairs{'/lib/ui.lua','/cfg/user_prefs.lua','/security/troops.lua','/systemd/rclocal.lua'} do\n"
        " check(seen[p],'skipped boot dependency '..p) end\n"
        "check(type(USER_CONF)=='table' and type(sys.ui)=='table' and troops.check_system(),'boot contract')\n";
    if (luaL_dostring(L, test)) {
        fprintf(stderr, "Boot failed: %s\n", lua_tostring(L, -1));
        return 1;
    }
    lua_close(L);
    return 0;
}
