#ifndef PEK_BINDING_H
#define PEK_BINDING_H

#include "lua.h"
#include "lauxlib.h"
#include <d2_net.h>
#include <string.h>

typedef union {
    char bytes[D2_CALL_MAX];
    d2_datagram packet;
} PekBuffer;

/* За вызов только один ответ ОС. Lua копирует результат перед возвратом */
extern PekBuffer pek_buffer;

static inline int number(lua_State *L,int rc) {
    if (rc<0) lua_pushnil(L);
    lua_pushinteger(L,rc);
    return rc<0?2:1;
}

static inline int string_result(lua_State *L,int rc) {
    if (rc<0) return number(L,rc);
    lua_pushlstring(L,pek_buffer.bytes,rc);
    return 1;
}

static inline const char *text(lua_State *L,int n) {
    size_t size;
    const char *s=luaL_checklstring(L,n,&size);
    luaL_argcheck(L,strlen(s)==size,n,"Нулевой байт в имени или адресе");
    return s;
}

static inline void field(lua_State *L,const char *name,unsigned n) {
    lua_pushnumber(L,n);
    lua_setfield(L,-2,name);
}

#endif
