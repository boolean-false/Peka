/* Сведения хранятся рядом с программой и не меняют её код или способ запуска */
#include "ui.h"
#include "../os/bundle.h"
#include <desk_image.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    char dir[LINE],file[LINE],stem[FS_NAMES],title[FS_NAMES],picture[FS_NAMES];
    char original[APP_METADATA];
    int package;
} Description;

static int clean(const char *s) {
    for (;*s;s++) if ((unsigned char)*s<32) return 0;
    return 1;
}

static int image_name(const char *s) {
    return strlen(s)<FS_NAMES && leaf(s)==s && !strchr(s,':') && clean(s) && has_extension(s,"bmp");
}

static int document(const char *path,char *data) {
    strcpy(data,path);
    int rc=d2_request(D2_DOCUMENT,0,0,0,data,strlen(path)+1,APP_METADATA-1);
    data[rc>0?rc:0]=0;
    return rc;
}

/* Договор пакета - явный вход в первой строке package.app.
   Имя самой папки можно менять. Другие D2 и .app в ней остаются независимыми */
static int package_entry(const char *folder,char *exe,char *data) {
    char path[LINE];
    if (join_path(path,folder,"package.app")) return FS_LONG;
    int n=document(path,data);
    if (n<0) return n;
    if (n!=(int)strlen(data) || strncmp(data,"entry=",6)) return FS_INVALID;
    Bundle app;
    char copy[APP_METADATA];
    strcpy(copy,data);
    int rc=bundle_parse(&app,copy);
    return rc?rc:join_path(exe,folder,app.entry);
}

int package_main(const char *path,char *exe) {
    char data[APP_METADATA];
    struct stat s;
    return !package_entry(path,exe,data) && !stat(exe,&s) && !(s.st_mode&0040000);
}

static int describe(Description *d,const char *path) {
    memset(d,0,sizeof(*d));
    const char *name=leaf(path);
    int n=name-path,base=strlen(name)-(d2_lua_path(path)?4:3);
    if (base<1 || base>=FS_NAMES-4 || (!has_extension(path,"d2") && !d2_lua_path(path)) || n<0 || n>=LINE) return FS_LONG;
    memcpy(d->stem,name,base);
    memcpy(d->dir,path,n);
    if (n>3) d->dir[n-1]=0;
    char entry[LINE];
    int rc=package_entry(d->dir,entry,d->original);
    d->package=(!rc && !strcasecmp(name,leaf(entry))) ||
               (rc==FS_MISSING && !strcasecmp(d->stem,leaf(d->dir)));
    if (d->package) {
        if (join_path(d->file,d->dir,"package.app")) return FS_LONG;
        if (!rc) rc=strlen(d->original);
    } else {
        if (snprintf(d->file,LINE,"%.*s%s.app",n,path,d->stem)>=LINE) return FS_LONG;
        if (!strcasecmp(leaf(d->file),"package.app")) return FS_INVALID;
        rc=document(d->file,d->original);
    }
    if (rc==FS_MISSING) {
        if (d->package) {
            char full[LINE];
            struct stat st;
            if (!join_path(full,d->dir,"icon.bmp") && !stat(full,&st)) strcpy(d->picture,"icon.bmp");
        }
        return 0;
    }
    if (rc<0) return rc;
    if ((int)strlen(d->original)!=rc) return FS_INVALID;
    char data[APP_METADATA];
    strcpy(data,d->original);
    if (d->package) {
        Bundle app;
        if ((rc=bundle_parse(&app,data))) return rc;
        strcpy(d->title,app.title);
        strcpy(d->picture,app.icon);
        return 0;
    }
    for (char *s=data;s && *s;) {
        char *end=strchr(s,'\n');
        if (end) *end++=0;
        char *cr=strchr(s,'\r');
        if (cr) *cr=0;
        if (!strncmp(s,"title=",6) && strlen(s+6)<FS_NAMES && clean(s+6)) strcpy(d->title,s+6);
        else if (!strncmp(s,"icon=",5) && (!s[5] || image_name(s+5))) strcpy(d->picture,s+5);
        else if (*s) return FS_INVALID;
        s=end;
    }
    return 0;
}

/* Читаем BMP только при открытии или обновлении папки. Вытесненная запись
   получает новый номер, у старого окна остаётся стандартная пиктограмма */
enum { KEEP=32 };
typedef struct {
    unsigned char pixels[32*32];
    int w,h,id;
    char path[LINE];
} Picture;
static Picture *cache[KEEP];
static int serial;

static int read_picture(Picture *p,const char *path) {
    desk_region r={.maxw=32,.maxh=32};
    int rc=desk_bmp_read(&r,p->pixels,path);
    if (!rc) {
        p->w=r.w; p->h=r.h;
        strcpy(p->path,path);
    }
    return rc;
}

static void show_picture(Picture *p,int x,int y,int size) {
    int w=size,h=size;
    if (p->h>p->w) w=max(1,p->w*size/p->h);
    else h=max(1,p->h*size/p->w);
    bitmap(x+(size-w)/2,y+(size-h)/2,w,h,p->pixels,p->w,p->h);
}

void custom_icon(int x,int y,int id,int small) {
    Picture *p=cache[(id-FIRST_CUSTOM)%KEEP];
    if (!p || p->id!=id) icon(x,y,ICON_PROGRAM,small);
    else show_picture(p,x,y,small?16:32);
}

int program_icon(const char *path,int fallback,char *title) {
    Description d;
    int editor=!strcasecmp(path,"C:/apps/dev/code.d2");
    if (editor) fallback=ICON_CODE;
    if (describe(&d,path)) return fallback;
    if (title && !editor && *d.title) strcpy(title,d.title);
    if (!*d.picture) return fallback;
    char full[LINE];
    Picture pic;
    if (join_path(full,d.dir,d.picture) || read_picture(&pic,full)) return fallback;
    for (int i=0;i<KEEP;i++) if (cache[i] && !strcasecmp(cache[i]->path,full)) {
        pic.id=cache[i]->id;
        *cache[i]=pic;
        return pic.id;
    }
    int k=serial%KEEP;
    if (!cache[k]) cache[k]=malloc(sizeof(Picture));
    if (!cache[k]) return fallback;
    pic.id=FIRST_CUSTOM+serial;
    serial=(serial+1)&0x3fffffff;
    *cache[k]=pic;
    return pic.id;
}

enum { PROPERTIES=1, WITH };
static struct {
    int mode,focus,readonly,id,icon,view;
    unsigned generation;
    char path[LINE];
    Description info;
    Field title,picture;
    Picture preview;
} form;

int file_dialog(void) { return form.mode; }

static int current(void) {
    d2_drive disk;
    int rc=d2_disk_info(d2_drive_index(*form.path),&disk);
    if (rc) return rc;
    int id=d2_request(D2_STAT,0,0,D2_STAT_ID,form.path,strlen(form.path)+1,0);
    if (id<0) return id;
    if (form.mode && (form.generation!=disk.generation || form.id!=id)) return FS_CHANGED;
    form.generation=disk.generation;
    form.id=id;
    form.readonly=!disk.writable;
    return 0;
}

static int begin(const char *path,int kind) {
    memset(&form,0,sizeof(form));
    strcpy(form.path,path);
    int rc=current();
    if (rc<0) { error_box(rc); return 0; }
    form.mode=kind;
    dirty=1;
    return 1;
}

static int preview(void) {
    const char *name=form.picture.value;
    char path[LINE];
    form.view=0;
    if (!*name) return 0;
    if (name[1]==':' && (name[2]=='\\' || name[2]=='/')) strcpy(path,name);
    else {
        if (!image_name(name)) return FS_INVALID;
        if (join_path(path,form.info.dir,name)) return FS_LONG;
    }
    int rc=read_picture(&form.preview,path);
    if (!rc) form.view=1;
    return rc;
}

void program_properties(const char *path,unsigned flags) {
    if (!begin(path,PROPERTIES)) return;
    d2_app meta;
    int described=d2_app_info(path,&meta);
    form.icon=described?app_icon(meta.icon):ICON_PROGRAM;
    Description *d=&form.info;
    int rc=describe(d,path);
    form.readonly|=rc!=0 || !!(flags&(FS_SYSTEM|FS_TOOL|FS_MANAGED));
    input_set(&form.title,*d->title?d->title:described?meta.title:*d->stem?d->stem:leaf(path));
    input_set(&form.picture,d->picture);
    if (form.readonly) form.focus=3;
    preview();
}

/* Внешний рисунок берём с собой. Исходный BMP и существующие значки не перезаписываем */
static int icon_file(char *name,char *created) {
    Description *d=&form.info;
    *name=*created=0;
    if (!form.view) return 0;
    Picture *p=&form.preview;
    const char *base=leaf(p->path);
    char path[LINE],data[APP_METADATA];
    if (!image_name(base)) return FS_INVALID;
    if (!join_path(path,d->dir,base) && same_file(path,p->path)) {
        strcpy(name,base);
        return 0;
    }
    for (int i=1;i<=FS_SLOTS;i++) {
        const char *stem=d->package?"icon":d->stem;
        int n=i==1?snprintf(name,FS_NAMES,"%s.bmp",stem):snprintf(name,FS_NAMES,"%s-%d.bmp",stem,i);
        if (n>=FS_NAMES || join_path(path,d->dir,name)) return FS_LONG;
        int rc=document(path,data);
        if (rc==FS_LONG || rc>=0) continue;
        if (rc!=FS_MISSING) return rc;
        desk_image *img=malloc(sizeof(desk_image));
        if (!img) return -12;
        img->w=p->w; img->h=p->h;
        memcpy(img->data,p->pixels,p->w*p->h);
        unsigned char out[1078+32*32];
        n=desk_bmp_pack(img,out);
        free(img);
        rc=n<0?n:d2_request(D2_SAVE,0,0,0,out,n,0);
        if (!rc) strcpy(created,path);
        return rc;
    }
    return FS_EXISTS;
}

static int store_description(void) {
    Description *d=&form.info;
    const char *title=form.title.value;
    if (!*title || !clean(title)) return FS_INVALID;
    if (strlen(title)>=FS_NAMES) return FS_LONG;
    int rc=preview();
    if (rc) return rc;
    char data[APP_METADATA],name[FS_NAMES],created[LINE];
    if ((rc=icon_file(name,created))) return rc;
    rc=document(d->file,data);
    if ((rc>=0 || rc==FS_MISSING) && !strcmp(data,d->original)) {
        int n=0;
        if (d->package) {
            n=snprintf(data,sizeof(data),"entry=%s\n",leaf(form.path));
            for (const char *p=d->original;*p;) {
                const char *end=strchr(p,'\n');
                int len=end?end-p:(int)strlen(p);
                if (len && strncmp(p,"entry=",6) && strncmp(p,"title=",6) && strncmp(p,"icon=",5)) {
                    if (n+len+1>=APP_METADATA) { rc=FS_LONG; break; }
                    memcpy(data+n,p,len);
                    n+=len;
                    data[n++]='\n';
                }
                p+=len+!!end;
            }
        }
        n+=snprintf(data+n,sizeof(data)-n,"title=%s\nicon=%s\n",title,name);
        if (rc==FS_LONG || n>=APP_METADATA) rc=FS_LONG;
        else rc=d2_request(D2_SAVE,0,0,0,data,n,0);
        if (!rc) {
            strcpy(d->original,data);
            strcpy(d->picture,name);
            strcpy(d->title,title);
            input_set(&form.picture,name);
            folder_changed();
        }
    } else rc=FS_BUSY;
    if (rc && *created) unlink(created);
    return rc;
}

static void apply(int link) {
    int locked=form.readonly;
    int rc=current();
    form.readonly|=locked;
    if (!rc && !form.readonly) rc=store_description();
    if (!rc && link) rc=create_shortcut(form.path,NULL,-1,-1);
    if (!rc || rc==FS_CHANGED) form.mode=0;
    if (rc) error_box(rc);
}

static void picked(const char *path) {
    if (!*path) return;
    input_set(&form.picture,path);
    int rc=preview();
    if (rc) message("Выберите изображение BMP");
}

static void browse(void) {
    char path[LINE];
    const char *name=form.picture.value;
    if (name[0] && name[1]==':') strcpy(path,name);
    else if (join_path(path,form.info.dir,*name?name:"icon.bmp")) { error_box(FS_LONG); return; }
    choose_file("Значок",path,picked);
}

static struct { char name[FS_NAMES]; int icon; } options[4];
static char applications[4][LINE];
static int count,remember,allowed;

void open_with(const char *path) {
    if (!begin(path,WITH)) return;
    count=handlers(path,applications,3);
    for (int i=0;i<count;i++) {
        strcpy(options[i].name,leaf(applications[i]));
        options[i].icon=package_icon(applications[i],options[i].name);
    }
    strcpy(options[count].name,"Другая программа...");
    applications[count][0]=0;
    options[count++].icon=ICON_FOLDER;
    const char *dot=strrchr(leaf(path),'.');
    allowed=system_drive && dot && dot[1];
    remember=0;
}

static void run_with(const char *name) {
    int rc=current();
    form.mode=0;
    char exe[LINE];
    struct stat s;
    if (rc) { error_box(rc); return; }
    if (!stat(name,&s) && (s.st_mode&0040000) && package_main(name,exe)) name=exe;
    if (!has_extension(name,"d2") && !d2_lua_path(name)) { message("Выберите программу"); return; }
    rc=execute(name,form.path,0,0);
    if (!rc && remember && allowed) {
        rc=remember_handler(form.path,name);
        if (rc) error_box(rc);
    }
}

static void launch(void) {
    const char *program=applications[form.focus];
    if (!*program) {
        form.mode=0;
        choose_program("Открыть с помощью","C:/apps/",run_with);
    } else run_with(program);
}

static int height(void) { return form.mode==WITH?146+24*count:230; }
static int px(void) { return (W-(form.mode==WITH?318:338))/2; }
static int py(void) { return (H-height())/2-6; }

static void field(Field *f,int x,int y,int w,int id) {
    box(x,y,w,23,form.readonly?FACE:CANVAS,EDGE);
    if (!form.readonly && form.focus==id) input_draw(f,x+6,y+3,w-12,INK,CANVAS);
    else label(x+6,y+3,id?leaf(f->value):f->value,INK,w-12,0);
}

void file_dialog_draw(void) {
    int x=px(),y=py();
    if (form.mode==WITH) {
        panel(x,y,318,height(),CANVAS);
        heading(x,y,318,"Открыть с помощью");
        label(x+19,y+40,leaf(form.path),INK,280,0);
        for (int i=0;i<count;i++) {
            int t=y+67+24*i;
            if (i==form.focus) tile(x+17,t,280,23,TINT,3);
            icon(x+25,t+3,options[i].icon,1);
            label(x+49,t+3,options[i].name,INK,236,0);
        }
        int row=y+height()-68;
        if (allowed) {
            box(x+20,row+2,14,14,CANVAS,EDGE);
            if (remember) { line(x+23,row+9,x+26,row+12,SEA); line(x+26,row+12,x+31,row+5,SEA); }
            char text[96];
            snprintf(text,sizeof(text),"Всегда для %s",strrchr(leaf(form.path),'.'));
            label(x+42,row,text,INK,250,0);
        }
        button(x+107,row+32,82,"Отмена",0);
        button(x+197,row+32,101,"Открыть",1);
        return;
    }
    panel(x,y,338,230,CANVAS);
    heading(x,y,338,"Свойства программы");
    if (form.view) show_picture(&form.preview,x+23,y+49,32);
    else icon(x+23,y+49,form.icon,0);
    field(&form.title,x+73,y+53,244,0);
    label(x+23,y+98,"Файл",SLATE,79,0);
    const char *s=form.path;
    while (*s && text_width(s)>207) utf8_get(&s);
    label(x+106,y+98,s,INK,210,0);
    label(x+23,y+125,"Значок",SLATE,79,0);
    field(&form.picture,x+106,y+122,171,1);
    if (!form.readonly) button(x+282,y+123,35,"...",form.focus==2);
    button(x+21,y+190,95,"Ярлык",form.focus==3);
    button(x+149,y+190,78,form.readonly?"Закрыть":"Отмена",form.focus==4);
    if (!form.readonly) button(x+233,y+190,85,"Применить",form.focus<2 || form.focus==5);
}

void file_dialog_input(int k,int x,int y,int twice) {
    dirty=1;
    x-=px(); y-=py();
    if (k==27 || (!k && inside(x,y,form.mode==WITH?296:316,4,18,17))) {
        form.mode=0; return;
    }
    if (form.mode==WITH) {
        if (!k && inside(x,y,17,67,280,count*24)) {
            form.focus=(y-67)/24;
            if (twice) launch();
        } else if (allowed && (k==' ' || (!k && inside(x,y,15,height()-72,280,24)))) remember=!remember;
        else if (!k && inside(x,y,107,height()-36,82,21)) form.mode=0;
        else if (k==13 || (!k && inside(x,y,197,height()-36,101,21))) launch();
        else if (k==9 || k==D2_DOWN_ARROW) form.focus=(form.focus+1)%count;
        else if (k==D2_UP_ARROW) form.focus=(form.focus+count-1)%count;
        return;
    }
    if (!k) {
        if (inside(x,y,21,190,95,21)) apply(1);
        else if (inside(x,y,149,190,78,21)) form.mode=0;
        else if (form.readonly) return;
        else if (inside(x,y,233,190,85,21)) apply(0);
        else if (inside(x,y,282,123,35,21)) browse();
        else if (inside(x,y,73,53,244,23)) form.focus=0;
        else if (inside(x,y,106,122,171,23)) form.focus=1;
    } else if (k==9) {
        if (form.focus==1) preview();
        form.focus=form.readonly?(form.focus==3?4:3):(form.focus+1)%6;
    } else if (k==13 || (k==' ' && form.focus>=2)) {
        if (form.focus==2) browse();
        else if (form.focus==4) form.mode=0;
        else apply(form.focus==3);
    } else if (!form.readonly && form.focus<2)
        input_key(form.focus?&form.picture:&form.title,k);
}
