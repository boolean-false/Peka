#include <desk.h>
#include <d2_app.h>
#include <pek_app.h>
#include <d2_document.h>

enum { OPEN=1, SOURCE, COPY, FIRST=100, EXAMPLES=10, WIDTH=572, SIDE=164 };
static desk_view view;
static struct Entry {
    char *file,*name,*title,*group,*text[3];
} items[EXAMPLES];
static char manifest[8192];
static int total,selected;

static char *next(char **p,char sep) {
    char *s=*p;
    if (!s) return NULL;
    *p=strchr(s,sep);
    if (*p) { **p=0; (*p)++; }
    unsigned n=strlen(s);
    if (n && s[n-1]=='\r') s[n-1]=0;
    return s;
}

static void load(void) {
    char path[256];
    if (pek_resource(path,"gallery.txt")) return;
    FILE *f=fopen(path,"rb");
    if (!f) return;
    int n=fread(manifest,1,sizeof(manifest),f);
    fclose(f);
    if (n<1 || n>=(int)sizeof(manifest)) return;
    char *p=manifest,*s;
    while (total<EXAMPLES && (s=next(&p,'\n')) && *s) {
        struct Entry *e=items+total;
        e->file=next(&s,'|'); e->name=next(&s,'|'); e->title=next(&s,'|'); e->group=s;
        for (int i=0;i<3;i++) e->text[i]=next(&p,'\n');
        if (!s || !e->text[2] || strlen(e->file)>32 || pek_leaf(e->file)!=e->file ||
            strchr(e->file,':') || (strchr(e->file,'.') && !d2_lua_path(e->file)) || !*e->file) return;
        total++;
    }
}

static int paint(void) {
    int height=total>5?46+total*24:172;
    int x=SIDE+14;
    desk_begin(&view,"Демо",WIDTH,height);
    desk_add(&view,DESK_BACKDROP,0,SIDE,0,WIDTH-SIDE,height,"",DESK_PAPER);
    desk_rect(&view,SIDE-1,0,1,height,DESK_EDGE);
    desk_add(&view,DESK_CAPTION,0,12,14,SIDE-24,16,"Примеры",DESK_INK);
    for (int i=0;i<total;i++)
        desk_control(&view,DESK_MENU,FIRST+i,5,39+i*24,SIDE-11,items[i].name,i==selected);
    if (!total) {
        desk_label(&view,x,14,"Рядом с программой нужен gallery.txt",DESK_INK);
        return desk_show(&view);
    }
    const struct Entry *e=items+selected;
    desk_add(&view,DESK_CAPTION,0,x,14,261,16,e->title,DESK_INK);
    desk_add(&view,DESK_LABEL,0,WIDTH-130,14,118,16,e->group,DESK_SLATE);
    for (int i=0;i<3;i++) desk_label(&view,x,42+i*18,e->text[i],DESK_INK);
    desk_rect(&view,x,height-51,WIDTH-x-14,1,DESK_FAINT);
    char file[80];
    snprintf(file,sizeof(file),d2_lua_path(e->file)?"%s":"%s.c",e->file);
    desk_add(&view,DESK_MONO,0,x,height-33,98,16,file,DESK_SLATE);
    desk_button(&view,SOURCE,277,height-36,86,"Исходник");
    desk_button(&view,COPY,371,height-36,89,"Своя копия");
    desk_button(&view,OPEN,468,height-36,90,"Запустить");
    return desk_show(&view);
}

static void copy_source(const char *path) {
    char name[256],target[256];
    snprintf(name,sizeof(name),"C:/home/documents/%s",pek_leaf(path));
    if (desk_ask(DESK_SAVE,"Своя копия",name,target)!=1 || !*target) return;
    const char *ext=strrchr(pek_leaf(target),'.');
    if (!ext || strcasecmp(ext,strrchr(path,'.'))) {
        desk_ask(DESK_ALERT,"Сохраните расширение исходного файла","",NULL);
        return;
    }
    char pair[512];
    int rc=pek_path(name,target);
    if (!rc) {
        unsigned n=strlen(path)+1;
        memcpy(pair,path,n);
        strcpy(pair+n,name);
        rc=d2_request(D2_COPY,0,0,0,pair,n+strlen(name)+1,0);
    }
    if (rc<0) desk_ask(DESK_ALERT,problem(rc),"",NULL);
    else desk_open(name);
}

static void start(int action) {
    if (!total) return;
    char rel[64],path[256];
    snprintf(rel,sizeof(rel),d2_lua_path(items[selected].file)?"src/%s":action==OPEN?"bin/%s.d2":"src/%s.c",items[selected].file);
    if (pek_resource(path,rel)<0) desk_ask(DESK_ALERT,"Слишком длинный путь","",NULL);
    else if (action==COPY) copy_source(path);
    else if (action==SOURCE) desk_open(path);
    else desk_launch(path,"");
}

int main(void) {
    load();
    char arg[256]={0};
    pek_argument(arg);
    for (int i=0;i<total;i++) if (!strcasecmp(items[i].file,arg)) selected=i;
    int dirty=1;
    for (;;) {
        if (dirty && paint()<0) break;
        dirty=0;
        desk_event e;
        int n=desk_poll(&e);
        if (n<0) break;
        if (!n) { d2_sleep_ms(30); continue; }
        int k=e.value,prev=selected;
        if (e.kind==DESK_CLICK) {
            if (k==OPEN || k==SOURCE || k==COPY) start(k);
            else if (k>=FIRST && k<FIRST+total) selected=k-FIRST;
        } else if (e.kind==DESK_KEY) {
            if (k==27) break;
            if (k==13) start(OPEN);
            else if (k==D2_F4) start(SOURCE);
            else if (k==19) start(COPY);
            else if (k==D2_UP_ARROW && selected>0) selected--;
            else if (k==D2_DOWN_ARROW && selected+1<total) selected++;
            else if (k==D2_HOME) selected=0;
            else if (k==D2_END && total) selected=total-1;
        } else if (e.kind==DESK_WHEEL && selected-k>=0 && selected-k<total) selected-=k;
        dirty=prev!=selected;
    }
    return 0;
}
