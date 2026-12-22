/* Обмен с приложением по каналу родителя. Окно не содержит адресов из чужого процесса */
#include "workspace.h"
#include <desk.h>

typedef struct {
    desk_canvas *canvas;
    unsigned char *image,*pending;
    unsigned received,expected;
    desk_event *queue;
    int count,capacity,focus;
    unsigned started;
    int answering,editor,gesture;
    desk_response response;
} Client;

int app_icon(unsigned id) {
    static const int icons[]={ICON_PROGRAM,ICON_CALC,ICON_CLOCK,ICON_EDIT,ICON_PAINT,
        ICON_IMAGE,ICON_SOUND,ICON_TERM,ICON_JOY,ICON_HELP,ICON_SETTINGS};
    return id<D2_APP_ICONS?icons[id]:ICON_PROGRAM;
}

static int valid(const desk_canvas *c,unsigned n) {
    const desk_view *v=&c->view;
    if (n<offsetof(desk_view,items) || v->version!=DESK_VERSION || v->count>DESK_ITEMS ||
        v->features>=64 || v->minw<160 || v->minw>628 || v->minh<48 || v->minh>338 ||
        v->w<v->minw || v->h<v->minh || v->w>MAX_W-12 || v->h>MAX_H-62 ||
        !v->title[0] || !memchr(v->title,0,sizeof(v->title))) return 0;
    if (!v->content) {
        if (n!=offsetof(desk_view,items)+v->count*sizeof(desk_item)) return 0;
    } else {
        if (n<offsetof(desk_canvas,data) || c->bytes>DESK_PIXELS ||
            n!=offsetof(desk_canvas,data)+c->bytes || c->x<0 || c->y<0 ||
            c->w<1 || c->h<1 || c->w>MAX_W || c->h>MAX_H ||
            (unsigned)c->x>v->w || (unsigned)c->y>v->h ||
            (unsigned)c->w>v->w-c->x || (unsigned)c->h>v->h-c->y) return 0;
        if (v->content==DESK_TEXT || v->content==DESK_CODE) {
            unsigned bytes=v->content==DESK_CODE?c->bytes/2:c->bytes;
            if (!bytes || c->data[bytes-1] || c->first>c->last || c->last>bytes ||
                c->rows<1 || c->rows>MAX_H/16 || c->cols<1 || c->cols>MAX_W/8 ||
                c->total>32769 || c->scroll>c->total) return 0;
            if (v->content==DESK_CODE) {
                if (bytes*2!=c->bytes) return 0;
                for (unsigned i=bytes;i<c->bytes;i++) if (c->data[i]>=48) return 0;
            }
        } else if (v->content==DESK_BITMAP) {
            if (c->cols<1 || c->rows<1 || c->cols>MAX_W || c->rows>MAX_H || !c->bytes) return 0;
            unsigned total=c->cols*c->rows;
            if (total>DESK_IMAGE_LIMIT || c->first>=total ||
                c->bytes!=(total-c->first>DESK_PIXELS?DESK_PIXELS:total-c->first)) return 0;
        } else return 0;
    }
    for (unsigned i=0;i<v->count;i++) {
        const desk_item *e=v->items+i;
        if (e->kind<DESK_LABEL || e->kind>DESK_CAPTION || !e->w || !e->h ||
            (e->kind==DESK_ICON && (e->color<DESK_DISK || e->color>DESK_PICKER || e->w<16 || e->h<16)) ||
            (unsigned)(e->x+e->w)>v->w || (unsigned)(e->y+e->h)>v->h ||
            (e->color>=48 && !(e->kind==DESK_RECT && e->color>=64 && e->color<=243)) ||
            !memchr(e->text,0,sizeof(e->text)) ||
            ((e->kind==DESK_LABEL || e->kind==DESK_CAPTION || e->kind==DESK_MONO) && e->h!=16) ||
            (e->kind!=DESK_LABEL && e->kind!=DESK_CAPTION && e->kind!=DESK_MONO && e->kind!=DESK_RECT && e->kind!=DESK_ICON &&
             e->kind!=DESK_BACKDROP && e->h!=21)) return 0;
    }
    return 1;
}

static void drain(Window *v,Client *c) {
    if (c->answering) {
        if (d2_post(v->pid,&c->response,sizeof(c->response))) return;
        c->answering=0;
    }
    if (c->count) {
        int n=min(c->count,DESK_EVENTS);
        if (!d2_post(v->pid,c->queue,n*sizeof(desk_event))) {
            c->count-=n;
            memmove(c->queue,c->queue+n,c->count*sizeof(desk_event));
        }
    }
}

static void post(Window *v,Client *c,int kind,int value,int x,int y) {
    if (kind==DESK_CLICK || kind==DESK_DOUBLE || kind==DESK_KEY) c->gesture=1;
    if (kind==DESK_FOCUS && !value) c->gesture=0;
    if (kind==DESK_KEY) {
        x=d2_key_down(D2_SCAN_LEFT_CTRL) || d2_key_down(D2_SCAN_RIGHT_CTRL);
        y=d2_key_down(D2_SCAN_LEFT_SHIFT) || d2_key_down(D2_SCAN_RIGHT_SHIFT);
    }
    desk_event e={kind,value,x,y};
    if (c->count && (kind==DESK_DRAG || kind==DESK_SIZE) && c->queue[c->count-1].kind==kind) {
        c->queue[c->count-1]=e;
        return;
    }
    if (c->count==c->capacity) {
        int n=c->capacity?c->capacity*2:16;
        if (n>1024) return;
        desk_event *q=realloc(c->queue,n*sizeof(*q));
        if (!q) return;
        c->capacity=n;
        c->queue=q;
    }
    c->queue[c->count++]=e;
    if (c->count==1) drain(v,c);
}

void client_form(Window *v,int action,const char *text,const char *second) {
    Client *c=v->state;
    c->response.event=(desk_event){DESK_RESULT,action,0,0};
    strcpy(c->response.text,text?text:"");
    strcpy(c->response.second,second?second:"");
    c->answering=1;
    drain(v,c);
}

void client_answer(Window *v,const char *text) { client_form(v,text!=NULL,text,NULL); }

static void update(Window *v,Client *c) {
    drain(v,c);
    if (modal()) return;
    union { desk_canvas page; desk_question q; } next;
    int n=d2_receive(v->pid,&next,sizeof(next));
    if (!n) {
        if (c->canvas || now-c->started<5000) return;
        message("Приложение не открыло окно");
    } else if (n==(int)sizeof(next.q) && next.q.magic==DESK_QUESTION &&
        next.q.kind>=DESK_ALERT && next.q.kind<=DESK_LAUNCH && !next.q.second[255] &&
        next.q.title[0] && memchr(next.q.title,0,sizeof(next.q.title)) &&
        memchr(next.q.initial,0,sizeof(next.q.initial))) {
        c->started=now;
        c->count=0;
        if (next.q.kind>=DESK_OPEN_EDITOR) {
            const char *path=next.q.initial;
            int accept=c->gesture && c->canvas && v==front() && *path;
            c->gesture=0;
            if (accept) {
                if (next.q.kind==DESK_TERMINAL) accept=terminal_prefill(path);
                else if (next.q.kind==DESK_OPEN_PATH) open_path(path);
                else if (next.q.kind==DESK_OPEN_EDITOR) open_editor(path);
                else if (has_extension(path,"d2") || d2_lua_path(path)) accept=execute(path,next.q.second,0,0)>=0;
                else accept=0;
            }
            if (v->used && v->state==c) client_answer(v,accept?"":NULL);
        } else if (next.q.kind==DESK_BUILD || next.q.kind==DESK_RUN) {
            if (c->editor && v==front() && c->canvas) build_document(v,next.q.initial,next.q.kind==DESK_RUN);
            else client_answer(v,NULL);
        } else prompt_client(v,next.q.kind,next.q.title,next.q.initial,next.q.second);
        return;
    } else if (n>0 && valid(&next.page,n)) {
        desk_view *page=&next.page.view;
        unsigned total=page->content==DESK_BITMAP?next.page.cols*next.page.rows:0;
        if (total>DESK_PIXELS) {
            if (!next.page.first) {
                free(c->pending);
                c->pending=malloc(total);
                if (!c->pending) { error_box(-12); close_window(v); return; }
                c->received=0;
                c->expected=total;
            }
            if (!c->pending || c->received!=next.page.first || total!=c->expected) {
                message("Нарушен порядок частей изображения");
                close_window(v);
                return;
            }
            memcpy(c->pending+c->received,next.page.data,next.page.bytes);
            c->received+=next.page.bytes;
            if (c->received<total) return;
            n=offsetof(desk_canvas,data);
        } else { free(c->pending); c->pending=NULL; }
        free(c->image);
        c->image=c->pending;
        c->pending=NULL;
        int fresh=!c->canvas;
        int saved=!fresh && (c->canvas->view.features&DESK_DIRTY) && !(page->features&DESK_DIRTY);
        desk_canvas *copy=realloc(c->canvas,n);
        if (!copy) { error_box(-12); close_window(v); return; }
        c->canvas=copy;
        memcpy(copy,&next.page,n);
        if (fresh) {
            v->w=min(W,page->w+12);
            v->h=min(BAR,page->h+34);
            int offset=0;
            for (int i=0;i<WINDOWS;i++)
                if (windows+i!=v && windows[i].used && windows[i].type==CLIENT && !windows[i].hidden) offset++;
            int shift=(page->content==DESK_TEXT || page->content==DESK_CODE) && find_window(FILES);
            v->x=clamp(shift?W-v->w-26-offset*16:(W-v->w)/2+offset*16,0,W-v->w);
            v->y=clamp(shift?BAR-v->h-20-offset*10:(BAR-v->h)/2+offset*10,0,BAR-v->h);
            v->maximized=0;
            int same=0;
            for (int i=0;i<WINDOWS;i++)
                if (windows+i!=v && windows[i].used && !strcasecmp(windows[i].key,v->key)) same++;
            if (!same) restore_geometry(v,page->minw+12,page->minh+34,page->features&DESK_RESIZABLE);
            apply_rule(v,page->minw+12,page->minh+34,page->features&DESK_RESIZABLE);
            rule_event(v,1);
            if (v->w!=(int)page->w+12 || v->h!=(int)page->h+34)
                client(v,RESIZE,0,0);
            client(v,FOCUS,front()==v,0);
        }
        strcpy(v->title,page->title);
        if (saved) folder_changed();
        if (!v->hidden) dirty=1;
        return;
    } else if (n<=D2_FAULT_OTHER && n>=D2_FAULT_TRAP) {
        char report[256];
        snprintf(report,sizeof(report),"%s\n%s",v->title,problem(n));
        message(report);
        v->pid=0;
    } else if (n!=FS_MISSING) message("Приложение прислало неверное окно");
    if (n==FS_MISSING) v->pid=0;
    close_window(v);
}

/* Запросы сборки принимает только редактор из Dev, в том числе по относительному пути */
static int installed(const char *name,const char *editor) {
    return !strcasecmp(leaf(name),leaf(editor)) && same_file(name,editor);
}

int start_app(const char *name,const char *args,int icon_id) {
    Window *v=open_window(CLIENT);
    if (!v) return FS_BUSY;
    Client *c=calloc(1,sizeof(Client));
    if (!c) { close_window(v); return -12; }
    v->state=c;
    snprintf(v->key,sizeof(v->key),"%s",leaf(name));
    c->editor=installed(name,"C:/apps/dev/code.d2");
    int pid=d2_start_linked(name,args);
    if (pid<1) { close_window(v); return pid; }
    // После kill ядро может переиспользовать PID до следующего опроса окон
    for (int i=0;i<WINDOWS;i++) {
        Window *old=windows+i;
        if (old->used && old->type==CLIENT && old->pid==pid) {
            old->pid=0;
            close_window(old);
            break;
        }
    }
    v->pid=pid;
    v->icon=c->editor?ICON_CODE:program_icon(name,icon_id,NULL);
    c->started=now;
    return 0;
}

int client_close(Window *v) {
    Client *c=v->state;
    if (!c || !c->canvas || !(c->canvas->view.features&DESK_ON_CLOSE)) return 0;
    post(v,c,DESK_CLOSE,0,0,0);
    return 1;
}

int client_dirty(Window *v) {
    Client *c=v->state;
    return c && c->canvas && (c->canvas->view.features&DESK_DIRTY);
}

int client_fits(Window *v,int width) {
    Client *c=v->state;
    if (!c || !c->canvas) return 0;
    desk_view *p=&c->canvas->view;
    return (p->features&DESK_RESIZABLE) && width>=(int)p->minw+12;
}

static int origin_x(Window *v,desk_view *p) {
    return p->features&DESK_RESIZABLE?6:max(6,(v->w-(int)p->w)/2);
}
static int origin_y(Window *v,desk_view *p) {
    return p->features&DESK_RESIZABLE?27:max(27,24+(v->h-(int)p->h-24)/2);
}

int client_cursor(Window *v,int x,int y) {
    Client *c=v->state;
    if (!c || !c->canvas) return ARROW;
    desk_canvas *f=c->canvas;
    x-=origin_x(v,&f->view);
    y-=origin_y(v,&f->view);
    if (f->view.content && inside(x,y,f->x,f->y,f->w,f->h))
        return f->view.content==DESK_BITMAP?(f->view.features&DESK_ILLUSTRATION?ARROW:CROSS):IBEAM;
    for (unsigned i=0;i<f->view.count;i++) {
        desk_item *e=f->view.items+i;
        if (e->kind==DESK_FIELD && inside(x,y,e->x,e->y,e->w,e->h)) return IBEAM;
    }
    return ARROW;
}

static void draw_text(desk_canvas *f,int x,int y,int active) {
    rect(x-5,y,f->w+10,f->h,CANVAS);
    int code=f->view.content==DESK_CODE;
    int gutter=code?(f->total>9999?48:38):0;
    int sx=x+7+gutter,sy=y+12;
    if (code) {
        rect(x-5,y,gutter+5,f->h,FACE);
        rect(x+gutter,y,1,f->h,EDGE);
    }
    const char *base=(const char *)f->data,*s=base;
    const unsigned char *color=f->data+f->bytes/2;
    for (int row=0;row<f->rows && *s;row++) {
        const char *line=s;
        int col=0,from=-1,to=0,part=0;
        const char *run=line;
        int yy=sy+row*17;
        if (code) {
            char number[12];
            snprintf(number,sizeof(number),"%u",f->scroll+row+1);
            mono(x+gutter-5-8*strlen(number),yy,number,SLATE,gutter,0);
            if (row==f->caret_y) rect(x+gutter+1,yy,f->w-gutter+4,17,TINT);
        }
        while (*s && *s!='\n') {
            unsigned pos=s-base;
            if (code && color[pos]!=color[run-base]) {
                mono(sx+part*8,yy,run,color[run-base],(col-part)*8,0);
                run=s;
                part=col;
            }
            int width=cell_width(utf8_get(&s));
            if (pos>=f->first && pos<f->last) {
                if (from<0) from=col;
                to=col+width;
            }
            col+=width;
        }
        mono(sx+part*8,yy,run,code?color[run-base]:INK,(f->cols-part)*8,0);
        if (from>=0) {
            int w=(to-from)*8;
            rect(sx+from*8,yy,w,17,SELECT);
            mono(sx+from*8,yy,line+byte_at(line,from),LIGHT,w,0);
        }
        if (*s) s++;
    }
    if (active && f->caret_y>=0 && f->caret_y<f->rows && f->caret_x>=0 && f->caret_x<f->cols)
        rect(sx+f->caret_x*8,sy+f->caret_y*17,1,16,INK);
    if (f->total>(unsigned)f->rows) {
        int h=f->h-6,thumb=max(8,h*f->rows/f->total);
        int start=(h-thumb)*f->scroll/(f->total-f->rows);
        rect(x+f->w-9,y+3,6,h,FACE);
        rect(x+f->w-9,y+3+start,6,thumb,SHADE);
    }
}

static void draw_item(desk_item *e,int x,int y) {
    x+=e->x; y+=e->y;
    int w=e->w,t=e->value;
    if (e->kind==DESK_LABEL || e->kind==DESK_CAPTION) label(x,y,e->text,e->color,w,e->kind==DESK_CAPTION);
    else if (e->kind==DESK_MONO) mono(x,y,e->text,e->color,w,0);
    else if (e->kind==DESK_BUTTON) button(x,y,w,e->text,t);
    else if (e->kind==DESK_ICON) {
        static const int symbols[]={0,ICON_DISK,ICON_PAINT,ICON_ERASE};
        tile(x,y,w,e->h,t?ACCENT:CANVAS,2);
        x+=(w-16)/2;
        y+=(e->h-16)/2;
        if (e->color<=DESK_ERASER) icon(x,y,symbols[e->color],1);
        else if (e->color==DESK_FILL) {
            line(x+6,y+2,x+1,y+7,INK);
            line(x+1,y+7,x+7,y+13,INK);
            line(x+7,y+13,x+12,y+8,INK);
            line(x+4,y,x+12,y+8,INK);
            for (int j=0;j<4;j++) rect(x+3+j,y+8+j,8-2*j,1,SEA);
            rect(x+13,y+10,2,5,SEA);
        } else if (e->color==DESK_LINE) line(x+1,y+14,x+14,y+1,INK);
        else if (e->color==DESK_BOX) box(x+1,y+2,14,12,t?ACCENT:CANVAS,INK);
        else if (e->color==DESK_OVAL) {
            static const unsigned char edge[]={4,2,1,0,0,0};
            for (int j=0;j<6;j++) {
                int a=edge[j],n=j?edge[j-1]-a:4;
                for (int k=0;k<2;k++) {
                    int r=k?y+13-j:y+2+j;
                    rect(x+1+a,r,max(n,1),1,INK);
                    rect(x+15-a-max(n,1),r,max(n,1),1,INK);
                }
            }
        } else if (e->color==DESK_PICKER) {
            line(x+3,y+9,x+9,y+3,INK);
            line(x+6,y+12,x+12,y+6,INK);
            line(x+3,y+9,x+3,y+12,INK);
            line(x+3,y+12,x+6,y+12,INK);
            line(x+4,y+11,x+7,y+8,SEA);
            line(x+2,y+13,x+1,y+14,SEA);
            line(x+7,y+2,x+13,y+8,INK);
            for (int j=0;j<4;j++) line(x+9+j,y+3+j,x+12+j,y+j,INK);
        } else for (int j=1;j<=13;j+=3) {
            rect(x+j,y+2,2,1,INK); rect(x+j,y+13,2,1,INK);
            if (j<13) { rect(x+1,y+j+1,1,2,INK); rect(x+14,y+j+1,1,2,INK); }
        }
    } else if (e->kind==DESK_MENU) {
        if (t) tile(x,y,w,21,TINT,2);
        label(x+6,y+2,e->text,INK,w-10,0);
    } else if (e->kind==DESK_FIELD) {
        box(x,y,w,21,CANVAS,t?SEA:EDGE);
        mono(x+5,y+2,e->text,INK,w-10,0);
        if (t) rect(x+5+min(w-10,(t-1)*8),y+3,1,15,INK);
    } else if (e->kind==DESK_CHECK) {
        box(x,y+3,14,14,CANVAS,EDGE);
        if (t) { line(x+3,y+10,x+6,y+13,SEA); line(x+6,y+13,x+11,y+6,SEA); }
        label(x+19,y+2,e->text,INK,w-19,0);
    } else if (e->kind==DESK_PROGRESS) {
        box(x,y,w,21,CANVAS,EDGE);
        rect(x+2,y+2,(w-4)*min(t,100)/100,17,SEA);
    } else rect(x,y,w,e->h,e->color);
}

void client(Window *v,int op,int a,int b) {
    Client *c=v->state;
    if (op==CLOSE) {
        if (v->pid) d2_request(D2_STOP,v->pid,0,D2_LINK,NULL,0,0);
        if (c) { free(c->image); free(c->pending); free(c->queue); free(c->canvas); free(c); }
        v->state=NULL;
        folder_changed();
        return;
    }
    if (!v->pid || !c) return;
    if (op==TICK) { update(v,c); return; }
    if (!c->canvas) {
        if (op==DRAW) middle(v->x+v->w/2,v->y+v->h/2,"Открытие...",SLATE,v->w-12);
        else if (op==KEY) post(v,c,DESK_KEY,a,0,0);
        return;
    }
    desk_canvas *canvas=c->canvas;
    desk_view *p=&canvas->view;
    int w=p->w,h=p->h;
    if (op==RESIZE) {
        v->w=min(W,max(v->w,p->minw+12));
        v->h=min(BAR,max(v->h,p->minh+34));
        v->x=min(v->x,W-v->w);
        v->y=min(v->y,BAR-v->h);
        if (p->features&DESK_RESIZABLE) post(v,c,DESK_SIZE,0,v->w-12,v->h-34);
    } else if (op==FOCUS) {
        if ((p->features&DESK_ON_FOCUS) && c->focus!=a) post(v,c,DESK_FOCUS,a,0,0);
        c->focus=a;
    }
    int x=origin_x(v,p),y=origin_y(v,p);
    if (op==DRAW) {
        x+=v->x; y+=v->y;
        clip(x-5,y,min(w,v->w-12)+10,min(h,v->h-30));
        for (unsigned i=0;i<p->count;i++)
            if (p->items[i].kind==DESK_BACKDROP) draw_item(p->items+i,x,y);
        if (p->content==DESK_TEXT || p->content==DESK_CODE) draw_text(canvas,x+canvas->x,y+canvas->y,a);
        else if (p->content==DESK_BITMAP)
            bitmap(x+canvas->x,y+canvas->y,canvas->w,canvas->h,c->image?c->image:canvas->data,canvas->cols,canvas->rows);
        for (unsigned i=0;i<p->count;i++)
            if (p->items[i].kind!=DESK_BACKDROP) draw_item(p->items+i,x,y);
    } else if (op==KEY) post(v,c,DESK_KEY,a,0,0);
    else if (op==WHEEL) post(v,c,DESK_WHEEL,a,0,0);
    else if ((op==TRACK || op==RELEASE) && (p->features&DESK_TRACK))
        post(v,c,op==TRACK?DESK_DRAG:DESK_RELEASE,0,a-x,b-y);
    else if ((op==PRESS || op==DOUBLE) && inside(a,b,x,y,w,h)) {
        int id=0;
        for (int i=(int)p->count-1;i>=0;i--) {
            desk_item *e=p->items+i;
            if (e->id && inside(a-x,b-y,e->x,e->y,e->w,e->h)) { id=e->id; break; }
        }
        int twice=op==DOUBLE && (p->features&DESK_TRACK);
        post(v,c,twice?DESK_DOUBLE:DESK_CLICK,id,a-x,b-y);
    }
}
