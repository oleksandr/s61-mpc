/*
 * Phase 4 MPC Lua 5.4 C-ABI symbol resolution probe.
 *
 * Cross-compiles with zero external Lua headers:
 *   gcc -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic -Wshadow \
 *       -shared -fPIC -o s61probe.so helper/s61probe.c
 *
 * On MPC Lua 5.4:
 *   local fn, err = package.loadlib("/path/to/s61probe.so", "luaopen_s61probe")
 *   assert(fn, err)
 *   assert(fn() == "s61probe:ok")
 */

typedef struct lua_State lua_State;

extern const char *lua_pushstring(lua_State *state, const char *text);

int luaopen_s61probe(lua_State *state);

int luaopen_s61probe(lua_State *state)
{
    if (state == (lua_State *)0) {
        return 0;
    }
    (void)lua_pushstring(state, "s61probe:ok");
    return 1;
}
