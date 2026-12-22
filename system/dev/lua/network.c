/* Сетевые вызовы PekOS. Данные всегда передаются как строки известной длины */
#include "binding.h"

static int info(lua_State *L,d2_net_info *i,int rc) {
    if (rc<0) return number(L,rc);
    lua_newtable(L);
    lua_pushstring(L,i->ip); lua_setfield(L,-2,"ip");
    lua_pushstring(L,i->name); lua_setfield(L,-2,"name");
    field(L,"flags",i->flags);
    field(L,"tx",i->tx);
    field(L,"rx",i->rx);
    field(L,"dropped",i->dropped);
    return 1;
}

static int config(lua_State *L) {
    d2_net_info i;
    return info(L,&i,d2_net_config(&i));
}

static int networks(lua_State *L,int saved) {
    lua_newtable(L);
    for (int k=0;;k++) {
        d2_wifi_info i;
        int rc=saved?d2_wifi_saved(k,&i):d2_wifi_scan(k,&i);
        if (rc==-2) return 1;
        if (rc<0) return number(L,rc);
        if (saved) {
            lua_pushstring(L,i.ssid);
            lua_rawseti(L,-2,k+1);
            continue;
        }
        lua_createtable(L,0,4);
        lua_pushstring(L,i.ssid); lua_setfield(L,-2,"ssid");
        lua_pushboolean(L,i.flags&D2_WIFI_LOCKED); lua_setfield(L,-2,"locked");
        lua_pushboolean(L,i.flags&D2_WIFI_SAVED); lua_setfield(L,-2,"saved");
        lua_pushboolean(L,i.flags&D2_WIFI_ACTIVE); lua_setfield(L,-2,"active");
        lua_rawseti(L,-2,k+1);
    }
}

static int wifi(lua_State *L) { return networks(L,0); }
static int saved(lua_State *L) { return networks(L,1); }
static int forget(lua_State *L) { return number(L,d2_wifi_forget(text(L,1))); }

static int join(lua_State *L) {
    const char *password=lua_isnoneornil(L,2)?"":text(L,2);
    return number(L,d2_wifi_join(text(L,1),password));
}

static int leave(lua_State *L) { return number(L,d2_wifi_leave()); }

static int peers(lua_State *L) {
    lua_newtable(L);
    for (int k=0;;k++) {
        d2_net_info i;
        int rc=d2_net_peer(k,&i);
        if (rc==-2) return 1;
        if (rc<0) return number(L,rc);
        info(L,&i,rc);
        lua_rawseti(L,-2,k+1);
    }
}

static int lookup(lua_State *L) {
    d2_net_info i;
    return info(L,&i,d2_net_lookup(text(L,1),&i));
}

static int listen_lan(lua_State *L) { return number(L,d2_net_listen(luaL_checkint(L,1))); }
static int accept_lan(lua_State *L) { return number(L,d2_net_accept(luaL_checkint(L,1))); }
static int connect_lan(lua_State *L) { return number(L,d2_net_connect(text(L,1),luaL_checkint(L,2))); }
static int bind_lan(lua_State *L) { return number(L,d2_net_udp(luaL_optint(L,1,0))); }
static int tcp_connect(lua_State *L) { return number(L,d2_tcp_connect(text(L,1),luaL_checkint(L,2))); }
static int udp_connect(lua_State *L) { return number(L,d2_udp_connect(text(L,1),luaL_checkint(L,2))); }
static int tcp_open(lua_State *L) { return number(L,d2_tcp_open(luaL_checkint(L,1))); }
static int udp_open(lua_State *L) { return number(L,d2_udp_open(luaL_checkint(L,1))); }
static int close_socket(lua_State *L) { return number(L,d2_net_close(luaL_checkint(L,1))); }
static int status_code(lua_State *L) { return number(L,d2_http_status(luaL_checkint(L,1))); }
static int headers(lua_State *L) {
    return string_result(L,d2_http_headers(luaL_checkint(L,1),pek_buffer.bytes,D2_CALL_MAX));
}

static int address(lua_State *L) {
    d2_address a;
    int rc=d2_net_address(luaL_checkint(L,1),&a);
    if (rc<0) return number(L,rc);
    lua_pushstring(L,a.host);
    lua_pushinteger(L,a.port);
    return 2;
}

static int wait_socket(lua_State *L) {
    return number(L,d2_net_wait(luaL_checkint(L,1),luaL_checkint(L,2),luaL_optint(L,3,0)));
}

static int send_bytes(lua_State *L) {
    size_t len;
    const char *data=luaL_checklstring(L,2,&len);
    return number(L,d2_net_write(luaL_checkint(L,1),data,len));
}

static int read_bytes(lua_State *L) {
    int len=luaL_optint(L,2,D2_CALL_MAX);
    if (len<1 || len>D2_CALL_MAX) return number(L,-22);
    return string_result(L,d2_net_read(luaL_checkint(L,1),pek_buffer.bytes,len));
}

static int send_packet(lua_State *L) {
    size_t n;
    const char *host=text(L,2),*data=luaL_checklstring(L,4,&n);
    if (strlen(host)>=sizeof(pek_buffer.packet.address.host) || n>D2_NET_MTU) return number(L,-90);
    pek_buffer.packet.address.port=luaL_checkint(L,3);
    strcpy(pek_buffer.packet.address.host,host);
    memcpy(pek_buffer.packet.data,data,n);
    return number(L,d2_net_sendto(luaL_checkint(L,1),&pek_buffer.packet,n));
}

static int read_packet(lua_State *L) {
    int n=d2_net_recvfrom(luaL_checkint(L,1),&pek_buffer.packet);
    if (n<0) return number(L,n);
    lua_pushlstring(L,(const char*)pek_buffer.packet.data,n);
    lua_pushstring(L,pek_buffer.packet.address.host);
    lua_pushinteger(L,pek_buffer.packet.address.port);
    return 3;
}

static int request(lua_State *L) {
    size_t n;
    const char *method=text(L,1),*url=text(L,2);
    const char *body=luaL_optlstring(L,3,"",&n);
    const char *fields=lua_isnoneornil(L,4)?"":text(L,4);
    return number(L,d2_http_open(method,url,fields,body,n,luaL_optint(L,5,0)));
}

void open_net(lua_State *L) {
    static const luaL_Reg api[]={
        {"config",config},{"peers",peers},{"lookup",lookup},{"address",address},
        {"wifi",wifi},{"join",join},{"leave",leave},{"saved",saved},{"forget",forget},
        {"connect",connect_lan},{"listen",listen_lan},{"accept",accept_lan},{"udp",bind_lan},
        {"write",send_bytes},{"read",read_bytes},{"sendto",send_packet},{"recvfrom",read_packet},
        {"wait",wait_socket},{"close",close_socket},{"tcp_connect",tcp_connect},{"udp_connect",udp_connect},
        {"tcp_open",tcp_open},{"udp_open",udp_open},{"http",request},{"status",status_code},
        {"headers",headers},{NULL,NULL}
    };
    luaL_register(L,"net",api);
    field(L,"IN",D2_NET_IN);
    field(L,"OUT",D2_NET_OUT);
    field(L,"READY",D2_NET_READY);
    field(L,"ASK",D2_NET_ASK);
    lua_pushinteger(L,D2_NET_AGAIN); lua_setfield(L,-2,"AGAIN");
}
