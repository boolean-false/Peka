#include "binding.h"
#include <pek_file.h>
#include <sys/stat.h>
#include <errno.h>

PekBuffer pek_buffer;
static char program[256];

static int path_result(lua_State *L,int rc,const char *path) {
    if (rc<0) return number(L,rc);
    lua_pushstring(L,path);
    return 1;
}

static int absolute(lua_State *L) {
    char path[256];
    return path_result(L,pek_path(path,text(L,1)),path);
}

static int resource(lua_State *L) {
    char path[256];
    return path_result(L,pek_resource_at(path,program,text(L,1)),path);
}

static int profile(lua_State *L) {
    char path[256];
    int rc=pek_profile(path,text(L,1),text(L,2),lua_toboolean(L,3));
    return path_result(L,rc,path);
}

static int cwd(lua_State *L) {
    char path[256];
    return path_result(L,d2_getcwd(path,sizeof(path)),path);
}

static int make_dir(lua_State *L) {
    int rc=mkdir(text(L,1),0);
    return number(L,rc<0?-errno:rc);
}

static int file_info(lua_State *L) {
    struct stat s;
    if (stat(text(L,1),&s)<0) return number(L,-errno);
    lua_pushstring(L,s.st_mode&0040000?"dir":"file");
    lua_pushnumber(L,s.st_size);
    return 2;
}

static int next_entry(lua_State *L) {
    d2_dirent entry;
    int cursor=luaL_optint(L,2,0);
    if (cursor<0) return number(L,-22);
    int rc=d2_next(text(L,1),cursor,&entry);
    if (rc<0) return number(L,rc);
    if (!rc) return 0;
    lua_pushinteger(L,rc);
    lua_pushstring(L,entry.name);
    lua_pushstring(L,entry.type==2?"dir":"file");
    lua_pushnumber(L,entry.size);
    return 4;
}

static void flag(lua_State *L,const char *name,int value) {
    lua_pushboolean(L,value);
    lua_setfield(L,-2,name);
}

static int drive(lua_State *L) {
    const char *name=text(L,1);
    int index=d2_drive_index(*name);
    if (index<0 || name[1]) return number(L,-22);
    d2_drive d;
    int rc=d2_disk_info(index,&d);
    if (rc<0) return number(L,rc);
    lua_newtable(L);
    field(L,"generation",d.generation);
    field(L,"sectors",d.sectors);
    field(L,"free_bytes",d.free_bytes);
    field(L,"free_entries",d.free_entries);
    field(L,"revision",d.revision);
    flag(L,"mounted",d.mounted);
    flag(L,"writable",d.writable);
    flag(L,"boot",d.boot);
    flag(L,"shared",d.shared);
    return 1;
}

static int read_file(lua_State *L) {
    unsigned serial;
    int n=pek_read(text(L,1),&serial,pek_buffer.bytes);
    if (n<0) return number(L,n);
    lua_pushlstring(L,pek_buffer.bytes,n);
    lua_pushnumber(L,serial);
    return 2;
}

static int save_file(lua_State *L) {
    size_t n,length=0;
    const char *path=text(L,1);
    const char *data=luaL_checklstring(L,2,&n);
    const char *original=luaL_optlstring(L,3,NULL,&length);
    double serial=original?luaL_checknumber(L,4):0;
    if (!(serial>=0 && serial<=4294967295.0) || serial!=(unsigned)serial) return number(L,-22);
    return number(L,pek_save_buffer(path,data,n,original,length,(unsigned)serial,pek_buffer.bytes));
}

static int clip_set(lua_State *L) {
    size_t n;
    const char *data=luaL_checklstring(L,1,&n);
    return number(L,n>D2_CALL_MAX?-36:d2_clip_set(data,n));
}

static int clip_get(lua_State *L) {
    return string_result(L,d2_clip_get(pek_buffer.bytes,D2_CALL_MAX));
}

static int execute(lua_State *L) {
    const char *args=lua_isnoneornil(L,2)?"":text(L,2);
    return number(L,d2_exec(text(L,1),args,lua_toboolean(L,3)));
}

static int link_child(lua_State *L) {
    const char *args=lua_isnoneornil(L,2)?"":text(L,2);
    return number(L,d2_start_linked(text(L,1),args));
}

static int post(lua_State *L) {
    size_t n;
    const char *data=luaL_checklstring(L,2,&n);
    return number(L,n>D2_CALL_MAX?-36:d2_post(luaL_checkint(L,1),data,n));
}

static int receive(lua_State *L) {
    int n=d2_receive(luaL_checkint(L,1),pek_buffer.bytes,D2_CALL_MAX);
    if (!n) return 0;
    return string_result(L,n);
}

static int job(lua_State *L) {
    d2_job j;
    int rc=d2_job_info(luaL_checkint(L,1),&j);
    if (rc<0) return number(L,rc);
    lua_newtable(L);
    lua_pushstring(L,j.name);
    lua_setfield(L,-2,"name");
    field(L,"pid",j.pid);
    field(L,"instance",j.instance);
    field(L,"ram",j.ram);
    field(L,"steps",j.steps);
    field(L,"steps_hi",j.steps_hi);
    field(L,"polls",j.polls);
    flag(L,"background",j.background);
    flag(L,"waiting",j.waiting);
    return 1;
}

void open_pek(lua_State *L,const char *path) {
    static const luaL_Reg api[]={
        {"path",absolute},{"resource",resource},{"profile",profile},{"cwd",cwd},
        {"mkdir",make_dir},{"stat",file_info},{"next",next_entry},{"drive",drive},
        {"read",read_file},{"save",save_file},{"clip_set",clip_set},{"clip_get",clip_get},
        {"exec",execute},{"link",link_child},{"post",post},{"receive",receive},{"job",job},
        {NULL,NULL}
    };
    strcpy(program,path);
    luaL_register(L,"pek",api);
    field(L,"LIMIT",D2_CALL_MAX);
    lua_pop(L,1);
}
