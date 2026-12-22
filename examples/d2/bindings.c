/* Привязки компилируются в D2IR. Указатели принадлежат памяти гостя */
#include <d2_vm.h>
#include "lua.h"
#include "lauxlib.h"

static int sensor(lua_State *L) {
    lua_pushinteger(L,d2_sys(256,0));
    return 1;
}

static int motor(lua_State *L) {
    int value=luaL_checkint(L,1);
    lua_pushboolean(L,d2_sys(257,value)==0);
    return 1;
}

void d2_open(lua_State *L) {
    lua_register(L,"sensor",sensor);
    lua_register(L,"motor",motor);
}
