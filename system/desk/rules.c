/* Правила читаются при входе и по запросу. События выполняются после изменения списка окон */
#include "workspace.h"

enum { PLACE, WHEN_OPEN, WHEN_CLOSE, RULES=32 };
typedef struct {
    char name[FS_NAMES];
    char value[LINE];
    int event;
} Rule;
static Rule rules[RULES];
static int count,queue[WINDOWS],pending,running;

static void option(const char *key,const char *value) {
    if (count==RULES || !*value) return;
    int event=PLACE;
    if (!strncasecmp(key,"open.",5)) { key+=5; event=WHEN_OPEN; }
    else if (!strncasecmp(key,"close.",6)) { key+=6; event=WHEN_CLOSE; }
    if (!*key) return;
    Rule *r=rules+count++;
    strcpy(r->name,key);
    strcpy(r->value,value);
    r->event=event;
}

void read_rules(void) {
    pending=count=0;
    if (system_drive) ini_load("C:/home/config/windows.ini",option);
}

static const char *name(const Window *v) {
    static const char *names[]={"files","terminal","settings","programs","tasks","","about"};
    return v->type==CLIENT?v->key:names[v->type];
}

void rule_created(Window *v) { v->by_rule=running; }

void rule_event(Window *v,int opening) {
    if (!count || v->by_rule || !*name(v)) return;
    for (int i=0;i<count && pending<WINDOWS;i++) {
        const Rule *r=rules+i;
        if (r->event==(opening?WHEN_OPEN:WHEN_CLOSE) && !strcasecmp(name(v),r->name))
            queue[pending++]=i;
    }
}

void run_rules(void) {
    if (!pending) return;
    const char *path=rules[queue[0]].value;
    pending--;
    memmove(queue,queue+1,pending*sizeof(*queue));
    if (*path!='@') {
        d2_app meta;
        if (strncasecmp(path,"C:/",3) || in_trash(path) || (!has_extension(path,"d2") && !d2_lua_path(path)) ||
            !d2_app_info(path,&meta) || meta.kind!=D2_WINDOW) return;
    }
    running=1;
    open_program(path);
    running=0;
}

void apply_rule(Window *v,int minw,int minh,int flexible) {
    if (!count) return;
    const char *action=NULL;
    for (int i=0;i<count;i++)
        if (rules[i].event==PLACE && !strcasecmp(name(v),rules[i].name)) action=rules[i].value;
    if (action) {
        int x=v->x,y=v->y,w=v->w,h=v->h;
        if (v->maximized) {
            w=min(v->w0,W);
            h=min(v->h0,BAR);
        }
        int right=!strcasecmp(action,"right");
        if (right || !strcasecmp(action,"left")) {
            if (flexible) { w=max(minw,W/2); h=BAR; }
            x=right?W-w:0;
            y=(BAR-h)/2;
        } else if (!strcasecmp(action,"max") && flexible) {
            if (!v->maximized) {
                v->x0=x; v->y0=y; v->w0=w; v->h0=h;
                v->x=v->y=0; v->w=W; v->h=BAR;
                v->maximized=1;
            }
            return;
        } else if (!strcasecmp(action,"center")) {
            x=(W-w)/2;
            y=(BAR-h)/2;
        } else if (!strcasecmp(action,"hide")) {
            v->hidden=1;
            return;
        } else if (sscanf(action,"%d %d",&x,&y)!=2) return;
        v->maximized=0;
        v->w0=v->w=clamp(w,minw,W);
        v->h0=v->h=clamp(h,minh,BAR);
        v->x0=v->x=clamp(x,0,W-v->w);
        v->y0=v->y=clamp(y,0,BAR-v->h);
    }
}
