/* Один запуск Lua - один обычный процесс PekOS */
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include "lstate.h"
#include "args.h"
#include <d2_os.h>
#include <d2_app.h>
#include <pek_app.h>

void open_sdk(lua_State *L);
void open_pek(lua_State *L,const char *path);
#ifdef PEK_RUNTIME
int d2_embedded;
int d2_loop(Proto *p,const Instruction *pc,TValue *base) {
    (void)p; (void)pc; (void)base;
    return 0;
}
#else
int load_program(lua_State *L);
void build_program(lua_State *L,const char *dst,d2_app *meta,int native);
#endif

static void init(lua_State *L) {
    static const lua_CFunction libs[]={luaopen_base,luaopen_package,luaopen_table,
                                      luaopen_string,luaopen_math,luaopen_io};
    for (unsigned i=0;i<sizeof(libs)/sizeof(libs[0]);i++) {
        lua_pushcfunction(L,libs[i]);
        lua_pushliteral(L,"");
        lua_call(L,1,0);
    }
    open_sdk(L);
    lua_settop(L,0);
}

static int report(lua_State *L,const char *name) {
    const char *s=lua_tostring(L,-1);
    if (!s) s="Ошибка Lua";
    if (name) {
        const char *p=s+strlen(s);
        while (p>s) {
            --p;
            if (*p!=':' || p[1]<'1' || p[1]>'9') continue;
            char *end;
            int n=strtol(p+1,&end,10);
            if (*end==':') {
                fprintf(stderr,"%s(%d):%s\n",name,n,end+1);
                return 1;
            }
        }
    }
    fprintf(stderr,"%s\n",s);
    return 1;
}

static int start(lua_State *L) {
    char args[256];
    if (d2_arguments(args,sizeof(args))<0) fail("Нет командной строки");
    char *argv[64]={0};
    int argc=arguments(args,argv,64,0);
#ifdef PEK_RUNTIME
    char program[256];
    if (d2_program_path(program,sizeof(program))<0) fail("Нет пути программы");
    int first=0;
    const char *path=program;
    if (!d2_lua_path(program)) {
        if (!argc || !strcmp(argv[0],"--help")) {
            puts("Lua 5.1.5   PekOS\nlua файл.lua [-- параметры]");
            return 0;
        }
        path=argv[first++];
        if (argc>first && !strcmp(argv[first],"-o")) fail("Для сборки установите Peka Dev");
        if (argc>first && !strcmp(argv[first],"--")) first++;
    }
    if (luaL_loadfile(L,path)) return report(L,path);
#else
    int embedded=load_program(L);
    if (embedded<0) return report(L,NULL);
    const char *path=NULL,*out=NULL;
    int first=0,native=1,kind=0;
    d2_app meta={{'D','2','A','P'},1,D2_CONSOLE,0,0,{0}};
    if (!embedded) {
        for (;first<argc;first++) {
            const char *arg=argv[first];
            if (!strcmp(arg,"-o") && first+1<argc) out=argv[++first];
            else if (!strcmp(arg,"--plain")) native=0;
            else if (!strcmp(arg,"--title") && first+1<argc) {
                if (strlen(argv[++first])>=sizeof(meta.title)) fail("Длинное название");
                strcpy(meta.title,argv[first]);
            } else if (!strcmp(arg,"--kind") && first+1<argc) {
                kind=1;
                arg=argv[++first];
                if (!strcmp(arg,"window")) meta.kind=D2_WINDOW;
                else if (!strcmp(arg,"fullscreen")) meta.kind=D2_FULLSCREEN;
                else if (strcmp(arg,"console")) fail("Неизвестный тип приложения");
            } else if (!strcmp(arg,"--")) { first++; break; }
            else if (!path) path=arg;
            else break;
        }
        if (!path || *path=='-') {
            puts("Lua 5.1.5   PekOS\nlua файл.lua [-- параметры]\nlua файл.lua -o файл.d2 [--kind window|fullscreen] [--title имя]");
            return path && strcmp(path,"--help")?1:0;
        }
        for (char *q=(char *)path;*q;q++) if (*q=='\\') *q='/';
        if (luaL_loadfile(L,path)) return report(L,path);
        if (out) {
            for (char *q=(char *)out;*q;q++) if (*q=='\\') *q='/';
            if (first<argc || !*out || same_file(out,path)) fail("Проверьте параметры сборки");
            if (!kind) meta.kind=source_kind(path);
            if (!*meta.title) {
                const char *leaf=strrchr(path,'/');
                snprintf(meta.title,sizeof(meta.title),"%s",leaf?leaf+1:path);
            }
            build_program(L,out,&meta,native);
            return 0;
        }
    }
#endif
    char entry[256];
    int rc=path?pek_path(entry,path):d2_program_path(entry,sizeof(entry));
    if (rc<0) fail("Нет пути программы");
    open_pek(L,entry);
    const char *name=pek_leaf(entry);
    if (name!=entry && !memchr(entry,';',name-entry) && !memchr(entry,'?',name-entry)) {
        lua_getglobal(L,"package");
        lua_pushlstring(L,entry,name-entry);
        lua_pushliteral(L,"?.lua;");
        lua_pushlstring(L,entry,name-entry);
        lua_pushliteral(L,"?/init.lua;");
        lua_getfield(L,-5,"path");
        lua_concat(L,5);
        lua_setfield(L,-2,"path");
        lua_pop(L,1);
    }
    lua_newtable(L);
    lua_pushstring(L,entry);
    lua_rawseti(L,-2,0);
    for (int i=first;i<argc;i++) {
        lua_pushstring(L,argv[i]);
        lua_rawseti(L,-2,i-first+1);
    }
    lua_setglobal(L,"arg");
    if (!lua_checkstack(L,argc-first)) fail("Недостаточно места для параметров");
    for (int i=first;i<argc;i++) lua_pushstring(L,argv[i]);
    if (lua_pcall(L,argc-first,0,0)) return report(L,NULL);
    return 0;
}

/* Маленькие объекты Lua живут в страницах одного процесса. Иначе поиск
   места для каждой строки заново проходит все занятые блоки libc */
typedef struct Cell { struct Cell *next; } Cell;
enum { SMALL=256, PAGE=2048 };
static Cell *bins[SMALL/16];

static void *allocate(void *ctx,void *ptr,size_t old,size_t size) {
    (void)ctx;
    if (size>SMALL && (!ptr || old>SMALL)) return realloc(ptr,size);
    if (ptr && size && size<=old && old<=SMALL && (size-1)/16==(old-1)/16) return ptr;
    void *result=NULL;
    if (size && size<=SMALL) {
        unsigned index=(size-1)/16,step=(index+1)*16;
        if (!bins[index]) {
            char *page=malloc(PAGE);
            if (!page) return NULL;
            for (unsigned i=0;i+step<=PAGE;i+=step) {
                Cell *cell=(Cell *)(page+i);
                cell->next=bins[index];
                bins[index]=cell;
            }
        }
        result=bins[index];
        bins[index]=bins[index]->next;
    } else if (size) {
        result=malloc(size);
        if (!result) return NULL;
    }
    if (ptr) {
        if (result) memcpy(result,ptr,old<size?old:size);
        if (old>SMALL) free(ptr);
        else {
            Cell *cell=ptr;
            unsigned index=(old-1)/16;
            cell->next=bins[index];
            bins[index]=cell;
        }
    }
    return result;
}

int main(void) {
    lua_State *L=lua_newstate(allocate,NULL);
    if (!L) fail("Недостаточно памяти для Lua");
    lua_gc(L,LUA_GCSETPAUSE,120);
    lua_gc(L,LUA_GCSETSTEPMUL,400);
    init(L);
    int status=start(L);
    lua_close(L);
    return status;
}
