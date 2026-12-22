#include "ui.h"
#include "../os/package.h"
#include "../os/commands.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    d2_dirent file;
    int icon,marked,app;
    char *caption;
    char *parent;
} Item;

enum { VISITS=12 };

typedef struct {
    Item *items;
    int count,allocated,chosen,first,list,disks,error,stale;
    int sort,descending,anchor,marked;
    unsigned capacity,generation,free_entries,revision,checked,ports[2];
    char path[LINE],pattern[LINE],original[LINE];
    char history[VISITS][LINE];
    int current,last;
    int bin,preview;
} Folder;

/* При открытом диалоге ввод направлен только ему */
static Folder *pending;
static Window *menu_owner;
static char operation[LINE];
static Folder desktop_folder;
static Window desk_window;
static void view_menu(Window *v);
static void drag_files(Window *v,int x,int y);

enum { CREATE_TEXT=0x120000,OPEN_WITH,TOGGLE_LIST,SORT_NAME,SORT_SIZE,SORT_TYPE,ARRANGE,DISPLAY,CONTENTS,EMPTY_BIN,INSTALL,RUN_LUA,COPY_PATH };
static int selected(const Folder *f,int i) {
    return i>=0 && i<f->count && (f->marked?f->items[i].marked:i==f->chosen);
}

static void single(Folder *f,int i) {
    if (f->marked) for (int j=0;j<f->count;j++) f->items[j].marked=0;
    f->marked=0;
    f->anchor=f->chosen=i;
}

static void select_item(Folder *f,int i,unsigned mods) {
    if (i<0 || f->disks || !(mods&(D2_MOUSE_SHIFT|D2_MOUSE_CTRL))) { single(f,i); return; }
    if (!f->marked && f->chosen>=0) {
        f->items[f->chosen].marked=1;
        f->marked=1;
    }
    if (mods&D2_MOUSE_SHIFT) {
        int base=f->anchor<0 || f->anchor>=f->count?max(0,f->chosen):f->anchor;
        if (!(mods&D2_MOUSE_CTRL)) single(f,base);
        for (int j=min(base,i);j<=max(base,i);j++)
            if (!f->items[j].marked) { f->items[j].marked=1; f->marked++; }
        f->chosen=i;
    } else {
        Item *e=f->items+i;
        e->marked=!e->marked;
        f->marked+=e->marked?1:-1;
        f->anchor=i;
        f->chosen=e->marked?i:-1;
        if (f->chosen<0 && f->marked) for (int j=0;j<f->count;j++)
            if (f->items[j].marked) { f->chosen=j; break; }
    }
}

static int entry_path(Folder *f,int id,char *dest) {
    if (id<0 || id>=f->count || f->error || f->disks) return 0;
    Item *entry=f->items+id;
    if (join_path(dest,entry->parent?entry->parent:f->path,entry->file.name)) { error_box(FS_LONG); return 0; }
    return 1;
}

static int selected_path(Folder *f,char *dest) { return entry_path(f,f->chosen,dest); }

static void reset(Folder *f) {
    for (int i=0;i<f->count;i++) {
        free(f->items[i].parent);
        free(f->items[i].caption);
    }
    f->marked=f->count=0;
    f->anchor=-1;
}

static int before(const Folder *f,const d2_dirent *a,const d2_dirent *b) {
    if (a->type!=b->type) return a->type>b->type;
    int order=0;
    if (f->sort==1 && a->size!=b->size) return f->descending?a->size>b->size:a->size<b->size;
    if (f->sort==2) {
        const char *x=strrchr(a->name,'.'),*y=strrchr(b->name,'.');
        order=strcasecmp(x?x+1:"",y?y+1:"");
    }
    if (!order) order=strcasecmp(a->name,b->name);
    return f->descending?order>0:order<0;
}

static int append(Folder *f,d2_dirent *e,const char *parent,const char *full) {
    if (f->count==f->allocated) {
        int n=f->allocated?f->allocated*2:8;
        Item *items=realloc(f->items,n*sizeof(Item));
        if (!items) return -12;
        f->items=items;
        f->allocated=n;
    }
    Item item={.file=*e,.icon=ICON_DRIVE};
    if (!full && d2_drive_index(*e->name)>=SHARED_S) {
        item.icon=ICON_USB;
        item.caption=malloc(24);
        if (!item.caption) return -12;
        if (e->size) snprintf(item.caption,24,"%c:/ USB-%04u",e->name[0],e->size);
        else snprintf(item.caption,24,"%c:/ Shared",e->name[0]);
    }
    if (full) {
        char exe[LINE],name[FS_NAMES];
        item.app=e->type==FS_DIR && package_main(full,exe);
        if (item.app) {
            strcpy(name,e->name);
            item.icon=package_icon(exe,name);
            item.caption=malloc(strlen(name)+1);
            if (!item.caption) return -12;
            strcpy(item.caption,name);
        } else item.icon=e->type==FS_DIR?folder_icon(e->name):path_icon(full,e->type);
    }
    if (parent) {
        item.parent=malloc(strlen(parent)+1);
        if (!item.parent) { free(item.caption); return -12; }
        strcpy(item.parent,parent);
    }
    int i=f->count++;
    if (full) {
        while (i && before(f,e,&f->items[i-1].file)) i--;
        if (i<f->count-1) memmove(f->items+i+1,f->items+i,(f->count-i-1)*sizeof(item));
    }
    f->items[i]=item;
    return 0;
}

static int list_dir(Folder *f,char *dir,int depth) {
    if (depth>48) return FS_LONG;
    int len=strlen(dir),cursor=0;
    d2_dirent e;
    while ((cursor=d2_next(dir,cursor,&e))>0) {
        if (!strcasecmp(dir,trash) && !strcasecmp(e.name,".info")) continue;
        if (len+strlen(e.name)+2>LINE) return FS_LONG;
        int n=len;
        if (dir[n-1]!='/') dir[n++]='/';
        strcpy(dir+n,e.name);
        int rc=0;
        if (!f->pattern[0] || shell_mask(f->pattern,e.name)) {
            char parent[LINE];
            if (depth) { memcpy(parent,dir,len); parent[len]=0; }
            rc=append(f,&e,depth?parent:NULL,dir);
        }
        if (!rc && f->pattern[0] && e.type==FS_DIR) rc=list_dir(f,dir,depth+1);
        dir[len]=0;
        if (rc) return rc;
        if (f->pattern[0] && d2_take_char(3)) return -4;
    }
    return cursor;
}

static void read_dir(Folder *f) {
    reset(f);
    f->stale=f->error=f->capacity=0;
    f->checked=now;
    f->bin=!f->disks && !strcasecmp(f->path,trash);
    f->preview=-1;
    f->original[0]=0;
    for (int i=0;i<WINDOWS;i++) if (windows[i].state==f && windows[i].used) {
        strcpy(windows[i].title,f->bin?"Корзина":"Файлы");
        windows[i].icon=f->bin?ICON_TRASH:ICON_FOLDER;
    }
    dirty=1;
    if (f->disks) {
        static const int order[]={C,A,SHARED_S,SHARED_T};
        for (int i=0;i<VOLUMES;i++) {
            int drive=order[i];
            d2_drive disk={0};
            int err=d2_disk_info(drive,&disk);
            if (drive>=SHARED_S) {
                unsigned gen=err?d2_media_generation(drive):disk.generation;
                f->ports[drive-SHARED_S]=gen;
                if (!gen) continue;
            } else if (err && drive==C) continue;
            d2_dirent e={.type=FS_DIR,.size=disk.shared};
            snprintf(e.name,sizeof(e.name),"%c:/",d2_drive_letter(drive));
            if ((f->error=append(f,&e,NULL,NULL))) break;
        }
    } else {
        d2_drive d;
        f->error=d2_disk_info(d2_drive_index(*f->path),&d);
        if (!f->error) {
            f->generation=d.generation;
            f->revision=d.revision;
            f->capacity=d.free_bytes/1024;
            f->free_entries=d.free_entries;
            char dir[LINE];
            strcpy(dir,f->path);
            f->error=list_dir(f,dir,0);
        }
    }
    if (f->error) reset(f);
    if (f->chosen>=f->count) f->chosen=-1;
    if (f->first>=f->count) f->first=0;
}

static void check_media(Folder *f) {
    if (now-f->checked<800 || modal() || copy_running()) return;
    f->checked=now;
    if (f->disks) {
        if (d2_media_generation(SHARED_S)==f->ports[0] &&
            d2_media_generation(SHARED_T)==f->ports[1]) return;
    } else {
        int drive=d2_drive_index(*f->path);
        if (drive<SHARED_S) return;
        d2_drive d;
        int err=d2_disk_info(drive,&d);
        if (err==-19 || (!err && d.generation!=f->generation)) {
            f->disks=1;
            f->pattern[0]=0;
            f->first=0;
        } else if (err || f->revision==d.revision) return;
    }
    f->chosen=-1;
    read_dir(f);
}

void folder_changed(void) {
    for (int i=0;i<WINDOWS;i++) {
        Window *v=windows+i;
        if (v->used && v->type==FILES && v->state) ((Folder *)v->state)->stale=1;
    }
    shortcuts_changed();
    programs_changed();
    dirty=1;
}

static void visit(Folder *f,const char *name,int pos) {
    char old[LINE],dest[LINE],cwd[LINE];
    if (!*name) return;
    if (name[1]==':' || f->disks) strcpy(dest,name);
    else if (name[0]=='\\' || name[0]=='/') {
        if (strlen(name)+2>=LINE) { error_box(FS_LONG); return; }
        dest[0]=f->path[0]; dest[1]=':';
        strcpy(dest+2,name);
    } else if (join_path(dest,f->path,name)) { error_box(FS_LONG); return; }
    if (d2_getcwd(cwd,LINE)) strcpy(cwd,system_drive?"C:/":"A:/");
    int rc=change_dir(dest);
    if (rc) {
        if (rc==FS_NOT_DIR) open_path(dest);
        else error_box(rc);
        return;
    }
    strcpy(old,f->path);
    rc=d2_getcwd(f->path,LINE);
    if (change_dir(cwd)) change_dir(system_drive?"C:/":"A:/");
    if (rc) { strcpy(f->path,old); error_box(rc); return; }
    if (pos>=0) f->current=pos;
    else if (strcmp(f->path,old)) {
        if (f->current==VISITS-1) {
            memmove(f->history,f->history+1,(VISITS-1)*LINE);
            f->current--;
        }
        f->last=++f->current;
        strcpy(f->history[f->current],f->path);
    }
    f->disks=f->first=f->pattern[0]=0;
    f->chosen=-1;
    read_dir(f);
}

static void navigate(Folder *f,const char *name) { visit(f,name,-1); }

static void go(const char *name) { navigate(pending,name); }

static void search(const char *name) {
    Folder *f=pending;
    if (!*name || strchr(name,'*') || strchr(name,'?')) strcpy(f->pattern,name);
    else if (snprintf(f->pattern,LINE,"*%s*",name)>=LINE) { f->pattern[0]=0; error_box(FS_LONG); return; }
    f->first=0;
    f->chosen=-1;
    read_dir(f);
}

void open_folder(const char *path) {
    if (!strcasecmp(path,trash)) {
        char dir[LINE];
        strcpy(dir,trash);
        int rc=ensure_dir(dir,1);
        if (rc) { error_box(rc); return; }
    }
    Window *v=new_window(FILES);
    if (v && strcmp(((Folder *)v->state)->path,path)) {
        Folder *f=v->state;
        navigate(f,path);
        f->last=f->current=0;
        strcpy(f->history[0],f->path);
    }
}

static void up(Folder *f) {
    if (f->pattern[0]) navigate(f,f->path);
    else if (f->disks) navigate(f,f->path);
    else if (strlen(f->path)<=3 || f->error) {
        f->disks=1;
        f->first=0;
        f->chosen=-1;
        read_dir(f);
    } else navigate(f,"..");
}

static void enter(Folder *f) {
    if (f->chosen<0 || f->chosen>=f->count) return;
    if (f->disks) navigate(f,f->items[f->chosen].file.name);
    else {
        char full[LINE];
        if (!selected_path(f,full)) return;
        if (f->items[f->chosen].file.type==FS_DIR && !f->items[f->chosen].app) navigate(f,full);
        else open_path(full);
    }
}

enum { TOP=66, GRID_W=89, GRID_H=70, ROW_H=31, FOOT=24 };
static int as_list(const Window *v) {
    if (((Folder *)v->state)->bin) return 1;
    int mode=((Folder *)v->state)->list;
    return mode?mode>0:v->w<336 || v->w==W/2-10;
}
static int cols(const Window *v) { return as_list(v)?1:max(1,(v->w-10)/GRID_W); }
static int rows(const Window *v) { return max(1,(v->h-TOP-FOOT)/(as_list(v)?ROW_H:GRID_H)); }

static void scroll_to(Window *v,int row) {
    Folder *f=v->state;
    int n=cols(v),last=(f->count+n-1)/n-rows(v);
    f->first=n*clamp(row,0,max(0,last));
}

static void reveal(Window *v) {
    Folder *f=v->state;
    int n=cols(v);
    if (f->chosen<f->first) scroll_to(v,f->chosen/n);
    else if (f->chosen>=f->first+n*rows(v)) scroll_to(v,f->chosen/n-rows(v)+1);
}

const char *plural(int n) {
    if (n%100>=11 && n%100<=14) return "объектов";
    return n%10==1?"объект":n%10>=2 && n%10<=4?"объекта":"объектов";
}

static void draw_files(Window *v) {
    Folder *f=v->state;
    if (f->stale) read_dir(f);
    int x=v->x,y=v->y,w=v->w,h=v->h,n=cols(v),lines=rows(v);
    int t=y+41,up_x=x+(f->bin?40:64);
    int back=f->current || f->disks || *f->pattern?INK:SHADE;
    line(x+11,t,x+21,t,back);
    line(x+11,t,x+15,t-4,back);
    line(x+11,t,x+15,t+4,back);
    if (!f->bin) {
        int next=f->current<f->last && !f->disks && !*f->pattern?INK:SHADE;
        line(x+35,t,x+45,t,next);
        line(x+45,t,x+41,t-4,next);
        line(x+45,t,x+41,t+4,next);
    }
    line(up_x,t-5,up_x,t+5,INK);
    line(up_x,t-5,up_x-4,t-1,INK);
    line(up_x,t-5,up_x+4,t-1,INK);
    if (f->bin) {
        int narrow=w<335;
        int rw=narrow?102:116,cw=narrow?96:144;
        if (f->chosen>=0) button(x+57,y+30,rw,"Восстановить",0);
        else middle(x+57+rw/2,y+33,"Восстановить",SHADE,rw);
        if (f->count) button(x+w-10-cw,y+30,cw,narrow?"Очистить":"Очистить корзину",0);
    } else {
        tile(x+80,y+30,w-126,22,CANVAS,2);
        icon(x+87,y+33,f->disks?ICON_PC:d2_drive_index(*f->path)>=SHARED_S?ICON_USB:ICON_DRIVE,1);
        const char *where=f->disks?"Компьютер":f->path;
        while (*where && text_width(where)>w-166) utf8_get(&where);
        label(x+111,y+33,where,INK,w-166,0);
        if (as_list(v)) tile(x+w-43,y+30,39,22,TINT,2);
        label(x+w-36,y+33,"Вид",INK,32,0);
    }
    rect(x+1,y+56,w-2,1,EDGE);
    rect(x+1,y+57,w-2,h-57-FOOT,CANVAS);
    if (f->error || !f->count)
        middle(x+w/2,y+h/2+8,f->error?problem(f->error):f->bin?"Корзина пуста":f->pattern[0]?"Ничего не найдено":"Папка пуста",SLATE,w-22);
    char info[LINE];
    for (int i=0;i<n*lines && f->first+i<f->count;i++) {
        int j=f->first+i,sel=selected(f,j);
        Item *e=f->items+j;
        if (as_list(v)) {
            t=y+TOP+i*ROW_H;
            if (sel) tile(x+8,t,w-16,29,TINT,2);
            icon(x+17,t+6,e->icon,1);
            short_name(info,e->caption?e->caption:e->file.name,w-144);
            label(x+43,t+6,info,INK,w-144,0);
            unsigned size=e->file.size;
            snprintf(info,sizeof(info),"%u %s",size<1024?size:size<1048576?size/1024:size/1048576,
                     size<1024?"Б":size<1048576?"КиБ":"МиБ");
            const char *value=f->disks?(e->icon==ICON_USB?"Shared USB":"Диск"):e->app?"Программа":e->file.type==FS_DIR?"Папка":info;
            label(x+w-19-text_width(value),t+6,value,SLATE,83,0);
        } else {
            int cx=x+52+i%n*GRID_W,cy=y+TOP+6+i/n*GRID_H;
            if (sel) tile(cx-44,cy-6,88,65,TINT,3);
            icon(cx-16,cy,e->icon,0);
            short_name(info,e->caption?e->caption:e->file.name,84);
            middle(cx,cy+38,info,INK,86);
        }
    }
    if (f->count>n*lines) {
        int total=(f->count+n-1)/n,track=h-86,len=max(8,track*lines/total);
        int start=y+59+(track-len)*(f->first/n)/(total-lines);
        rect(x+w-6,y+59,4,track,FACE);
        tile(x+w-6,start,4,len,SHADE,1);
    }
    if (f->marked>1) {
        snprintf(info,sizeof(info),"Выбрано %d из %d",f->marked,f->count);
        label(x+11,y+h-20,info,SLATE,w-170,0);
        if (!f->error && w>=380) {
            snprintf(info,sizeof(info),"Свободно %u МиБ",f->capacity/1024);
            label(x+w-12-text_width(info),y+h-20,info,SLATE,160,0);
        }
    } else if (f->disks && f->chosen>=0 && f->items[f->chosen].icon==ICON_USB && f->items[f->chosen].file.size) {
        snprintf(info,sizeof(info),"data/peka/shared/USB-%04u",f->items[f->chosen].file.size);
        label(x+11,y+h-20,info,SLATE,w-24,0);
    } else if (f->bin && f->chosen>=0) {
        if (f->preview!=f->chosen) {
            char full[LINE];
            f->preview=f->chosen;
            if (!selected_path(f,full) || origin(full,f->original)) f->original[0]=0;
        }
        const char *where=f->original;
        while (*where && text_width(where)>w-34) utf8_get(&where);
        label(x+11,y+h-20,where,SLATE,w-24,0);
    } else if (f->pattern[0]) {
        if (f->chosen>=0 && f->chosen<f->count && f->items[f->chosen].parent)
            label(x+11,y+h-20,f->items[f->chosen].parent,SLATE,w-26,0);
        else {
            snprintf(info,sizeof(info),"Найдено  %d    %s",f->count,f->pattern);
            label(x+11,y+h-20,info,SLATE,w-26,0);
        }
    } else {
        snprintf(info,sizeof(info),"%d %s",f->count,plural(f->count));
        label(x+11,y+h-20,info,SLATE,112,0);
        if (!f->disks && !f->error) {
            if (f->free_entries<16) snprintf(info,sizeof(info),"Мест для файлов  %u",f->free_entries);
            else snprintf(info,sizeof(info),"Свободно %u %s",f->capacity>=1024?f->capacity/1024:f->capacity,
                          f->capacity>=1024?"МиБ":"КиБ");
            label(x+w-12-text_width(info),y+h-20,info,SLATE,155,0);
        }
    }
}

static int same_volume(Folder *f) {
    d2_drive d;
    if (d2_disk_info(d2_drive_index(*f->path),&d) || f->generation!=d.generation) {
        f->chosen=-1;
        read_dir(f);
        error_box(FS_CHANGED);
        return 0;
    }
    return 1;
}

static void result(Folder *f,int err) {
    if (err<0) error_box(err);
    f->chosen=-1;
    folder_changed();
    read_dir(f);
}

static int file_name(const char *folder,char *full,const char *name) {
    if (!same_volume(pending)) return 0;
    if (!*name || strchr(name,'\\') || strchr(name,'/') || strchr(name,':') ||
        !strcmp(name,".") || !strcmp(name,"..")) {
        error_box(FS_INVALID);
        return 0;
    }
    if (join_path(full,folder,name)) { error_box(FS_LONG); return 0; }
    return 1;
}

static void new_folder(const char *name) {
    char full[LINE];
    if (file_name(pending->path,full,name)) result(pending,d2_request(D2_MKDIR,0,0,0,full,strlen(full)+1,0));
}

static void new_text(const char *name) {
    char path[LINE],title[LINE];
    if (!*name) return;
    if (!strchr(name,'.')) {
        if (snprintf(title,LINE,"%s.txt",name)>=LINE) { error_box(FS_LONG); return; }
        name=title;
    }
    if (!file_name(pending->path,path,name)) return;
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL,0666);
    int rc=fd<0?-errno:close(fd)?-errno:0;
    result(pending,rc);
    if (!rc) open_editor(path);
}

static void rename_file(const char *name) {
    // У результата поиска родитель может отличаться от каталога окна
    char dir[LINE],dest[LINE];
    int n=leaf(operation)-operation;
    memcpy(dir,operation,n);
    dir[n]=0;
    if (file_name(dir,dest,name)) result(pending,move_file(operation,dest,0));
}

static void send_shortcut(Folder *f) {
    if (!same_volume(f)) return;
    int rc=create_shortcut(operation,NULL,-1,-1);
    if (rc) error_box(rc);
}

static void properties(Folder *f) {
    if (f->chosen<0 || f->chosen>=f->count) return;
    Item *item=f->items+f->chosen;
    char text[512],details[LINE];
    const char *name=item->file.name;
    if (f->disks) {
        d2_drive d;
        int rc=d2_disk_info(d2_drive_index(*name),&d);
        if (rc) { error_box(rc); return; }
        if (d.shared) {
            snprintf(text,sizeof(text),"%s    Shared USB-%04u\nВ папке мира\n data/peka/shared/USB-%04u\nСвободно    %u КиБ",name,d.shared,d.shared,d.free_bytes/1024);
        } else snprintf(text,sizeof(text),"%s    D2FS\nОбъём    %u КиБ\nСвободно    %u КиБ\nСвободных записей    %u\n%s",name,
                 d.sectors/2,d.free_bytes/1024,d.free_entries,d.writable?"Для чтения и записи":"Только для чтения");
    } else {
        if (!selected_path(f,operation) || !same_volume(f)) return;
        if (item->app && package_main(operation,details)) {
            program_properties(details,item->file.flags);
            return;
        }
        if (item->file.type==FS_DIR) {
            d2_dirent e;
            int n=0,cursor=0;
            while ((cursor=d2_next(operation,cursor,&e))>0) n++;
            snprintf(details,sizeof(details),"Папка    Объекты  %d",n);
        } else if (has_extension(name,"D2")) {
            program_properties(operation,item->file.flags);
            return;
        } else snprintf(details,sizeof(details),"Файл    %u Б",item->file.size);
        snprintf(text,sizeof(text),"%s\n%s\n%s\n%s",name,details,item->parent?item->parent:f->path,
                 item->file.flags&FS_SYSTEM?"Защищённый системный файл":item->file.flags?"Компонент PekOS":"");
    }
    message(text);
}

static int gather(Folder *f,int drag,int cut) {
    if (!same_volume(f)) return 0;
    group_begin(drag,cut,f->generation);
    for (int i=0;i<f->count;i++) if (selected(f,i)) {
        char path[LINE];
        if (!entry_path(f,i,path)) { group_begin(drag,0,0); return 0; }
        int rc=group_add(drag,path,f->items[i].file.type==FS_DIR);
        if (rc) { error_box(rc); return 0; }
    }
    return 1;
}

static void paste(Folder *f) {
    if (under(f->path,trash) || !can_paste() || f->pattern[0] || !same_volume(f)) return;
    single(f,-1);
    group_paste(0,f->path,f->generation);
}

static void apply_selected(Folder *f,int restore) {
    if (!same_volume(f)) return;
    int err=0;
    for (int i=f->count-1;i>=0 && !err;i--) if (selected(f,i)) {
        char path[LINE];
        if (!entry_path(f,i,path)) return;
        if (under(trash,path) || !strcasecmp(path,"C:/home/desktop/trash.lnk")) err=FS_INVALID;
        else if (restore) err=trash_restore(path);
        else if (path[0]!='C' || in_trash(path)) {
            d2_tree tree;
            err=d2_tree_info(path,&tree);
            if (!err) err=d2_tree_remove(path,&tree,0);
            if (!err) forget_origin(path);
        } else err=trash_put(path);
    }
    result(f,err);
}

static void remove_selected(const char *unused) {
    (void)unused;
    apply_selected(pending,0);
}

static void install_app(Folder *source) {
    char path[LINE];
    if (selected_path(source,path) && has_extension(path,"pek")) {
        if (source->marked>1) message("Выберите один пакет");
        else install_package(path);
        return;
    }
    d2_drive d;
    int rc=d2_disk_info(C,&d);
    if (rc) { error_box(rc); return; }
    if (gather(source,1,0)) group_paste(1,"C:/apps",d.generation);
}

static int item_at(Window *v,int x,int y) {
    Folder *f=v->state;
    int n=cols(v);
    if (x<8 || y<TOP || x>=v->w-8 || y>=v->h-FOOT) return -1;
    if (!as_list(v) && (x-8)/GRID_W>=n) return -1;
    int i=as_list(v)?(y-TOP)/ROW_H:(y-TOP)/GRID_H*n+(x-8)/GRID_W;
    return i<n*rows(v) && f->first+i<f->count?f->first+i:-1;
}

static void action(Window *v,int key) {
    Folder *f=v->state;
    int n=cols(v),lines=rows(v);
    pending=f;
    if (f->bin && (key==D2_F2 || key==D2_F7 || key==CREATE_TEXT || key==6 || key==4)) return;
    if (key==ARRANGE) arrange_icons();
    else if (key==DISPLAY) open_window(SETTINGS);
    else if (key==EMPTY_BIN) empty_trash();
    else if (key==CONTENTS && selected_path(f,operation)) open_folder(operation);
    else if (key==INSTALL) install_app(f);
    else if (key==13 && v==&desk_window) {
        if (selected_path(f,operation)) open_path(operation);
    } else if (key==27) {
        if (f->pattern[0]) navigate(f,f->path);
        else single(f,-1);
    } else if (key==TOGGLE_LIST) {
        f->list=as_list(v)?-1:1;
        scroll_to(v,0);
        if (f->chosen>=0) reveal(v);
    } else if (key>=SORT_NAME && key<=SORT_TYPE) {
        f->descending=f->sort==key-SORT_NAME && !f->descending;
        f->sort=key-SORT_NAME;
        single(f,-1); f->first=0;
        read_dir(f);
    } else if (key==CREATE_TEXT) query("Текстовый документ","Текст.txt",new_text);
    else if (key==8) up(f);
    else if (key==12) query("Перейти к",f->path,go);
    else if (key==14) open_folder(f->path);
    else if (key==D2_F5) { f->chosen=-1; read_dir(f); shortcuts_changed(); }
    else if (key==13 && f->bin && f->chosen>=0) apply_selected(f,1);
    else if (key==13) enter(f);
    else if (key==16) properties(f);
    else if (key==6 && !f->disks && !f->error) query("Найти в этой папке и вложенных",f->pattern,search);
    else if (key==22 && !f->disks && !f->error) paste(f);
    else if (key==D2_F7 && !f->disks && !f->error && !f->pattern[0]) query("Новая папка","",new_folder);
    else if (f->count) {
        if (key==1 && !f->disks) {
            single(f,0);
            select_item(f,f->count-1,D2_MOUSE_SHIFT);
            return;
        }
        if (key==D2_HOME) f->chosen=0;
        else if (key==D2_END) f->chosen=f->count-1;
        else if (key==D2_PAGE_UP) f->chosen-=n*lines;
        else if (key==D2_PAGE_DOWN) f->chosen+=n*lines;
        else if (key==D2_LEFT_ARROW) f->chosen--;
        else if (key==D2_RIGHT_ARROW) f->chosen++;
        else if (key==D2_UP_ARROW) f->chosen-=n;
        else if (key==D2_DOWN_ARROW) f->chosen=f->chosen<0?0:f->chosen+n;
        else {
            if (!selected_path(f,operation) || !same_volume(f)) return;
            if (key==3 || key==24) {
                gather(f,0,key==24);
            } else if (key==OPEN_WITH) open_with(operation);
            else if (key==RUN_LUA && d2_lua_path(operation)) open_program(operation);
            else if (key==COPY_PATH) {
                int rc=d2_clip_set(operation,strlen(operation));
                if (rc<0) error_box(rc);
            }
            else if (key==D2_F2 && f->marked<=1)
                query("Переименовать",f->items[f->chosen].file.name,rename_file);
            else if (key==D2_DELETE) {
                if (under(trash,operation) || !strcasecmp(operation,"C:/home/desktop/trash.lnk")) return;
                int forever=operation[0]!='C' || under(operation,trash);
                char question[128];
                snprintf(question,sizeof(question),"%s\n%s",forever?"Удалить навсегда?":"Переместить в корзину?",leaf(operation));
                if (f->marked>1) snprintf(question,sizeof(question),"%s\nВыбрано %d",
                    forever?"Удалить навсегда?":"Переместить в корзину?",f->marked);
                confirm(question,forever?"Удалить":"В корзину",remove_selected);
            } else if (key==18 && f->bin) apply_selected(f,1);
            else if (key==4) send_shortcut(f);
            else if (key==5) open_editor(operation);
            return;
        }
        single(f,clamp(f->chosen,0,f->count-1));
        reveal(v);
    }
}

void files(Window *v,int op,int a,int b) {
    Folder *f=v->state;
    if (op==OPEN) {
        f=v->state=calloc(1,sizeof(Folder));
        if (!f) { close_window(v); error_box(-12); return; }
        f->chosen=-1;
        if (d2_getcwd(f->path,LINE)) strcpy(f->path,system_drive?"C:/":"A:/");
        strcpy(f->history[0],f->path);
        read_dir(f);
        return;
    }
    if (!f) return;
    if (op==CLOSE) {
        if (v==menu_owner) { file_menu=0; menu_owner=NULL; }
        if (pending==f) pending=NULL;
        reset(f);
        free(f->items);
        free(f);
        v->state=NULL;
        return;
    }
    int w=v->w,h=v->h,n=cols(v),lines=rows(v);
    if (op==TICK && !v->hidden) check_media(f);
    else if (op==DRAW) draw_files(v);
    else if (op==RESIZE) { scroll_to(v,f->first/n); if (f->chosen>=0) reveal(v); }
    else if (op==WHEEL) scroll_to(v,f->first/n-a*(as_list(v)?3:1));
    else if (op==PRESS || op==DOUBLE) {
        if (inside(a,b,4,29,24,24)) {
            if (f->disks || f->pattern[0]) navigate(f,f->path);
            else if (f->current) visit(f,f->history[f->current-1],f->current-1);
        } else if (inside(a,b,f->bin?28:52,29,24,24)) up(f);
        else if (!f->bin && inside(a,b,28,29,24,24)) {
            if (!f->disks && !*f->pattern && f->current<f->last)
                visit(f,f->history[f->current+1],f->current+1);
        }
        else if (f->bin && b<57) {
            int rw=w<335?102:116,cw=w<335?96:144;
            if (inside(a,b,57,30,rw,21) && f->chosen>=0) action(v,18);
            else if (inside(a,b,w-10-cw,30,cw,21)) empty_trash();
        } else if (inside(a,b,82,30,25,22)) { f->disks=1; f->chosen=-1; f->first=f->pattern[0]=0; read_dir(f); }
        else if (inside(a,b,107,30,w-153,22)) action(v,12);
        else if (inside(a,b,w-44,30,41,22)) view_menu(v);
        else if (inside(a,b,8,57,w-16,h-83)) {
            if (f->count>n*lines && a>=w-9) {
                scroll_to(v,(b-57)*((f->count+n-1)/n-lines+1)/(h-83));
                return;
            }
            int next=item_at(v,a,b);
            if (next<0) single(f,-1);
            else if (op==DOUBLE && f->chosen==next && !modifiers && f->marked<=1) action(v,13);
            else {
                if (modifiers || !selected(f,next)) select_item(f,next,modifiers);
                else f->chosen=next;
                if (!f->disks && selected(f,next)) drag_files(v,a+v->x,b+v->y);
            }
        }
    } else if (op==KEY) action(v,a);
}

int file_menu;
static int menu_x,menu_y,highlight;
static struct { const char *name,*hint; int key; } items[20];
enum { MW=216, MH=21 };

static void item(const char *name,const char *hint,int key) {
    items[file_menu].name=name;
    items[file_menu].hint=hint;
    items[file_menu++].key=key;
}

static int desk_menu;
static const int desk_icons[]={ ICON_FOLDER,ICON_TEXT,ICON_DOCS,ICON_APPS,ICON_SETTINGS };
static const int desk_row[]={ 6,36,76,116,146 };

static void show_menu(Window *v,int x,int y,int desk) {
    desk_menu=desk;
    menu_owner=v;
    menu_x=clamp(x,0,W-MW);
    menu_y=clamp(y,0,BAR-(desk?181:file_menu*MH+8));
    highlight=-1;
    dirty=1;
}

static void view_menu(Window *v) {
    Folder *f=v->state;
    file_menu=0;
    item(as_list(v)?"Значки":"Список","",TOGGLE_LIST);
    if (!f->disks) {
        const char *titles[]={"По имени","По размеру","По типу"};
        for (int i=0;i<3;i++)
            item(titles[i],f->sort==i?(f->descending?"↓":"↑"):"",SORT_NAME+i);
    }
    show_menu(v,v->x+v->w-MW-4,v->y+54,0);
}

static void context(Window *v,int x,int y) {
    Folder *f=v->state;
    int desk=v==&desk_window;
    file_menu=0;
    if (desk && f->chosen<0) {
        item("Новая папка","",D2_F7);
        item("Текстовый документ","",CREATE_TEXT);
        item("Вставить","",can_paste()?22:0);
        item("Упорядочить значки","",ARRANGE);
        item("Настройки экрана","",DISPLAY);
        show_menu(v,x,y,1);
        return;
    }
    if (f->bin || (f->chosen>=0 && selected_path(f,operation) &&
            (!strcasecmp(operation,trash) || !strcasecmp(operation,"C:/home/desktop/trash.lnk")))) {
        if (!f->bin) item("Открыть","Enter",13);
        else if (f->chosen>=0) {
            item("Восстановить","Ctrl+R",18);
            item("Удалить навсегда","Del",D2_DELETE);
        }
        item("Очистить корзину","",trash_full()?EMPTY_BIN:0);
        show_menu(v,x,y,0);
        return;
    }
    if (f->chosen>=0 && f->marked<=1) item("Открыть","Enter",13);
    if (!f->disks && !f->error) {
        if (f->chosen>=0) {
            if (f->marked<=1 && f->items[f->chosen].file.type==FS_FILE && selected_path(f,operation)) {
                if (d2_lua_path(operation)) item("Запустить","",RUN_LUA);
                if (!has_extension(operation,"D2")) item("Открыть с помощью","",OPEN_WITH);
            }
            item("Копировать","Ctrl+C",3);
            item("Вырезать","Ctrl+X",24);
        }
        if (can_paste() && !f->pattern[0]) item("Вставить","Ctrl+V",22);
        if (f->chosen>=0 && selected_path(f,operation)) {
            if (f->marked<=1) {
                int packaged=f->items[f->chosen].app;
                if (packaged) item("Показать содержимое","",CONTENTS);
                if ((packaged || has_extension(operation,"D2") || has_extension(operation,"pek")) && !under(operation,"C:/apps") && !in_trash(operation))
                    item("В Программы","",INSTALL);
                if (has_extension(operation,"BAT") || has_extension(operation,"LNK"))
                    item("В Блокноте","Ctrl+E",5);
                item("Копировать путь","",COPY_PATH);
                if (!desk) item("Ярлык на стол","Ctrl+D",4);
                item("Переименовать","F2",D2_F2);
            }
            if (strcasecmp(operation,trash)) item("Удалить","Del",D2_DELETE);
        }
        if (!desk && f->chosen<0) {
            if (!f->pattern[0]) {
                item("Новая папка","F7",D2_F7);
                item("Текстовый документ","",CREATE_TEXT);
            }
            item("Найти","Ctrl+F",6);
            item("Новое окно","Ctrl+N",14);
        }
    }
    if (f->chosen<0) item("Обновить","F5",D2_F5);
    if (f->chosen>=0 && f->marked<=1) item("Свойства","Ctrl+P",16);
    show_menu(v,x,y,0);
}

void file_context(Window *v,int x,int y) {
    if (!inside(x,y,v->x+8,v->y+57,v->w-16,v->h-83)) return;
    Folder *f=v->state;
    int clicked=item_at(v,x-v->x,y-v->y);
    if (!selected(f,clicked)) single(f,clicked);
    else f->chosen=clicked;
    context(v,x,y);
}

/* На рабочем столе действуют те же операции, что и в каталоге Desktop */
static int desk_select(int id) {
    Folder *f=&desktop_folder;
    desk_window.state=f;
    desk_window.w=W;
    desk_window.h=BAR;
    strcpy(f->path,system_drive?"C:/home/desktop":"A:/home/desktop");
    f->chosen=-1;
    read_dir(f);
    if (f->error) { error_box(f->error); return 0; }
    if (id<0) return 1;
    char path[LINE];
    if (shortcut_path(id,path)) {
        for (int i=0;i<f->count;i++) if (!strcasecmp(f->items[i].file.name,leaf(path))) {
            single(f,i);
            return 1;
        }
    }
    shortcuts_changed();
    return 0;
}

void desktop_action(int id,int key) {
    if (desk_select(id)) action(&desk_window,key);
}

void desktop_context(int x,int y,int id) {
    if (desk_select(id)) context(&desk_window,x,y);
}

void file_menu_draw(void) {
    panel(menu_x,menu_y,MW,desk_menu?181:file_menu*MH+8,CANVAS);
    if (desk_menu) {
        rect(menu_x+12,menu_y+68,MW-24,1,EDGE);
        rect(menu_x+12,menu_y+106,MW-24,1,EDGE);
    }
    for (int i=0;i<file_menu;i++) {
        int y=menu_y+(desk_menu?desk_row[i]:4+i*MH),h=desk_menu?26:MH;
        if (i==highlight && items[i].key) tile(menu_x+5,y,MW-10,h,TINT,2);
        if (desk_menu) icon(menu_x+15,y+5,desk_icons[i],1);
        label(menu_x+(desk_menu?43:10),y+(desk_menu?5:2),items[i].name,items[i].key?INK:SHADE,
              MW-(desk_menu?49:20+text_width(items[i].hint)),0);
        label(menu_x+MW-12-text_width(items[i].hint),y+2,items[i].hint,SLATE,64,0);
    }
}

void file_menu_input(int key,int x,int y,int press) {
    int previous=highlight;
    if (key==D2_UP_ARROW) highlight=highlight<=0?file_menu-1:highlight-1;
    else if (key==D2_DOWN_ARROW) highlight=(highlight+1)%file_menu;
    else if (!key) {
        highlight=-1;
        for (int i=0;i<file_menu;i++) if (inside(x,y,menu_x+4,menu_y+(desk_menu?desk_row[i]:4+i*MH),
                MW-8,desk_menu?26:MH)) highlight=i;
    }
    if (highlight!=previous) dirty=1;
    if (key==27 || key==13 || press) {
        file_menu=0;
        dirty=1;
        if (highlight>=0 && items[highlight].key && (key==13 || (press&1))) action(menu_owner,items[highlight].key);
    }
}

/* Нажатие сохраняет группу до отпускания. Случайный сдвиг на пару точек ничего не переносит */
static struct {
    Window *source;
    int id,active,x,y,u,v,collapse,dx,dy,small;
    unsigned ctrl;
} drop;

static void start_drag(Window *v,int id,int x,int y,int cx,int top,int small) {
    drop.dx=cx-x; drop.dy=top-y; drop.small=small;
    drop.source=v;
    drop.id=id;
    drop.x=x; drop.y=y;
    drop.active=drop.collapse=0;
    drop.ctrl=modifiers&D2_MOUSE_CTRL;
}

void desktop_drag(int id,int x,int y) {
    int cx,top;
    shortcut_position(id,&cx,&top);
    start_drag(&desk_window,id,x,y,cx,top,0);
}

static Window catalog_window;
void program_drag(const char *path,int packaged,int icon,const char *name,int x,int y,int cx,int top) {
    static Folder catalog;
    static Item entry;
    static char caption[56];
    d2_drive disk;
    if (d2_disk_info(system_drive,&disk)) return;
    entry.file.type=packaged?FS_DIR:FS_FILE;
    entry.app=packaged;
    entry.icon=icon;
    strcpy(entry.file.name,leaf(path));
    strcpy(caption,name);
    entry.caption=caption;
    strcpy(catalog.path,path);
    catalog.path[leaf(path)-path-1]=0;
    catalog.generation=disk.generation;
    catalog.items=&entry;
    catalog.count=1;
    catalog_window.state=&catalog;
    start_drag(&catalog_window,-1,x,y,cx,top,0);
}

static void drag_files(Window *v,int x,int y) {
    Folder *f=v->state;
    int i=f->chosen-f->first;
    if (as_list(v)) start_drag(v,-1,x,y,v->x+25,v->y+TOP+i*ROW_H+6,1);
    else start_drag(v,-1,x,y,v->x+52+i%cols(v)*GRID_W,v->y+TOP+6+i/cols(v)*GRID_H,0);
    drop.collapse=!modifiers && f->marked>1;
}

int dropping(void) { return drop.active; }

void cancel_drag(void) {
    if (drop.active) dirty=1;
    drop.active=0;
    drop.source=NULL;
}

static int target_item(Window *to,int x,int y) {
    if (!to) return shortcut_at(x,y);
    if (to->type!=FILES || !to->state) return -1;
    Folder *f=to->state;
    int i=item_at(to,x-to->x,y-to->y);
    if (i<0 || f->bin || f->items[i].file.type!=FS_DIR || f->items[i].app ||
        (drop.source==to && selected(f,i))) return -1;
    return i;
}

static int is_program(Folder *f) {
    if (!f || f->chosen<0 || f->chosen>=f->count) return 0;
    Item *item=f->items+f->chosen;
    return item->app || (item->file.type==FS_FILE && has_extension(item->file.name,"d2"));
}

static void drop_files(Window *from,int x,int y) {
    Window *to=window_at(x,y);
    if (y>=BAR || (to && to->type!=FILES && to->type!=APPS)) return;
    if (from==&desk_window && !desk_select(drop.id)) return;
    Folder *source=from->state;
    if (!source || source->stale || source->error || (unsigned)source->chosen>=(unsigned)source->count) return;
    if (to && to->type==APPS) {
        if (from!=&catalog_window && (is_program(source) || has_extension(source->items[source->chosen].file.name,"pek"))) install_app(source);
        return;
    }
    char dir[LINE];
    unsigned generation=0;
    int hit=target_item(to,x,y);
    if (to) {
        Folder *f=to->state;
        int b=y-to->y;
        if (!f || f->stale || f->error || b<57 || b>=to->h-FOOT) return;
        if (f->disks) {
            if (hit<0) return;
            strcpy(dir,f->items[hit].file.name);
            int drive=d2_drive_index(*dir);
            if (drive>=SHARED_S) generation=f->ports[drive-SHARED_S];
        } else {
            if (!same_volume(f)) return;
            generation=f->generation;
            if (hit>=0) {
                if (!entry_path(f,hit,dir)) return;
            } else {
                if (f->pattern[0] || from==to) return;
                strcpy(dir,f->path);
            }
        }
    } else if (hit<0 || (from==&desk_window && drop.id==hit) || !shortcut_target(hit,dir)) {
        char path[LINE];
        if (from==&desk_window) {
            if (shortcut_path(drop.id,path)) place_icon(leaf(path),x,y);
            return;
        }
        strcpy(dir,system_drive?"C:/home/desktop":"A:/home/desktop");
        if (!drop.ctrl && !source->bin && source->marked<=1 && is_program(source) && selected_path(source,path)) {
            if (!same_volume(source)) return;
            int rc=create_shortcut(path,NULL,x,y);
            if (rc) error_box(rc);
            return;
        }
    }
    if (!strcasecmp(dir,trash)) {
        if (source->bin) return;
        if (source->path[0]!='C') { message("На съёмном диске удаляйте в \"Файлах\""); return; }
        apply_selected(source,0);
        return;
    }
    if (under(dir,trash)) return;
    if (!generation) {
        d2_drive d;
        int rc=d2_disk_info(d2_drive_index(*dir),&d);
        if (rc) { error_box(rc); return; }
        generation=d.generation;
    }
    if (!gather(source,1,!drop.ctrl)) return;
    if (!to && hit<0 && source->marked<=1) group_place(x,y);
    group_paste(1,dir,generation);
}

void drop_input(int x,int y,int pressed) {
    Window *from=drop.source;
    if (!from) return;
    if (!drop.active && (abs(x-drop.x)>4 || abs(y-drop.y)>4)) drop.active=1;
    if (drop.active) drop.ctrl=modifiers&D2_MOUSE_CTRL;
    if (pressed) {
        drop.u=x; drop.v=y;
        if (drop.active) dirty=1;
        return;
    }
    int transfer=drop.active;
    if (transfer) drop_files(from,x,y);
    cancel_drag();
    if (!transfer && drop.collapse && from->state) {
        Folder *f=from->state;
        single(f,f->chosen);
        dirty=1;
    }
}

static void outline(int x,int y,int w,int h) {
    rect(x,y,w,2,ACCENT);
    rect(x,y+h-2,w,2,ACCENT);
    rect(x,y+2,2,h-4,ACCENT);
    rect(x+w-2,y+2,2,h-4,ACCENT);
}

void drop_draw(void) {
    if (!dropping()) return;
    Folder *f=drop.source->state;
    int desk=drop.source==&desk_window,n=desk?1:max(1,f->marked);
    char text[96],name[56]="";
    int img=ICON_PROGRAM;
    if (desk) img=shortcut_info(drop.id,name);
    else if (f->chosen>=0 && f->chosen<f->count) {
        Item *e=f->items+f->chosen;
        img=e->icon;
        strcpy(name,e->caption?e->caption:e->file.name);
    } else return;
    short_name(text,name,137);
    Window *to=window_at(drop.u,drop.v);
    int hit=target_item(to,drop.u,drop.v);
    int copy=!!drop.ctrl,link=0,bin=0;
    if (!to) {
        int id=hit>=0?shortcut_info(hit,NULL):0;
        bin=id==ICON_TRASH;
        if (hit>=0 && (bin || id==ICON_DOCS || id==ICON_FOLDER || id==ICON_PICS) &&
            (!desk || hit!=drop.id)) {
            int u,v;
            shortcut_position(hit,&u,&v);
            outline(u-24,v-6,48,44);
        } else link=!desk && !copy && !f->bin && n==1 && is_program(f);
        if (!desk && f->path[0]!='C') copy=1;
    } else if (to->type==APPS) {
        copy=1;
        if (!desk && (is_program(f) || has_extension(f->items[f->chosen].file.name,"pek"))) outline(to->x+2,to->y+25,to->w-4,to->h-28);
    } else if (to->type==FILES && to->state) {
        Folder *target=to->state;
        bin=target->bin;
        int drive=target->disks && hit>=0?target->items[hit].file.name[0]:target->path[0];
        if ((desk?'C':f->path[0])!=drive) copy=1;
        if (hit>=0) {
            int i=hit-target->first;
            if (as_list(to)) outline(to->x+7,to->y+TOP+i*ROW_H,to->w-14,29);
            else outline(to->x+8+i%cols(to)*GRID_W,to->y+TOP+i/cols(to)*GRID_H,88,65);
        } else if (bin) outline(to->x+3,to->y+57,to->w-6,to->h-60-FOOT);
    }
    int w=max(48,text_width(text)+14);
    int x=drop.u+drop.dx,y=drop.v+drop.dy;
    drag_icon(x-(drop.small?8:16),y,img,drop.small);
    if (drop.small) y-=16;
    if (n>1) {
        char count[16];
        snprintf(count,sizeof(count),"%d",n);
        int width=text_width(count)+10;
        tile(x+9,y-5,width,17,ACCENT,4);
        middle(x+9+width/2,y-5,count,CAPTION,width);
    }
    if (link || copy || bin) {
        tile(x-20,y+18,18,17,bin?ACCENT:CANVAS,3);
        if (bin) icon(x-19,y+18,ICON_TRASH,1);
        else if (link) {
            line(x-15,y+30,x-8,y+23,INK);
            rect(x-13,y+23,6,2,INK); rect(x-9,y+23,2,6,INK);
        } else {
            rect(x-16,y+25,10,2,INK); rect(x-12,y+21,2,10,INK);
        }
    }
    x=clamp(x,w/2+3,W-w/2-4);
    tile(x-w/2,y+37,w,18,TRAY,3);
    middle(x,y+38,text,LIGHT,w-6);
}

/* Список в диалоге использует те же правила сортировки, значки и учёт носителя */
static Folder picker;
static int pick_list;
static const char *pick_error;
enum { PICK_ROWS=7 };

static void pick_dir(const char *path) {
    if (path!=picker.path) strcpy(picker.path,path);
    picker.first=0;
    picker.chosen=-1;
    pick_error=NULL;
    for (int i=0;i<2;i++) picker.ports[i]=d2_media_generation(SHARED_S+i);
    read_dir(&picker);
}

void picker_begin(Field *field) {
    char dir[LINE],title[LINE];
    const char *path=field->value,*name=leaf(path);
    if (*path && path[1]==':' && name>path+2) {
        memcpy(dir,path,name-path);
        dir[name-path]=0;
        int n=strlen(dir);
        if (n>3) dir[n-1]=0;
    } else if (d2_getcwd(dir,sizeof(dir))) strcpy(dir,system_drive?"C:/":"A:/");
    for (char *p=dir;*p;p++) if (*p=='\\') *p='/';
    if (d2_drive_index(*dir)>=0) dir[0]=d2_drive_letter(d2_drive_index(*dir));
    strcpy(title,name);
    if (name!=path && (path[1]!=':' || name<=path+2)) strcpy(title,path);
    input_set(field,title);
    pick_list=0;
    pick_dir(dir);
}

void picker_end(void) {
    reset(&picker);
    free(picker.items);
    memset(&picker,0,sizeof(picker));
}

void picker_draw(int x,int y,Field *field) {
    Folder *f=&picker;
    int left=15;
    for (int i=0;i<VOLUMES;i++) {
        if (i>=SHARED_S && !f->ports[i-SHARED_S]) continue;
        char disk[]={d2_drive_letter(i),':',0};
        button(x+left-3,y+32,36,disk,f->path[0]==*disk);
        left+=40;
    }
    int width=332-left;
    box(x+left,y+32,width,21,CANVAS,EDGE);
    int skip=max(0,(int)cells_in(f->path)-(width-12)/8);
    label(x+left+6,y+34,f->path+byte_at(f->path,skip),INK,width-12,0);
    button(x+338,y+32,66,"Вверх",0);
    box(x+12,y+60,392,144,CANVAS,pick_list?SEA:EDGE);
    if (f->error || !f->count)
        middle(x+208,y+120,f->error?problem(f->error):"Папка пуста",SLATE,370);
    for (int i=0;i<PICK_ROWS && f->first+i<f->count;i++) {
        Item *e=f->items+f->first+i;
        int selected=f->first+i==f->chosen,row=y+62+20*i;
        if (selected) rect(x+14,row,380,20,pick_list?SELECT:FACE);
        int fg=selected && pick_list?LIGHT:INK;
        icon(x+20,row+2,e->icon,1);
        label(x+44,row+2,e->file.name,fg,244,0);
        char size[36];
        snprintf(size,sizeof(size),"%u Б",e->file.size);
        label(x+295,row+2,e->file.type==FS_DIR?"Папка":size,fg==LIGHT?LIGHT:SLATE,96,0);
    }
    if (f->count>PICK_ROWS) {
        int len=max(8,138*PICK_ROWS/f->count);
        rect(x+396,y+63,5,138,FACE);
        rect(x+396,y+63+(138-len)*f->first/(f->count-PICK_ROWS),5,len,SHADE);
    }
    label(x+13,y+216,"Имя файла",INK,94,0);
    box(x+102,y+213,302,22,CANVAS,pick_list?EDGE:SEA);
    if (!pick_list) input_draw(field,x+107,y+216,292,INK,CANVAS);
    else mono(x+107,y+216,field->value,INK,292,0);
    label(x+13,y+250,pick_error?pick_error:"",pick_error?22:SLATE,162,0);
}

static void pick_parent(void) {
    char *end=strrchr(picker.path,'/');
    if (!end || end==picker.path+2) picker.path[3]=0;
    else *end=0;
    pick_dir(picker.path);
}

static void pick_select(Field *field,int row) {
    pick_list=1;
    picker.chosen=clamp(row,0,picker.count-1);
    if (picker.chosen<0) return;
    if (picker.chosen<picker.first) picker.first=picker.chosen;
    if (picker.chosen>=picker.first+PICK_ROWS) picker.first=picker.chosen-PICK_ROWS+1;
    Item *item=picker.items+picker.chosen;
    if (item->file.type==FS_FILE) input_set(field,item->file.name);
}

void picker_key(Field *field,int key) {
    pick_error=NULL;
    int i=picker.chosen;
    if (key==9) {
        if (pick_list) pick_list=0;
        else pick_select(field,max(0,i));
    } else if (key==D2_UP_ARROW || key==D2_DOWN_ARROW) pick_select(field,i+(key==D2_UP_ARROW?-1:1));
    else if (key==D2_PAGE_UP || key==D2_PAGE_DOWN) pick_select(field,i+(key==D2_PAGE_UP?-PICK_ROWS:PICK_ROWS));
    else if (key==D2_F5) pick_dir(picker.path);
    else if (pick_list && key==8) pick_parent();
    else if (pick_list && (key==D2_HOME || key==D2_END)) pick_select(field,key==D2_HOME?0:picker.count-1);
    else {
        pick_list=0;
        picker.chosen=-1;
        input_key(field,key);
    }
}

void picker_scroll(int delta) {
    picker.first=clamp(picker.first-delta*3,0,max(0,picker.count-PICK_ROWS));
    dirty=1;
}

int picker_press(Field *field,int x,int y,int twice) {
    pick_error=NULL;
    int left=12;
    for (int i=0;i<VOLUMES;i++) {
        if (i>=SHARED_S && !picker.ports[i-SHARED_S]) continue;
        if (inside(x,y,left,32,36,21)) {
            char disk[]={d2_drive_letter(i),':','/',0};
            pick_dir(disk);
            return 0;
        }
        left+=40;
    }
    if (inside(x,y,338,32,66,21)) pick_parent();
    else if (inside(x,y,102,213,302,22)) {
        pick_list=0;
        field->selected=0;
        field->at=byte_at(field->value,(x-103)/8);
    } else if (inside(x,y,14,62,388,140)) {
        if (x>=395) picker.first=clamp((y-62)*picker.count/140,0,max(0,picker.count-PICK_ROWS));
        else {
            int i=picker.first+(y-62)/20;
            if (i>=picker.count) return 0;
            int again=twice && pick_list && picker.chosen==i;
            pick_select(field,i);
            if (again) return 1;
        }
    }
    return 0;
}

int picker_result(Field *field,int program) {
    char full[LINE];
    const char *name=field->value;
    if (pick_list && picker.chosen>=0) name=picker.items[picker.chosen].file.name;
    if (!*name) { pick_error="Введите имя"; return 0; }
    int explicit=*name=='/' || *name=='\\' || name[1]==':';
    if (name[1]==':') strcpy(full,name);
    else if (explicit) {
        if (strlen(name)+2>=LINE) { pick_error="Длинный путь"; return 0; }
        memcpy(full,picker.path,2);
        strcpy(full+2,name);
    } else if (join_path(full,picker.path,name)) { pick_error="Длинный путь"; return 0; }
    int drive=d2_drive_index(*full);
    if (!explicit || drive>=SHARED_S) {
        unsigned gen=drive>=SHARED_S?picker.ports[drive-SHARED_S]:picker.generation;
        if ((!explicit && picker.error) || !gen || d2_media_generation(drive)!=gen) {
            pick_dir(picker.path);
            pick_error="Проверьте диск";
            return 0;
        }
    }
    struct stat s;
    if (!stat(full,&s) && (s.st_mode&0040000)) {
        if (program && package_main(full,field->value)) return 1;
        char cwd[LINE],dest[LINE];
        if (d2_getcwd(cwd,LINE)) strcpy(cwd,system_drive?"C:/":"A:/");
        if (change_dir(full)) { pick_error="Проверьте папку"; return 0; }
        int rc=d2_getcwd(dest,LINE);
        if (change_dir(cwd)) change_dir(system_drive?"C:/":"A:/");
        if (rc) { pick_error="Длинный путь"; return 0; }
        pick_dir(dest);
        if (!pick_list) input_set(field,"");
        return 0;
    }
    strcpy(field->value,full);
    return 1;
}
