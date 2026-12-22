/* Сетка стола и последнее положение каждого окна в координатах PekOS.
   Временное сжатие экрана не затирает выбранный размер */
#include "ui.h"

static char config[]="C:/home/config/layout.ini";
static char layout[8192];
static int writable,reported;

static int load(char *buf) {
    strcpy(buf,config);
    int rc=d2_request(D2_DOCUMENT,0,0,0,buf,strlen(buf)+1,sizeof(layout)-1);
    if (rc==FS_MISSING) rc=0;
    buf[max(0,rc)]=0;
    return rc;
}

void load_layout(void) {
    config[0]=system_drive?'C':'A';
    writable=load(layout)>=0 && system_drive;
}

/* Ключ отделён табуляцией, поэтому имена с пробелами не требуют кавычек */
static char *lookup(const char *kind,const char *name,int value) {
    int k=strlen(kind),n=strlen(name);
    for (char *p=layout;p && *p;) {
        if (!strncmp(p,kind,k) && !strncasecmp(p+k,name,n) && p[k+n]=='\t')
            return value?p+k+n+1:p;
        p=strchr(p,'\n');
        if (p) p++;
    }
    return NULL;
}

static void remove_line(char *p) {
    char *next=strchr(p,'\n');
    if (next) memmove(p,next+1,strlen(next+1)+1);
    else *p=0;
}

static void update(const char *kind,const char *name,const char *values) {
    char *old=lookup(kind,name,0);
    if (old) remove_line(old);
    if (!values) return;
    char line[128];
    int n=snprintf(line,sizeof(line),"%s%s\t%s\n",kind,name,values);
    if (n<0 || n>=(int)sizeof(line)) return;
    while (strlen(layout)+n>=sizeof(layout)) remove_line(layout);
    strcat(layout,line);
}

void save_layout(void) {
    if (!writable) return;
    char buf[sizeof(layout)];
    int rc=load(buf);
    if (rc>=0 && strcmp(buf,layout)) rc=d2_request(D2_SAVE,0,0,0,layout,strlen(layout),0);
    if (rc<0 && !reported) {
        reported=1;
        message("Не удалось сохранить расположение на столе");
    }
}

int icon_cell(const char *name) {
    const char *s=lookup("icon ",name,1);
    int x,y;
    if (!s || sscanf(s,"%d %d",&x,&y)!=2 || (unsigned)x>=MAX_W/96 || (unsigned)y>=MAX_H/68) return -1;
    return x*10+y;
}

void save_cell(const char *name,int cell) {
    char pos[24];
    snprintf(pos,sizeof(pos),"%d %d",cell/10,cell%10);
    update("icon ",name,cell>=0?pos:NULL);
}

void arrange_icons(void) {
    for (char *p=layout;p && *p;) {
        if (!strncmp(p,"icon ",5)) remove_line(p);
        else { p=strchr(p,'\n'); if (p) p++; }
    }
    shortcuts_changed();
    save_layout();
}

void restore_geometry(Window *v,int minw,int minh,int size) {
    if (!v->key[0]) return;
    const char *s=lookup("window ",v->key,1);
    int x,y,w,h,zoom;
    if (!s || sscanf(s,"%d %d %d %d %d",&x,&y,&w,&h,&zoom)!=5 ||
        (unsigned)x>=MAX_W || (unsigned)y>=MAX_H || w<minw || w>MAX_W || h<minh || h>MAX_H) return;
    if (size) { v->w=w; v->h=h; }
    v->x=x;
    v->y=y;
    v->maximized=zoom==1 && size;
    v->x0=x; v->y0=y; v->w0=v->w; v->h0=v->h;
    if (v->maximized) {
        v->x=v->y=0;
        v->w=W;
        v->h=BAR;
    } else {
        v->w=min(v->w,W); v->h=min(v->h,BAR);
        v->x=min(x,W-v->w); v->y=min(y,BAR-v->h);
    }
}

void save_geometry(Window *v) {
    if (!v->key[0]) return;
    if (!v->maximized) {
        v->x0=v->x; v->y0=v->y;
        v->w0=v->w; v->h0=v->h;
    }
    char values[48];
    snprintf(values,sizeof(values),"%d %d %d %d %d",v->x0,v->y0,v->w0,v->h0,v->maximized);
    update("window ",v->key,values);
    save_layout();
}
