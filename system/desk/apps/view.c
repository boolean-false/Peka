/* При увеличении перечитываем участок оригинала, а не растягиваем миниатюру */
#include <desk_file.h>
#include "../../os/picture.h"
#include <d2_document.h>

enum { PREV=1,NEXT,SMALLER,LARGER,FIT,EDIT,OPEN,ACTUAL };
enum { CACHE_PIXELS=1024*1024 };
static desk_canvas canvas;
static unsigned char pixels[DESK_IMAGE_LIMIT];
static desk_region region;
static unsigned char *cache;
static int width=446,height=281,zoom,ratio,cx,cy,number,total,drag,lastx,lasty,remx,remy;
static char path[256],prev[256],next[256];
static unsigned serial;
static int min(int a,int b) { return a<b?a:b; }
static int max(int a,int b) { return a>b?a:b; }
static int clamp(int x,int a,int b) { return min(b,max(x,a)); }
static const char *leaf(const char *s) {
    const char *p=s;
    while (*s) { if (*s=='/' || *s=='\\') p=s+1; s++; }
    return p;
}

static void neighbours(void) {
    int index=0;
    const char *base=leaf(path);
    char dir[256],low[48]="",high[48]="",before[48]="",after[48]="";
    snprintf(dir,sizeof(dir),"%.*s",(int)(base-path),path);
    d2_dirent e;
    total=0; number=1;
    prev[0]=next[0]=0;
    while ((index=d2_next(dir,index,&e))>0) {
        const char *ext=strrchr(e.name,'.');
        if (e.type!=1 || !ext || (strcasecmp(ext,".bmp") && strcasecmp(ext,".png")) || strlen(dir)+strlen(e.name)>=256) continue;
        total++;
        if (!low[0] || strcasecmp(e.name,low)<0) strcpy(low,e.name);
        if (!high[0] || strcasecmp(e.name,high)>0) strcpy(high,e.name);
        int order=strcasecmp(e.name,base);
        if (order<0) {
            number++;
            if (!before[0] || strcasecmp(e.name,before)>0) strcpy(before,e.name);
        } else if (order>0 && (!after[0] || strcasecmp(e.name,after)<0)) strcpy(after,e.name);
    }
    if (total>1) {
        snprintf(prev,sizeof(prev),"%s%s",dir,*before?before:high);
        snprintf(next,sizeof(next),"%s%s",dir,*after?after:low);
    }
}

static int medium(const char *s,unsigned *generation) {
    d2_drive disk;
    int rc=d2_disk_info(d2_drive_index(s[0]),&disk);
    if (!rc) *generation=disk.generation;
    return rc;
}

static void viewport(desk_region *r,int x,int y,int w,int h) {
    r->x=x;
    r->y=y;
    r->width=w;
    r->height=h;
    r->maxw=w*h<=DESK_IMAGE_LIMIT?min(w,width-18):320;
    r->maxh=w*h<=DESK_IMAGE_LIMIT?min(h,height-78):200;
}

static int load(const char *name) {
    char target[256];
    desk_region r={0};
    unsigned id=0;
    int rc=pek_path(target,name);
    if (!rc) rc=medium(target,&id);
    if (!rc) rc=picture_read(&r,NULL,target);
    unsigned char *decoded=NULL;
    if (!rc) {
        free(cache);
        cache=NULL;
    }
    if (!rc && is_png(target) && r.original_w*r.original_h<=CACHE_PIXELS) {
        decoded=malloc(r.original_w*r.original_h);
        if (decoded) {
            r.maxw=r.original_w;
            r.maxh=r.original_h;
            rc=png_read(&r,decoded,target);
            if (rc==-12) { free(decoded); decoded=NULL; rc=0; }
            else if (!rc && (r.w!=r.maxw || r.h!=r.maxh || r.original_w!=r.w || r.original_h!=r.h)) rc=-116;
        }
    }
    if (!rc && !decoded) {
        /* Повреждённый файл при перелистывании не должен закрыть предыдущий рисунок */
        int w=r.original_w,h=r.original_h;
        viewport(&r,0,0,w,h);
        unsigned char *preview=malloc(r.maxw*r.maxh);
        rc=preview?picture_read(&r,preview,target):-12;
        if (!rc && (r.original_w!=w || r.original_h!=h)) rc=-116;
        if (!rc) memcpy(pixels,preview,r.w*r.h);
        free(preview);
    }
    if (rc<0) {
        free(decoded);
        char text[128];
        snprintf(text,sizeof(text),"%s\n%s",picture_error(rc),leaf(name));
        desk_ask(DESK_ALERT,text,"",NULL);
        return 0;
    }
    cache=decoded;
    strcpy(path,target);
    serial=id;
    region=r;
    cx=r.original_w/2;
    cy=r.original_h/2;
    zoom=drag=0;
    neighbours();
    return 1;
}

static int show(void) {
    char s[80];
    desk_view *v=&canvas.view;
    snprintf(s,sizeof(s),"%s  -  Просмотр",leaf(path));
    desk_begin(v,s,width,height);
    desk_resize(v,422,181);
    v->features|=DESK_TRACK;
    int w=region.original_w,h=region.original_h,rw=width-18,rh=height-78;
    ratio=zoom?zoom:max(1,min(100,min(rw*100/w,rh*100/h)));
    int sw=min(w,max(1,rw*100/ratio)),sh=min(h,max(1,rh*100/ratio));
    if (zoom>=100 && sw*sh>DESK_IMAGE_LIMIT) {
        sw=min(sw,max(320,DESK_IMAGE_LIMIT/sh));
        sh=min(sh,DESK_IMAGE_LIMIT/sw);
    }
    int x=clamp(cx-sw/2,0,w-sw),y=clamp(cy-sh/2,0,h-sh);
    cx=x+sw/2; cy=y+sh/2;
    desk_region r={0};
    viewport(&r,x,y,sw,sh);
    if (region.x!=x || region.y!=y || region.width!=sw || region.height!=sh ||
        region.maxw!=r.maxw || region.maxh!=r.maxh) {
        unsigned id=0;
        if (medium(path,&id) || id!=serial) return -116;
        int rc=0;
        if (!cache) rc=picture_read(&r,pixels,path);
        else {
            r.original_w=w; r.original_h=h;
            rc=desk_region_fit(&r);
            if (!rc) for (int j=0;j<r.h;j++) {
                const unsigned char *src=cache+(y+j*sh/r.h)*w+x;
                if (sw==r.w) memcpy(pixels+j*r.w,src,r.w);
                else for (int i=0;i<r.w;i++) pixels[j*r.w+i]=src[i*sw/r.w];
            }
        }
        if (rc<0) return rc;
        if (r.original_w!=w || r.original_h!=h) return -116;
        region=r;
    }
    canvas.cols=region.w; canvas.rows=region.h;
    canvas.w=max(1,sw*ratio/100); canvas.h=max(1,sh*ratio/100);
    canvas.x=(width-canvas.w)/2;
    canvas.y=37+(height-61-canvas.h)/2;
    desk_add(v,DESK_BACKDROP,0,0,32,width,height-53,"",DESK_FAINT);
    desk_add(v,DESK_BACKDROP,0,canvas.x+3,canvas.y+3,canvas.w,canvas.h,"",DESK_INK);
    desk_button(v,PREV,5,4,28,"←");
    desk_button(v,NEXT,38,4,28,"→");
    desk_button(v,SMALLER,80,4,26,"-");
    snprintf(s,sizeof(s),"%d%%",ratio);
    desk_label(v,116,7,s,DESK_INK);
    desk_button(v,LARGER,164,4,26,"+");
    desk_button(v,FIT,198,4,78,"Вписать");
    desk_button(v,ACTUAL,282,4,49,"1:1");
    desk_button(v,EDIT,width-93,4,88,"Рисовать");
    snprintf(s,sizeof(s),"%d x %d    %s",w,h,is_png(path)?"PNG":"BMP");
    desk_label(v,5,height-16,s,DESK_SLATE);
    if (total>0) {
        snprintf(s,sizeof(s),"%d из %d",number,total);
        desk_label(v,width-97,height-16,s,DESK_SLATE);
    }
    return desk_bitmap(&canvas,pixels);
}

static void action(int k) {
    if (k==PREV && *prev) load(prev);
    else if (k==NEXT && *next) load(next);
    else if (k==FIT) zoom=0;
    else if (k==ACTUAL) zoom=100;
    else if (k==LARGER || k==SMALLER) {
        static const int levels[]={5,10,20,25,33,50,67,75,100,125,150,200,300,400,600,800};
        if (k==LARGER) {
            for (int i=0;i<16;i++) if (levels[i]>ratio) { zoom=levels[i]; break; }
        } else {
            for (int i=15;i>=0;i--) if (levels[i]<ratio) { zoom=levels[i]; break; }
        }
    } else if (k==EDIT) {
        unsigned id=0;
        if (medium(path,&id) || id!=serial) desk_ask(DESK_ALERT,problem(-116),"",NULL);
        else desk_ask(DESK_OPEN_EDITOR,"Рисование",path,NULL);
    } else if (k==OPEN) {
        char file[256];
        if (desk_ask(DESK_OPEN,"Открыть рисунок",path,file)==1 && *file) load(file);
    }
}

int main(void) {
    char name[256];
    int n=d2_arguments(name,sizeof(name));
    if (n<0) return 1;
    if (n>1 && name[0]=='"' && name[n-1]=='"') {
        name[n-1]=0;
        memmove(name,name+1,n-1);
    }
    if (!*name && desk_ask(DESK_OPEN,"Открыть рисунок","C:/home/pictures/",name)!=1) return 0;
    if (!load(name)) return 0;
    for (;;) {
        /* Большой PNG читаем заново только в конце перетаскивания */
        int rc=drag && !cache && is_png(path)?0:show();
        if (rc<0) {
            if (rc!=-2) desk_ask(DESK_ALERT,picture_error(rc),"",NULL);
            return 1;
        }
        desk_event e;
        while (!(rc=desk_poll(&e))) d2_sleep_ms(16);
        if (rc<0) return 1;
        do {
            int k=e.value;
            if (e.kind==DESK_SIZE) { width=e.x; height=e.y; }
            if (e.kind==DESK_WHEEL) action(k>0?LARGER:SMALLER);
            if (e.kind==DESK_KEY) {
                if (k==27 || k==23) return 0;
                if (k==D2_LEFT_ARROW) action(PREV);
                else if (k==D2_RIGHT_ARROW) action(NEXT);
                else if (k=='+' || k=='=') action(LARGER);
                else if (k=='-') action(SMALLER);
                else if (k=='0') action(FIT);
                else if (k=='1') action(ACTUAL);
                else if (k==15) action(OPEN);
                else if (k==5) action(EDIT);
            }
            if (e.kind==DESK_CLICK || e.kind==DESK_DOUBLE) {
                if (k) action(k);
                else if (e.y>=32 && e.y<height-21) { drag=1; lastx=e.x; lasty=e.y; remx=remy=0; }
            }
            if (drag && (e.kind==DESK_DRAG || e.kind==DESK_RELEASE)) {
                remx+=(lastx-e.x)*100; remy+=(lasty-e.y)*100;
                cx+=remx/ratio; cy+=remy/ratio;
                remx%=ratio; remy%=ratio;
                lastx=e.x; lasty=e.y;
                if (e.kind==DESK_RELEASE) drag=0;
            }
        } while (desk_poll(&e)>0);
    }
}
