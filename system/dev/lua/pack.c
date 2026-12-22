/* В образе есть каталог ускоренных циклов и обычное дерево функций Lua.
   Упаковка меняет только начальные данные и дописывает проверяемые функции D2IR */
#include "lua.h"
#include "lauxlib.h"
#include "lstate.h"
#include "lopcodes.h"
#include "object.h"
#include <d2_app.h>
#include <d2_os.h>

enum { LOOPS=64, CHUNK=256*1024, MARKER=0x3241554c, ABI=0x50010009 };
typedef int (*Fast)(TValue *,const TValue *);
typedef struct { unsigned proto,at; Fast fn; } Entry;
typedef struct { unsigned size,count; Entry entries[LOOPS]; Byte chunk[CHUNK]; } Package;
static Package data;
static const volatile struct { unsigned marker,abi; Package *payload; } descriptor={MARKER,ABI,&data};
int d2_embedded;
int lower_loop(Proto *p,int pos,Buffer *body);

static Proto *top(lua_State *L) { return clvalue(L->top-1)->l.p; }

int d2_loop(Proto *p,const Instruction *pc,TValue *base) {
    unsigned at=pc-p->code;
    const Package *image=descriptor.payload;
    for (unsigned j=p->d2_index-1;j<image->count;j++) {
        const Entry *e=&image->entries[j];
        if (e->at==at) return e->fn(base,p->k);
        if (e->at>at || j+1==image->count || image->entries[j+1].proto!=e->proto) break;
    }
    return 0;
}

/* Номера прототипов определяются порядком в исходнике, адреса меняются при загрузке */
static void bind(Proto *p,const Package *image,unsigned *seq,unsigned *pos) {
    unsigned id=++*seq;
    while (*pos<image->count && image->entries[*pos].proto==id) {
        const Entry *e=image->entries+*pos;
        if (!p->d2_index) p->d2_index=*pos+1;
        if (e->at>=(unsigned)p->sizecode || GET_OPCODE(p->code[e->at])!=OP_FORPREP)
            fail("Неверная позиция цикла Lua");
        ++*pos;
    }
    for (int i=0;i<p->sizep;i++) bind(p->p[i],image,seq,pos);
}

int load_program(lua_State *L) {
    const Package *image=descriptor.payload;
    if (!image->size) return 0;
    if (image->size>CHUNK || image->count>LOOPS) fail("Повреждён заголовок Lua");
    d2_embedded=1;
    int rc=luaL_loadbuffer(L,(const char *)image->chunk,image->size,"@program");
    d2_embedded=0;
    if (rc) return -1;
    unsigned seq=0,pos=0;
    bind(top(L),image,&seq,&pos);
    if (pos!=image->count) fail("Повреждён каталог циклов Lua");
    return 1;
}

static int store(lua_State *L,const void *src,size_t n,void *ud) {
    (void)L;
    Package *image=ud;
    if (n>CHUNK-image->size) return 1;
    memcpy(image->chunk+image->size,src,n);
    image->size+=n;
    return 0;
}
static void lower(Proto *p,Package *image,Buffer *code,unsigned *seq,unsigned *total) {
    unsigned id=++*seq;
    for (int i=0;i<p->sizecode && image->count<LOOPS && *total<4096;i++) {
        if (GET_OPCODE(p->code[i])==OP_FORPREP && lower_loop(p,i,code)) {
            Entry *e=image->entries+image->count++;
            e->proto=id;
            e->at=i;
            e->fn=(Fast)++*total;
        }
    }
    for (int i=0;i<p->sizep;i++) lower(p->p[i],image,code,seq,total);
}

void build_program(lua_State *L,const char *dst,d2_app *meta,int native) {
    char path[256];
    if (d2_program_path(path,sizeof(path))<0 || path[1]!=':') fail("Не найден путь к запущенной Lua");
    if (same_file(dst,path)) fail("Нельзя перезаписать запущенную Lua");
    Input rt;
    read_input(&rt,path);
    if (rt.len<100 || memcmp(rt.p,"D2IR\4",5)) fail("Нужна библиотека Lua для D2IR 4");
    unsigned functions=rt.p[5]+256*rt.p[6],ram=get32(rt.p+9),len=get32(rt.p+13);
    if (len>rt.len-17 || len<80 || ram<sizeof(Package)) fail("Неверный заголовок Lua");
    Byte *init=rt.p+17;
    unsigned offset=0;
    for (unsigned i=80;i+12<=len;i+=4) {
        if (get32(init+i)==MARKER && get32(init+i+4)==ABI) {
            offset=get32(init+i+8);
            break;
        }
    }
    if (offset<80 || offset>ram-sizeof(Package)) fail("Версия среды Lua изменилась");
    Package *image=&data;
    if (lua_dump(L,store,image)) fail("Программа Lua превышает 256 КиБ");
    Buffer code={0};
    unsigned seq=0;
    if (native) lower(top(L),image,&code,&seq,&functions);
    unsigned bytes=offsetof(Package,chunk)+image->size,newlen=len;
    if (offset+bytes>newlen) newlen=offset+bytes;
    Buffer out={0};
    reserve(&out,rt.len+(newlen-len)+code.n);
    put(&out,rt.p,17+len);
    memset(out.p+out.n,0,newlen-len);
    out.n+=newlen-len;
    out.p[5]=functions;
    out.p[6]=functions>>8;
    patch(out.p+13,newlen);
    memcpy(out.p+17+16,meta,sizeof(*meta));
    memcpy(out.p+17+offset,image,bytes);
    put(&out,init+len,rt.len-17-len);
    put(&out,code.p,code.n);
    publish(dst,out.p,out.n);
    printf("Lua 5.1   Циклов D2IR   %u\n",image->count);
}
