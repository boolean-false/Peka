/* Просмотр и рисование через обычное окно SDK. Палитра и пиксели сохраняются в BMP */
#include <desk_file.h>
#include "../../os/picture.h"
#include <d2_document.h>

enum { WIDTH=482, HEIGHT=292, COLS=17, PAPER=243, HISTORY=4, NEW=1, OPEN, SAVE, UNDO,
       BRUSH, RUBBER, FILL, LINE_TOOL, RECTANGLE, SELECT, OVAL, PICKER, RESIZE, CUT, COPY, PASTE, CLEAR,
       CLOSE, REDO, CROP, FLIP_X, FLIP_Y, TURN };
static desk_image image,next,undo[HISTORY];
static desk_canvas canvas;
static unsigned char saved[D2_CALL_MAX],buffer[D2_CALL_MAX];
static unsigned short queue[DESK_PIXELS];
static char file[256];
static unsigned generation;
static int width=WIDTH,height=HEIGHT,brush=1,colour=8,tool=BRUSH,changed,previous[HISTORY],length;
static int tracking,last_x,last_y,from_x,from_y,menu,step,depth,redo;
static int selx,sely,selw,selh,dx,dy,moving;
static unsigned char colors[COLS]={100,101,111,152,183,243,236,230,195,160,136,166,141,148,105,69,243};
static const char *names[]={"Кисть","Ластик","Заливка","Линия","Прямоугольник","Выделение","Овал","Пипетка"};
static int clamp(int x,int a,int b) { return x<a?a:x>b?b:x; }
static int min(int a,int b) { return a<b?a:b; }
static int max(int a,int b) { return a>b?a:b; }
static void alert(const char *text) { desk_ask(DESK_ALERT,text,"",NULL); }
static void save(int ask);
static int discard(void) {
    if (!changed) return 1;
    int action=desk_changes("Сохранить изменения в рисунке?");
    if (action<=0) return !action;
    save(0);
    return !changed;
}

static int load(const char *name) {
    if (!*name) {
        image.w=image.original_w=160;
        image.h=image.original_h=100;
        memset(image.data,PAPER,image.w*image.h);
        file[0]=0;
        length=0;
        generation=0;
    } else {
        char path[256];
        unsigned serial=0;
        int rc=pek_path(path,name);
        desk_region r={0};
        if (!rc) rc=picture_read(&r,NULL,path);
        if (!rc) {
            r.maxw=r.maxh=192;
            if (r.original_w*r.original_h>DESK_PIXELS) {
                if (r.original_w>=r.original_h) r.maxh=128;
                else r.maxw=128;
            } else {
                r.maxw=min(192,r.original_w);
                r.maxh=min(192,r.original_h);
            }
            rc=picture_read(&r,next.data,path);
        }
        if (rc<0) { alert(picture_error(rc)); return 0; }
        next.w=r.w; next.h=r.h;
        next.original_w=r.original_w; next.original_h=r.original_h;
        int n=is_png(path)?-36:pek_read(path,&serial,buffer);
        if (n<0 && n!=-36) { alert(problem(n)); return 0; }
        if (n>=0) memcpy(saved,buffer,n);
        length=n;
        generation=serial;
        strcpy(file,path);
        image=next;
    }
    depth=step=redo=selw=moving=0;
    changed=tracking=0;
    return 1;
}

static int reduced(void) {
    return image.w!=image.original_w || image.h!=image.original_h || length<0;
}

static void save(int ask) {
    char target[256];
    unsigned serial=generation;
    int copy=reduced();
    char suggest[256]="C:/home/pictures/image.bmp";
    if (copy && *file) {
        const char *name=pek_leaf(file),*dot=strrchr(name,'.');
        if (dot && dot>name) snprintf(suggest,sizeof(suggest),"C:/home/pictures/%.*s.bmp",(int)(dot-name),name);
    }
    int ok=desk_save_target(target,copy?"":file,suggest,ask,&serial,saved,length,buffer);
    if (ok<=0) { if (ok<0) alert(problem(ok)); return; }
    if (copy && !strcasecmp(target,file)) { alert("Выберите другое имя для копии"); return; }
    const char *ext=strrchr(pek_leaf(target),'.');
    if (!ext || strcasecmp(ext,".bmp")) { alert("Укажите расширение .bmp"); return; }
    int n=desk_bmp_pack(&image,buffer);
    int rc=n<0?n:d2_request(D2_SAVE,0,0,0,buffer,n,0);
    if (rc<0) { alert(problem(rc)); return; }
    strcpy(file,target);
    generation=serial;
    length=n;
    memcpy(saved,buffer,n);
    image.original_w=image.w;
    image.original_h=image.h;
    changed=0;
    for (int i=0;i<HISTORY;i++) previous[i]=1;
    selw=moving=0;
}

static void remember(void) {
    redo=0;
    previous[step]=changed;
    undo[step]=image;
    step=(step+1)%HISTORY;
    if (depth<HISTORY) depth++;
}

static desk_image *before(void) { return undo+(step+HISTORY-1)%HISTORY; }

static void restore(int forward) {
    if (forward?!redo:!depth) return;
    if (!forward) step=(step+HISTORY-1)%HISTORY;
    next=undo[step];
    undo[step]=image;
    image=next;
    int dirty=previous[step];
    previous[step]=changed;
    changed=dirty;
    if (forward) { step=(step+1)%HISTORY; depth++; redo--; }
    else { depth--; redo++; }
    tracking=selw=moving=0;
}

static const struct { const char *name; int id; } commands[][7]={
    {{"Новый        Ctrl+N",NEW},{"Открыть      Ctrl+O",OPEN},{"Сохранить    Ctrl+S",SAVE},
     {"Сохранить как    F4",D2_F4},{"Закрыть      Ctrl+W",CLOSE}},
    {{"Отменить     Ctrl+Z",UNDO},{"Повторить    Ctrl+Y",REDO},{"Вырезать     Ctrl+X",CUT},{"Копировать   Ctrl+C",COPY},
     {"Вставить     Ctrl+V",PASTE},{"Удалить         Del",CLEAR}},
    {{"Изменить размер",RESIZE},{"Обрезать выделение",CROP},{"Отразить по горизонтали",FLIP_X},
     {"Отразить по вертикали",FLIP_Y},{"Повернуть на 90°",TURN},{"Очистить холст",CLEAR}}
};

static int show(void) {
    desk_view *v=&canvas.view;
    char title[80];
    const char *leaf=file;
    for (const char *s=file;*s;s++) if (*s=='/' || *s=='\\') leaf=s+1;
    snprintf(title,sizeof(title),"%s%s  -  Рисование",changed?"* ":"",*file?leaf:"Без имени");
    desk_begin(v,title,width,height);
    desk_resize(v,458,284);
    v->features|=DESK_TRACK|DESK_ON_CLOSE|DESK_ON_FOCUS|(changed?DESK_DIRTY:0);
    v->content=DESK_BITMAP;
    int bgw=width-77,bgh=height-82;
    int scale=max(1,min((bgw-8)/image.w,(bgh-8)/image.h));
    canvas.w=image.w*scale;
    canvas.h=image.h*scale;
    canvas.x=66+(bgw-canvas.w)/2;
    canvas.y=25+(bgh-canvas.h)/2;
    canvas.cols=image.w; canvas.rows=image.h;
    canvas.bytes=image.w*image.h;
    memcpy(canvas.data,image.data,canvas.bytes);
    if (selw) {
        int x=selx+dx,y=sely+dy;
        for (int i=0;i<selw;i++) {
            canvas.data[y*image.w+x+i]=canvas.data[(y+selh-1)*image.w+x+i]=(i&1)?64:PAPER;
        }
        for (int i=0;i<selh;i++) {
            canvas.data[(y+i)*image.w+x]=canvas.data[(y+i)*image.w+x+selw-1]=(i&1)?64:PAPER;
        }
    }
    desk_add(v,DESK_BACKDROP,0,66,25,bgw,bgh,"",DESK_EDGE);
    desk_add(v,DESK_BACKDROP,0,67,26,bgw-2,bgh-2,"",DESK_FAINT);
    for (int i=0;i<8;i++) {
        desk_add(v,DESK_ICON,BRUSH+i,7+i%2*30,33+i/2*30,27,27,"",DESK_BRUSH+i);
        v->items[v->count-1].value=tool==BRUSH+i;
    }
    for (int i=0;i<3;i++) {
        int n=1+i*2,y=155+i*24;
        desk_add(v,DESK_RECT,30+i,7,y,54,21,"",brush==n?10:DESK_PAPER);
        desk_add(v,DESK_RECT,30+i,34-n/2,y+10-n/2,n,n,"",DESK_INK);
    }
    int x=68,y=height-48;
    desk_rect(v,x+colour*23-2,y-2,24,24,DESK_INK);
    for (int i=0;i<COLS;i++) desk_add(v,DESK_RECT,40+i,x+23*i,y,20,20,"",colors[i]);
    char size[48];
    snprintf(size,sizeof(size),"%d x %d%s",image.w,image.h,reduced()?"   Копия BMP":"");
    desk_label(v,6,height-16,size,DESK_SLATE);
    desk_label(v,width-134,height-16,names[tool-BRUSH],DESK_SLATE);
    desk_control(v,DESK_MENU,60,0,0,47,"Файл",menu==1);
    desk_control(v,DESK_MENU,61,48,0,64,"Правка",menu==2);
    desk_control(v,DESK_MENU,62,113,0,58,"Холст",menu==3);
    if (menu) {
        int t=menu-1,left=t==2?113:t==1?48:0,n=0;
        while (commands[t][n].name) n++;
        int mw=t==2?202:178;
        desk_rect(v,left,21,mw,n*21+2,DESK_NAVY);
        desk_rect(v,left+1,22,mw-2,n*21,DESK_PAPER);
        for (int i=0;i<n;i++) desk_control(v,DESK_MENU,70+i,left+3,22+i*21,mw-6,commands[t][i].name,0);
    }
    return desk_present(&canvas);
}

static void dot(int x,int y) {
    int radius=brush/2;
    for (int j=max(0,y-radius);j<=min(y+radius,image.h-1);j++) {
        for (int i=max(0,x-radius);i<=min(x+radius,image.w-1);i++) {
            unsigned char *p=image.data+j*image.w+i;
            int color=tool==RUBBER?PAPER:colors[colour];
            if (*p!=color) { *p=color; changed=1; }
        }
    }
}

/* Между двумя событиями мышь может перескочить сразу несколько пикселей */
static void stroke(int x,int y) {
    int dx=abs(x-last_x),dy=abs(y-last_y),sx=last_x<x?1:-1,sy=last_y<y?1:-1;
    int err=dx-dy;
    for (;;) {
        dot(last_x,last_y);
        if (x==last_x && y==last_y) break;
        int twice=err*2;
        if (twice>-dy) { err-=dy; last_x+=sx; }
        if (twice<dx) { err+=dx; last_y+=sy; }
    }
}

/* Проходим по обеим осям. Тогда край вытянутого овала тоже непрерывен */
static void oval(int x,int y) {
    int left=min(x,from_x),top=min(y,from_y);
    int w=abs(x-from_x),h=abs(y-from_y);
    if (w<2 || h<2) { stroke(x,y); return; }
    for (int axis=0;axis<2;axis++) {
        int a=axis?h:w,b=axis?w:h,j=b/2;
        for (int i=0;i<=a/2;i++) {
            int target=4*i*(a-i)*b*b;
            while (j>0) {
                int d=b-2*j;
                if (target<=(d*d+2*d+2)*a*a) break;
                j--;
            }
            int u=axis?j:i,v=axis?i:j;
            dot(left+u,top+v); dot(left+w-u,top+v);
            dot(left+u,top+h-v); dot(left+w-u,top+h-v);
        }
    }
}

static void enqueue(int pos,int color,int *tail) {
    if (image.data[pos]!=color) return;
    image.data[pos]=colors[colour];
    queue[(*tail)++]=pos;
}

static void fill(int x,int y) {
    int pos=y*image.w+x,old=image.data[pos],count=0;
    if (colors[colour]==old) return;
    remember();
    enqueue(pos,old,&count);
    for (int i=0;i<count;i++) {
        int p=queue[i];
        if (p%image.w) enqueue(p-1,old,&count);
        if (p%image.w+1<image.w) enqueue(p+1,old,&count);
        if (p>=image.w) enqueue(p-image.w,old,&count);
        if (p+image.w<image.w*image.h) enqueue(p+image.w,old,&count);
    }
    changed=1;
}

static void resize_image(void) {
    char text[256],*end;
    snprintf(text,sizeof(text),"%d x %d",image.w,image.h);
    if (desk_ask(DESK_PROMPT,"Размер холста, до 24 576 точек",text,text)!=1) return;
    int w=strtol(text,&end,10);
    while (*end==' ') end++;
    if (*end=='x' || *end=='X' || *end==',') end++;
    else if (!strncmp(end,"х",2) || !strncmp(end,"×",2)) end+=2;
    int h=strtol(end,&end,10);
    while (*end==' ') end++;
    if (*end || w<1 || w>192 || h<1 || h>192 || w*h>DESK_PIXELS) { alert("Допустимо 192 x 128 или 128 x 192"); return; }
    if (w==image.w && h==image.h) return;
    remember();
    int copy=reduced();
    memset(next.data,PAPER,w*h);
    for (int i=0;i<min(h,image.h);i++)
        memcpy(next.data+i*w,image.data+i*image.w,min(w,image.w));
    memcpy(image.data,next.data,w*h);
    image.w=w; image.h=h;
    if (!copy) { image.original_w=w; image.original_h=h; }
    changed=1;
    selw=0;
}

static void transform(int op) {
    int w=image.w,h=image.h;
    if (op==CROP && !selw) { alert("Сначала выделите область рисунка"); return; }
    int copy=reduced();
    remember();
    if (op==CROP) {
        for (int j=0;j<selh;j++) memcpy(next.data+j*selw,image.data+(sely+j)*w+selx,selw);
        image.w=selw;
        image.h=selh;
    } else {
        for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
            int dest=op==TURN?x*h+h-1-y:op==FLIP_X?y*w+w-1-x:(h-1-y)*w+x;
            next.data[dest]=image.data[y*w+x];
        }
        if (op==TURN) { image.w=h; image.h=w; }
    }
    memcpy(image.data,next.data,image.w*image.h);
    if (!copy) { image.original_w=image.w; image.original_h=image.h; }
    selw=0;
    changed=1;
}

static void clear_selection(void) {
    for (int j=0;j<selh;j++) memset(image.data+(sely+j)*image.w+selx,PAPER,selw);
}

static void clipboard(int k) {
    if (k==PASTE) {
        int n=d2_clip_get(buffer,D2_CALL_MAX);
        if (n<8 || memcmp(buffer,"PIMG",4)) return;
        int w=buffer[4],h=buffer[5];
        if (!w || !h || w>image.w || h>image.h || n!=w*h+8) {
            alert("Фрагмент больше холста");
            return;
        }
        remember();
        tool=SELECT;
        selx=sely=dx=dy=0;
        selw=w; selh=h;
        for (int j=0;j<h;j++) memcpy(image.data+j*image.w,buffer+8+j*w,w);
        changed=1;
    } else {
        if (!selw) return;
        if (k!=CLEAR) {
            memcpy(buffer,"PIMG",4);
            buffer[4]=selw; buffer[5]=selh; buffer[6]=buffer[7]=0;
            for (int j=0;j<selh;j++) memcpy(buffer+8+j*selw,image.data+(sely+j)*image.w+selx,selw);
            int err=d2_clip_set(buffer,8+selw*selh);
            if (err<0) { alert(problem(err)); return; }
        }
        if (k!=COPY) { remember(); clear_selection(); selw=0; changed=1; }
    }
}

static void action(int k) {
    if (k==NEW && discard()) load("");
    else if (k==OPEN) {
        char path[256];
        if (discard() && desk_ask(DESK_OPEN,"Открыть рисунок",file,path)==1 && *path) load(path);
    } else if (k==SAVE || k==D2_F4) save(k==D2_F4);
    else if (k==UNDO || k==REDO) restore(k==REDO);
    else if (k>=CROP && k<=TURN) transform(k);
    else if (k==RESIZE) resize_image();
    else if (k==CLEAR && !selw) { remember(); memset(image.data,PAPER,image.w*image.h); changed=1; }
    else if (k>=CUT && k<=CLEAR) clipboard(k);
    else if (k>=BRUSH && k<=PICKER) { tool=k; selw=0; }
    else if (k>=30 && k<33) brush=1+(k-30)*2;
    else if (k>=40 && k<40+COLS) { colour=k-40; if (tool==RUBBER) tool=BRUSH; }
}

static void started(int x,int y) {
    from_x=last_x=x;
    from_y=last_y=y;
    dx=dy=moving=0;
    if (tool==PICKER) {
        colour=COLS-1;
        colors[colour]=image.data[y*image.w+x];
        tool=BRUSH;
        return;
    }
    if (tool==FILL) { fill(x,y); return; }
    tracking=1;
    if (tool==SELECT) {
        moving=selw && x>=selx && x<selx+selw && y>=sely && y<sely+selh;
        if (!moving) { selx=x; sely=y; selw=selh=1; return; }
    }
    remember();
}

static void motion(int x,int y,int release) {
    if (tool==SELECT && !moving) {
        selx=min(from_x,x); sely=min(from_y,y);
        selw=abs(x-from_x)+1; selh=abs(y-from_y)+1;
    } else if (tool==SELECT) {
        desk_image *src=before();
        memcpy(image.data,src->data,image.w*image.h);
        dx=clamp(x-from_x,-selx,image.w-selx-selw);
        dy=clamp(y-from_y,-sely,image.h-sely-selh);
        clear_selection();
        for (int j=0;j<selh;j++) memcpy(image.data+(sely+dy+j)*image.w+selx+dx,
                                         src->data+(sely+j)*image.w+selx,selw);
        changed=dx || dy || previous[(step+HISTORY-1)%HISTORY];
        if (release) { selx+=dx; sely+=dy; dx=dy=moving=0; }
    } else if (tool==LINE_TOOL || tool==RECTANGLE || tool==OVAL) {
        memcpy(image.data,before()->data,image.w*image.h);
        changed=previous[(step+HISTORY-1)%HISTORY];
        last_x=from_x; last_y=from_y;
        if (tool==OVAL) oval(x,y);
        else if (tool==RECTANGLE) {
            stroke(x,from_y);
            stroke(x,y);
            stroke(from_x,y);
            stroke(from_x,from_y);
        } else stroke(x,y);
    } else stroke(x,y);
    if (release) tracking=0;
}

static int handle(desk_event *e) {
    int k=e->value;
    if (e->kind==DESK_CLOSE) return discard();
    if (e->kind==DESK_SIZE) { width=e->x; height=e->y; }
    if (e->kind==DESK_FOCUS && !k) menu=0;
    if (e->kind==DESK_KEY || e->kind==DESK_SIZE || e->kind==DESK_FOCUS) {
        if (moving) { selx+=dx; sely+=dy; dx=dy=moving=0; }
        tracking=0;
    }
    if (e->kind==DESK_KEY) {
        if (k==27 && menu) { menu=0; return 0; }
        if (k==27 && selw) { selw=0; return 0; }
        menu=0;
        if (k==27 || k==23) return discard();
        if (k==19 || k==D2_F2) action(SAVE);
        if (k==D2_F4) action(k);
        if (k==15) action(OPEN);
        if (k==14) action(NEW);
        if (k==26) action(UNDO);
        if (k==25) action(REDO);
        if (k==3 || k==24 || k==22) action(k==22?PASTE:k==3?COPY:CUT);
        if (k==D2_DELETE && selw) action(CLEAR);
        if (k==1) { tool=SELECT; selx=sely=dx=dy=0; selw=image.w; selh=image.h; }
        if (k==18) action(RESIZE);
        if (k>='1' && k<='8') action(BRUSH+k-'1');
        if (k==D2_LEFT_ARROW || k==D2_RIGHT_ARROW) action(40+(colour+(k==D2_LEFT_ARROW?COLS-1:1))%COLS);
    }
    int press=e->kind==DESK_CLICK || e->kind==DESK_DOUBLE;
    if (press) {
        tracking=0;
        if (k>=60 && k<=62) { menu=menu==k-59?0:k-59; return 0; }
        if (menu) {
            int m=menu-1;
            menu=0;
            if (k>=70 && k<76) {
                int id=commands[m][k-70].id;
                if (id==CLOSE) return discard();
                if (m==2 && id==CLEAR) selw=0;
                action(id);
            }
            return 0;
        }
        if (k) { action(k); return 0; }
    }
    if (press || (tracking && (e->kind==DESK_DRAG || e->kind==DESK_RELEASE))) {
        int x=e->x-canvas.x,y=e->y-canvas.y;
        if (press && (x<0 || y<0 || x>=canvas.w || y>=canvas.h)) return 0;
        x=min(image.w-1,max(0,x)*image.w/canvas.w);
        y=min(image.h-1,max(0,y)*image.h/canvas.h);
        if (press) started(x,y);
        if (tracking) motion(x,y,e->kind==DESK_RELEASE);
    }
    return 0;
}

int main(void) {
    char name[256];
    int n=d2_arguments(name,sizeof(name));
    if (n<0) return 1;
    if (n>1 && name[0]=='"' && name[n-1]=='"') {
        name[n-1]=0;
        memmove(name,name+1,n-1);
    }
    if (!load(name)) return 1;
    for (;;) {
        if (show()<0) return 1;
        desk_event e;
        int rc;
        while (!(rc=desk_poll(&e))) d2_sleep_ms(12);
        if (rc<0) return 1;
        do {
            if (handle(&e)) return 0;
        } while (desk_poll(&e)>0);
    }
}
