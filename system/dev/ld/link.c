/* Порядок обхода зависимостей задаёт номера функций, независимо от адресов компилятора */
#include "object.h"
#include <d2_app.h>

typedef struct Section Section;
struct Section {
    Section *next,*used;
    const char *name;
    Byte *data,*fix;
    unsigned flags,unit,owner,size,length,refs,address;
    int live;
};

enum { BUCKETS=2048 };
static Section *table[BUCKETS],*head,*tail;
static unsigned functions,total,version,screen,heap,top,ram;
static const char *source;

static unsigned hash_key(const char *s,unsigned unit) {
    unsigned h=unit*31;
    while (*s) h=h*33+(unsigned char)*s++;
    return h%BUCKETS;
}

static Section *lookup(const char *name,unsigned unit,int create) {
    unsigned h=hash_key(name,unit);
    for (Section *s=table[h];s;s=s->next)
        if (s->unit==unit && !strcmp(name,s->name)) return s;
    if (!create) return NULL;
    Section *s=zero(sizeof(Section));
    s->name=name;
    s->unit=unit;
    s->next=table[h];
    table[h]=s;
    return s;
}

static const char *read_name(Byte **p,Byte *end) {
    Byte *start=*p,*q=memchr(start,0,end-start);
    if (!q || q-start>1023) fail("Повреждено имя в %s",source);
    *p=q+1;
    return (char *)start;
}

static void read_object(Input *input,unsigned *id) {
    Byte *p=input->p,*end=p+input->len;
    source=input->path;
    while (p<end) {
        if (end-p<5 || memcmp(p,"D2O1",4)) fail("Нужен объект D2O1 в %s",source);
        p+=4;
        unsigned unit=++*id;
        for (;;) {
            const char *name=read_name(&p,end);
            if (!*name) break;
            if (end-p<13) fail("Повреждён заголовок %s",source);
            unsigned flags=*p++,size=get32(p),n=get32(p+4),refs=get32(p+8);
            p+=12;
            if (flags>63 || size>67108864 || n>size || n>(unsigned)(end-p) || refs>262144 ||
                (flags&OBJ_CODE && (size!=n || n<7 || !p[0] || p[0]>64 || p[1]>p[0] || 5u+p[0]>=n ||
                 !(p[3] || p[4]) || p[3]+256u*p[4]>4096 || (p[2]!='i' && p[2]!='d'))))
                fail("Повреждена секция %s",name);
            Section *s=lookup(name,flags&OBJ_LOCAL?unit:0,1);
            if (s->data && !(s->flags&OBJ_WEAK) && !(flags&OBJ_WEAK))
                fail("Повторное определение %s в %s",name,source);
            if (!s->data || (s->flags&OBJ_WEAK)) {
                s->flags=flags;
                s->size=size;
                s->length=n;
                s->refs=refs;
                s->data=p;
                s->fix=p+n;
                /* Локальные ссылки в глобальной функции разрешаем в её модуле */
                s->owner=unit;
            }
            p+=n;
            for (unsigned j=0;j<refs;j++) {
                if (end-p<5) fail("Оборван адрес в %s",name);
                unsigned off=get32(p),width=off&SHORT_FIX?2:4;
                if (n<width || (off&~SHORT_FIX)>n-width) fail("Адрес вне %s",name);
                p+=4;
                if (!*read_name(&p,end)) fail("Пустая ссылка в %s",name);
            }
        }
    }
}

static Section *use(const char *name,unsigned unit) {
    Section *s=unit?lookup(name,unit,0):NULL;
    if (!s) s=lookup(name,0,0);
    if (!s) fail("Нет определения %s",name);
    if (s->live) return s;
    s->live=1;
    if (!tail) head=s;
    else tail->used=s;
    tail=s;
    if (s->flags&OBJ_CODE) {
        s->address=++functions;
        total+=s->data[3]+256*s->data[4];
        if (s->flags&OBJ_V4) version=4;
        else if (s->flags&OBJ_V3 && version<3) version=3;
        if (s->flags&OBJ_SCREEN) screen=1;
    }
    return s;
}

static void relocate(Section *s,int resolve) {
    Byte *p=s->fix;
    for (unsigned i=0;i<s->refs;i++) {
        unsigned offset=get32(p); p+=4;
        Byte *target=s->data+(offset&~SHORT_FIX);
        const char *name=(const char *)p;
        p+=strlen(name)+1;
        unsigned value;
        if (*name=='@') {
            if (!strcmp(name,"@heap")) value=heap;
            else if (!strcmp(name,"@space")) value=top-heap;
            else if (!strcmp(name,"@limit")) value=ram;
            else fail("Неизвестный адрес %s",name);
        } else {
            Section *other=use(name,s->owner);
            if ((offset&SHORT_FIX) && !(other->flags&OBJ_CODE)) fail("%s не является функцией",name);
            value=other->address;
        }
        if (!resolve) continue;
        if (offset&SHORT_FIX) { target[0]=value; target[1]=value>>8; }
        else patch(target,get32(target)+value);
    }
}

void link_program(Input *files,int count,const char *out,Options *opt) {
    unsigned id=0;
    version=2;
    for (int i=0;i<count;i++) read_object(files+i,&id);
    Section *entry=use("main",0);
    if (!(entry->flags&OBJ_CODE) || entry->data[1] || entry->data[2]!='i') fail("Нужен int main(void)");
    for (Section *s=head;s;s=s->used) relocate(s,0);
    if (functions>4096 || total>262144) fail("Превышен размер программы D2IR");
    unsigned next=4096,init=80;
    for (int bss=0;bss<2;bss++) {
        for (Section *s=head;s;s=s->used) {
            if ((s->flags&OBJ_CODE) || (!s->length)!=bss) continue;
            if (screen && next<321536 && next+s->size>65536) next=321536;
            s->address=next;
            next=(next+s->size+7)&~7u;
            if (next>67108864) fail("Слишком много данных");
            if (s->length) init=s->address+s->length;
        }
    }
    if (screen && next<321536) next=321536;
    heap=(next+15)&~15u;
    unsigned stack=opt->stack?opt->stack:65536;
    ram=opt->ram?opt->ram:(heap+stack+131072+65535)&~65535u;
    if (ram>67108864 || stack>ram || ram-stack<heap || (ram&15) || (stack&15))
        fail("Данные %u и стек %u не помещаются в %u байт ОЗУ",heap,stack,ram);
    top=ram-stack;
    for (Section *s=head;s;s=s->used) relocate(s,1);
    Buffer image={0};
    put(&image,"D2IR",4);
    byte(&image,version);
    word(&image,functions);
    word(&image,entry->address);
    number(&image,ram);
    number(&image,init);
    reserve(&image,init);
    Byte *data=image.p+image.n;
    memset(data,0,init);
    image.n+=init;
    patch(data+4,top);
    if (opt->title) {
        d2_app meta={{'D','2','A','P'},1,opt->kind,opt->icon,0,{0}};
        if (!*opt->title || strlen(opt->title)>=sizeof(meta.title)) fail("Длинное или пустое название");
        strcpy(meta.title,opt->title);
        memcpy(data+16,&meta,sizeof(meta));
    }
    Buffer map={0};
    for (Section *s=head;s;s=s->used) {
        if (!(s->flags&OBJ_CODE) && s->length) memcpy(data+s->address,s->data,s->length);
        if (opt->map) {
            char line[1152];
            int n=snprintf(line,sizeof(line),"%c %u %u %s\n",s->flags&OBJ_CODE?'F':'D',s->address,s->size,s->name);
            put(&map,line,n);
        }
    }
    for (Section *s=head;s;s=s->used)
        if (s->flags&OBJ_CODE) put(&image,s->data,s->length);
    if (opt->map) publish(opt->map,map.p,map.n);
    publish(out,image.p,image.n);
}
