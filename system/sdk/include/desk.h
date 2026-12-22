#ifndef PEKA_DESK_H
#define PEKA_DESK_H

/* Окно PekOS. Программа владеет документом, рабочий стол хранит последний вид окна */
#include <d2_os.h>
#include <string.h>
#include <stddef.h>

enum {
    DESK_VERSION=4, DESK_ITEMS=56, DESK_EVENTS=16, DESK_LABEL=1, DESK_BUTTON, DESK_RECT, DESK_FIELD,
    DESK_CHECK, DESK_MENU, DESK_PROGRESS, DESK_MONO, DESK_ICON, DESK_BACKDROP, DESK_CAPTION,
    DESK_DISK=1, DESK_BRUSH, DESK_ERASER, DESK_FILL, DESK_LINE, DESK_BOX, DESK_SELECTION, DESK_OVAL, DESK_PICKER,
    DESK_CLICK=1, DESK_KEY, DESK_WHEEL, DESK_FOCUS, DESK_SIZE, DESK_CLOSE,
    DESK_DRAG, DESK_RELEASE, DESK_DOUBLE, DESK_RESULT,
    DESK_RESIZABLE=1, DESK_ON_FOCUS=2, DESK_ON_CLOSE=4, DESK_TRACK=8, DESK_DIRTY=16, DESK_ILLUSTRATION=32,
    DESK_INK=1, DESK_LIGHT=2, DESK_FACE=3, DESK_PAPER=4, DESK_EDGE=5, DESK_SLATE=7, DESK_NAVY=8,
    DESK_TEAL=9, DESK_FAINT=11, DESK_MINT=12, DESK_AMBER=19, DESK_RED=22, DESK_ACCENT=23,
    DESK_TEXT=1, DESK_BITMAP, DESK_CODE, DESK_PIXELS=24576, DESK_IMAGE_LIMIT=65536,
    DESK_QUESTION=0x3244514e, DESK_ALERT=1, DESK_CONFIRM, DESK_PROMPT, DESK_OPEN, DESK_SAVE, DESK_BUILD, DESK_RUN,
    DESK_CHANGES, DESK_REPLACE, DESK_OPEN_EDITOR, DESK_OPEN_PATH, DESK_TERMINAL, DESK_LAUNCH
};

typedef struct {
    unsigned short kind,id,x,y,w,h,color,value;
    char text[120];
} desk_item;

typedef struct {
    unsigned version,w,h,count,features,minw,minh,content;
    char title[80];
    desk_item items[DESK_ITEMS];
} desk_view;

/* Для DESK_KEY в x и y передаём состояние Ctrl и Shift при отправке клавиши */
typedef struct { int kind,value,x,y; } desk_event;

/* Один необязательный прямоугольник под элементами окна. Для текста выделение
   задано смещениями UTF-8. В DESK_CODE за текстом с нулём идёт столько же
   индексов цветов. Для пикселей используются индексы палитры PekOS */
typedef struct {
    desk_view view;
    int x,y,w,h,cols,rows,caret_x,caret_y;
    unsigned first,last,total,scroll,bytes;
    unsigned char data[DESK_PIXELS];
} desk_canvas;

typedef struct {
    unsigned magic,kind;
    char title[128],initial[256],second[256];
} desk_question;
typedef struct { desk_event event; char text[256],second[256]; } desk_response;

_Static_assert(offsetof(desk_view,items)+14*sizeof(desk_item)<=D2_PACKET,"desk_view");
_Static_assert(sizeof(desk_canvas)<=D2_CALL_MAX,"desk_canvas");

static inline void desk_begin(desk_view *v,const char *title,unsigned width,unsigned height) {
    v->version=DESK_VERSION;
    v->count=v->features=v->content=0;
    v->w=v->minw=width;
    v->h=v->minh=height;
    strncpy(v->title,title,sizeof(v->title)-1);
    v->title[sizeof(v->title)-1]=0;
}

static inline void desk_resize(desk_view *v,unsigned w,unsigned h) {
    v->features|=DESK_RESIZABLE;
    v->minw=w;
    v->minh=h;
}

static inline int desk_add(desk_view *v,int kind,int id,int x,int y,int w,int h,
                           const char *text,int color) {
    if (v->count>=DESK_ITEMS || x<0 || y<0 || w<=0 || h<=0 ||
        (unsigned)x>=v->w || (unsigned)y>=v->h || (unsigned)w>v->w-x || (unsigned)h>v->h-y ||
        (unsigned)id>65535 || ((unsigned)color>=48 && !(kind==DESK_RECT && color>=64 && color<=243)) ||
        strlen(text)>=sizeof(v->items[0].text)) return -22;
    desk_item *item=v->items+v->count++;
    item->kind=kind;
    item->id=id;
    item->x=x;
    item->y=y;
    item->w=w;
    item->h=h;
    item->color=color;
    item->value=0;
    strncpy(item->text,text,sizeof(item->text));
    return 0;
}

static inline int desk_label(desk_view *v,int x,int y,const char *text,int color) {
    return desk_add(v,DESK_LABEL,0,x,y,v->w-x,16,text,color);
}

static inline int desk_button(desk_view *v,int id,int x,int y,int width,const char *text) {
    return desk_add(v,DESK_BUTTON,id,x,y,width,21,text,DESK_FACE);
}

static inline int desk_rect(desk_view *v,int x,int y,int w,int h,int color) {
    return desk_add(v,DESK_RECT,0,x,y,w,h,"",color);
}

static inline int desk_control(desk_view *v,int kind,int id,int x,int y,int width,const char *text,int value) {
    int rc=desk_add(v,kind,id,x,y,width,21,text,DESK_FACE);
    if (!rc) v->items[v->count-1].value=value;
    return rc;
}

/* Короткие формы передаются без неиспользуемых элементов */
static inline int desk_send(const void *p,unsigned bytes) {
    int rc;
    while ((rc=d2_post(0,p,bytes))==-16) d2_sleep_ms(4);
    return rc;
}

static inline int desk_show(const desk_view *v) {
    if (v->content || v->count>DESK_ITEMS) return -22;
    return desk_send(v,offsetof(desk_view,items)+v->count*sizeof(desk_item));
}

static inline int desk_present(const desk_canvas *c) {
    if (!c->view.content || c->bytes>DESK_PIXELS) return -22;
    return desk_send(c,offsetof(desk_canvas,data)+c->bytes);
}

/* Большой растр передаём частями. Рабочий стол покажет новый кадр целиком */
static inline int desk_bitmap(desk_canvas *c,const unsigned char *pixels) {
    if (c->cols<1 || c->rows<1 || c->cols>DESK_IMAGE_LIMIT/c->rows) return -22;
    unsigned n=c->cols*c->rows;
    c->view.content=DESK_BITMAP;
    for (unsigned pos=0;pos<n;pos+=DESK_PIXELS) {
        c->first=pos;
        c->bytes=n-pos>DESK_PIXELS?DESK_PIXELS:n-pos;
        memcpy(c->data,pixels+pos,c->bytes);
        int rc=desk_present(c);
        if (rc<0) return rc;
    }
    return 0;
}

/* Неблокирующий опрос. Результат 1 означает одно событие, 0 - пустую очередь */
static inline desk_event *desk_events(int *remaining) {
    static desk_event list[DESK_EVENTS];
    static int at,total;
    if (!remaining) { total=at=0; return NULL; }
    if (at==total) {
        int n=d2_receive(0,list,sizeof(list));
        if (n<=0) { *remaining=n; return NULL; }
        if (n%sizeof(desk_event)) { *remaining=-22; return NULL; }
        total=n/sizeof(desk_event);
        at=0;
    }
    *remaining=total-at;
    return list+at++;
}

static inline int desk_poll(desk_event *e) {
    int n;
    desk_event *event=desk_events(&n);
    if (!event) return n;
    *e=*event;
    return 1;
}

/* Ввод до 255 байт. Во время диалога ждёт только запросившее его приложение */
static inline int desk_form(unsigned kind,const char *title,const char *initial,char *out,char *second) {
    desk_question q={.magic=DESK_QUESTION,.kind=kind};
    if (strlen(title)>=sizeof(q.title) || (initial && strlen(initial)>=sizeof(q.initial))) return -36;
    strcpy(q.title,title);
    if (initial) strcpy(q.initial,initial);
    if (second) {
        if (strlen(second)>=sizeof(q.second)) return -36;
        strcpy(q.second,second);
    }
    int rc=desk_send(&q,sizeof(q));
    if (rc<0) return rc;
    desk_events(NULL);
    for (;;) {
        desk_response answer;
        int n=d2_receive(0,&answer,sizeof(answer));
        if (n<0) return n;
        if (!n) { d2_sleep_ms(12); continue; }
        if (n!=sizeof(answer) || answer.event.kind!=DESK_RESULT) continue;
        if (out) {
            answer.text[255]=0;
            strcpy(out,answer.text);
        }
        if (second) {
            answer.second[255]=0;
            strcpy(second,answer.second);
        }
        return answer.event.value;
    }
}

static inline int desk_ask(unsigned kind,const char *title,const char *initial,char *out) {
    return desk_form(kind,title,initial,out,NULL);
}

/* Запросы к рабочему столу вызываются по нажатию клавиши или кнопки в окне */
static inline int desk_open(const char *path) {
    return desk_ask(DESK_OPEN_PATH,"Открыть",path,NULL);
}

static inline int desk_terminal(const char *command) {
    return desk_ask(DESK_TERMINAL,"Терминал",command,NULL);
}

static inline int desk_launch(const char *program,const char *args) {
    char text[256];
    if (args && strlen(args)>=sizeof(text)) return -36;
    strcpy(text,args?args:"");
    return desk_form(DESK_LAUNCH,"Запустить",program,NULL,text);
}

/* 1 - сохранить, 0 - отбросить, -1 - вернуться к документу */
static inline int desk_changes(const char *question) {
    char answer[256];
    if (desk_ask(DESK_CHANGES,question,"",answer)!=1) return -1;
    return strcmp(answer,"discard")!=0;
}
#endif
