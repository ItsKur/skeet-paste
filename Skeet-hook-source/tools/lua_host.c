/* Offline host for the hook's pinned LuaJIT, used to syntax-check and run
 * the scripts in lua/ without starting the game. It links the same
 * libluajit.a the DLL links, so ffi, bit and the bytecode rules match what
 * the hook will execute.
 *
 * Build (from the DLL source directory, after a normal build):
 *   <toolchain>/i686-w64-mingw32-clang.exe -O1 \
 *       -I build/native-core-x86/luajit-x86/src tools/lua_host.c \
 *       build/native-core-x86/luajit-x86/src/libluajit.a -o <out>/lua_host.exe
 *
 * Run:  lua_host.exe <script.lua> [args...]
 *
 * The four skeet_lua_* symbols below are the hook's ffi access guard and
 * bytecode policy. The real implementations live in
 * src/script/lua_runtime_bindings.cpp and src/script/initialize_cipher.cpp;
 * offline they are permissive stubs, so this host does not reproduce the
 * in-process address restrictions.
 */
#include <stdio.h>
#include <string.h>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

int skeet_lua_can_unwind_native_fault(void) {
    return 0;
}
int skeet_lua_ffi_access(const void *pointer, unsigned long length, int mode) {
    (void)pointer;
    (void)length;
    (void)mode;
    return 1;
}
int skeet_lua_ffi_strlen(const char *text) {
    return text ? (int)strlen(text) : -1;
}
void skeet_lua_ffi_unavailable(void *state, const void *pointer, int mode) {
    (void)state;
    (void)pointer;
    (void)mode;
}
int skeet_lua_bytecode_allowed(void) {
    return 1;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        printf("usage: lua_host <script.lua> [args...]\n");
        return 2;
    }
    lua_State *state = luaL_newstate();
    if (!state) {
        printf("ERROR: out of memory\n");
        return 1;
    }
    luaL_openlibs(state);

    lua_newtable(state);
    for (int index = 2; index < argc; ++index) {
        lua_pushstring(state, argv[index]);
        lua_rawseti(state, -2, index - 1);
    }
    lua_setglobal(state, "arg");

    if (luaL_dofile(state, argv[1]) != 0) {
        printf("ERROR: %s\n", lua_tostring(state, -1));
        lua_close(state);
        return 1;
    }
    lua_close(state);
    return 0;
}
