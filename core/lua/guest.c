/* Переносимый профиль Lua 5.1. Исходный текст и расширения входят в образ гостя */
#include <stdio.h>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include "source.h"

int d2_embedded;
#ifdef D2_BINDINGS
void d2_open(lua_State *L);
#endif

static int start(lua_State *L) {
    static const lua_CFunction libs[]={luaopen_base,luaopen_table,luaopen_string,luaopen_math};
    for (unsigned i=0;i<sizeof(libs)/sizeof(libs[0]);i++) {
        lua_pushcfunction(L,libs[i]);
        lua_pushliteral(L,"");
        lua_call(L,1,0);
    }
#ifdef D2_BINDINGS
    d2_open(L);
#endif
    lua_settop(L,0);
    if (luaL_loadbuffer(L,source,sizeof(source)-1,"@main.lua")) return lua_error(L);
    lua_call(L,0,0);
    return 0;
}

int main(void) {
    lua_State *L=luaL_newstate();
    if (!L) return 2;
    lua_pushcfunction(L,start);
    int status=lua_pcall(L,0,0,0);
    if (status) {
        const char *reason=lua_tostring(L,-1);
        fprintf(stderr,"%s\n",reason ? reason : "Ошибка Lua");
    }
    lua_close(L);
    return status;
}
