/* Сохранённый объект Lua всегда адресует то же подключение */
#include "lua.h"
#include "lauxlib.h"
#include <pek_usb.h>
#include <stdlib.h>

static int failure(lua_State *L,int rc) {
    lua_pushnil(L);
    lua_pushinteger(L,rc);
    return 2;
}

static int transfer(lua_State *L) {
    const d2_device *d=lua_touserdata(L,lua_upvalueindex(1));
    unsigned op=luaL_checkint(L,2);
    size_t n;
    const char *s=luaL_optlstring(L,3,"",&n);
    char data[D2_USB_MAX];
    if (n>sizeof(data)) return failure(L,D2_USB_SIZE);
    memcpy(data,s,n);
    int rc=pek_usb_call(d,op,data,n,sizeof(data));
    if (rc<0) return failure(L,rc);
    lua_pushlstring(L,data,rc);
    return 1;
}

static int poll(lua_State *L) {
    lua_settop(L,1);
    lua_pushinteger(L,D2_USB_EVENT);
    return transfer(L);
}

/* Для текстовых протоколов с полями через табуляцию. Двоичные данные идут через call */
static int query(lua_State *L) {
    const d2_device *d=lua_touserdata(L,lua_upvalueindex(1));
    unsigned n=0;
    char data[D2_USB_MAX+1];
    luaL_checktype(L,2,LUA_TSTRING);
    for (int i=2;i<=lua_gettop(L);i++) {
        size_t len;
        const char *s=luaL_checklstring(L,i,&len);
        if (!len || len+(n!=0)>D2_USB_MAX-n || memchr(s,0,len) || memchr(s,'\t',len)) return failure(L,-22);
        if (n) data[n++]='\t';
        memcpy(data+n,s,len);
        n+=len;
    }
    int rc=pek_usb_call(d,1,data,n,D2_USB_MAX);
    if (rc<0) return failure(L,rc);
    if (!rc) { lua_pushboolean(L,1); return 1; }
    data[rc]=0;
    char *field=data;
    int count=0;
    for (;;) {
        char *end=strchr(field,'\t'),*rest;
        if (end) *end=0;
        if (count>=32 || !lua_checkstack(L,1)) return luaL_error(L,"Слишком много полей USB");
        double v=strtod(field,&rest);
        if (rest!=field && !*rest) lua_pushnumber(L,v);
        else lua_pushstring(L,field);
        count++;
        if (!end) return count;
        field=end+1;
    }
}

static void field(lua_State *L,const char *name,unsigned n) {
    lua_pushnumber(L,n);
    lua_setfield(L,-2,name);
}

static int device(lua_State *L) {
    const char *protocol=luaL_optstring(L,1,NULL);
    unsigned port=luaL_optint(L,2,0);
    d2_device d;
    d2_info info;
    int rc=pek_usb_find(protocol,port,&d);
    if (rc<0) return failure(L,rc);
    if (d2_describe(d.handle,&info)) return failure(L,D2_STALE);
    lua_newtable(L);
    lua_pushstring(L,info.model);
    lua_setfield(L,-2,"protocol");
    field(L,"version",d.caps);
    field(L,"port",d.value);
    d2_device *saved=lua_newuserdata(L,sizeof(d));
    *saved=d;
    static const luaL_Reg methods[]={{"call",transfer},{"poll",poll},{"query",query},{NULL,NULL}};
    for (const luaL_Reg *m=methods;m->name;m++) {
        lua_pushvalue(L,-1);
        lua_pushcclosure(L,m->func,1);
        lua_setfield(L,-3,m->name);
    }
    lua_pop(L,1);
    return 1;
}

static int change(lua_State *L) {
    d2_usb_change event;
    int rc=pek_usb_next(&event);
    if (rc<0) return failure(L,rc);
    if (rc!=sizeof(event)) return failure(L,-5);
    lua_pushinteger(L,event.port);
    lua_pushstring(L,!event.kind?"remove":event.kind==D2_DEV_SHARED?"shared":"add");
    return 2;
}

void open_usb(lua_State *L) {
    static const luaL_Reg api[]={{"open",device},{"change",change},{NULL,NULL}};
    luaL_register(L,"usb",api);
}
