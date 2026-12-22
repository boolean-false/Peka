#include "lua.h"
#include "lauxlib.h"
#include <pek_json.h>
#include <stdlib.h>

static char null_value;

static void push(lua_State *L,const pek_json *p) {
    if (p->type=='{') {
        lua_newtable(L);
        for (const pek_json *key=p+1;key<p->after;key=(key+1)->after) {
            push(L,key+1);
            lua_setfield(L,-2,key->text);
        }
    } else if (p->type=='[') {
        int count=0;
        for (const pek_json *q=p+1;q<p->after;q=q->after) count++;
        lua_createtable(L,count,0);
        luaL_getmetatable(L,"json.array");
        lua_setmetatable(L,-2);
        int i=0;
        for (const pek_json *q=p+1;q<p->after;q=q->after) {
            push(L,q);
            lua_rawseti(L,-2,++i);
        }
    } else if (p->type=='"') lua_pushstring(L,p->text);
    else if (p->type=='#') lua_pushnumber(L,strtod(p->text,NULL));
    else if (p->type=='n') lua_pushlightuserdata(L,&null_value);
    else lua_pushboolean(L,p->type=='t');
}

static int decode(lua_State *L) {
    size_t n;
    const char *s=luaL_checklstring(L,1,&n);
    if (n && n<=262144 && !memchr(s,0,n)) {
        int count=n<12288?n:12288;
        /* Оба буфера принадлежат Lua, включая выход по ошибке выделения памяти */
        pek_json *nodes=lua_newuserdata(L,count*sizeof(*nodes)+n+1);
        char *data=(char *)(nodes+count);
        memcpy(data,s,n+1);
        if (pek_parse(data,nodes,count)) {
            luaL_checkstack(L,60,"JSON");
            push(L,nodes);
            return 1;
        }
    }
    lua_pushnil(L);
    lua_pushliteral(L,"Проверьте размер и формат JSON");
    return 2;
}

static int is_array(lua_State *L) {
    if (!lua_istable(L,1) || !lua_getmetatable(L,1)) { lua_pushboolean(L,0); return 1; }
    luaL_getmetatable(L,"json.array");
    lua_pushboolean(L,lua_rawequal(L,-1,-2));
    return 1;
}

void open_json(lua_State *L) {
    static const luaL_Reg api[]={{"decode",decode},{"isarray",is_array},{NULL,NULL}};
    luaL_newmetatable(L,"json.array");
    lua_pop(L,1);
    luaL_register(L,"json",api);
    lua_pushlightuserdata(L,&null_value);
    lua_setfield(L,-2,"null");
}
