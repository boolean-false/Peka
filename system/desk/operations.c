/* В одном запросе публикуется один объект верхнего уровня. Можно отменить
   большую папку и сохранить уже перенесённые соседние файлы */
#include "ui.h"
#include "../os/package.h"
#include <sys/stat.h>
#include <errno.h>

typedef struct {
    char *path;
    int folder;
} Member;
typedef struct {
    Member *items;
    int count,capacity,cut;
    unsigned generation;
} Group;
static Group clipboard,dragged;
static Group *group;
static char dest[LINE],target[LINE];
static unsigned target_generation,revision,shown;
static int index_file,completed,skipped,conflict,chosen,progress,merge;
static int place_x,place_y;
void group_place(int x,int y) { place_x=x; place_y=y; }

static int drive(const char *s) { return d2_drive_index(*s); }

static void clear_group(Group *g) {
    for (int i=0;i<g->count;i++) free(g->items[i].path);
    free(g->items);
    memset(g,0,sizeof(*g));
}

int can_paste(void) { return clipboard.count>0; }
int copying(void) { return group!=NULL; }
int copy_running(void) { return group && !conflict; }

void group_begin(int drag,int cut,unsigned generation) {
    Group *g=drag?&dragged:&clipboard;
    clear_group(g);
    if (drag) place_x=-1;
    g->cut=cut;
    g->generation=generation;
}

int group_add(int drag,const char *path,int folder) {
    Group *g=drag?&dragged:&clipboard;
    if (g->count==g->capacity) {
        int n=g->capacity?g->capacity*2:8;
        Member *items=realloc(g->items,n*sizeof(Member));
        if (!items) { clear_group(g); return -12; }
        g->items=items;
        g->capacity=n;
    }
    Member *m=g->items+g->count;
    m->path=malloc(strlen(path)+1);
    if (!m->path) { clear_group(g); return -12; }
    strcpy(m->path,path);
    m->folder=folder;
    g->count++;
    return 0;
}

static void finish(int err) {
    if (progress>0) d2_copy_step(1);
    int total=group->count;
    if (group==&dragged && place_x>=0 && completed==1 && !err) place_icon(leaf(target),place_x,place_y);
    if (group==&dragged || group->cut || err==FS_CHANGED) clear_group(group);
    group=NULL;
    conflict=progress=0;
    folder_changed();
    if (err || skipped) {
        char text[320];
        snprintf(text,sizeof(text),"%s\nГотово  %d из %d",err==-4?"Копирование отменено":
            err==FS_BUSY?"Файл занят или диск изменился":err?problem(err):"Часть объектов пропущена",completed,total);
        message(text);
    }
}

int move_file(const char *from,const char *to,int replace) {
    char pair[2*LINE];
    strcpy(pair,from);
    int n=strlen(from)+1;
    strcpy(pair+n,to);
    return d2_request(D2_RENAME,0,0,replace?D2_RENAME_REPLACE:D2_RENAME_EXACT,pair,n+strlen(to)+1,0);
}

int unique_name(char *target,const char *dest,const char *name,int folder) {
    const char *ext=strrchr(name,'.');
    if (!ext || ext==name || folder) ext=name+strlen(name);
    for (int i=2;i<FS_SLOTS+2;i++) {
        char tail[64],other[FS_NAMES];
        int n=snprintf(tail,sizeof(tail)," (%d)%s",i,ext);
        int prefix=min(ext-name,FS_NAMES-1-n);
        if (prefix<=0) return FS_LONG;
        while (prefix && (name[prefix]&192)==128) prefix--;
        snprintf(other,sizeof(other),"%.*s%s",prefix,name,tail);
        if (join_path(target,dest,other)) return FS_LONG;
        struct stat st;
        if (stat(target,&st)) return errno==ENOENT?0:-errno;
    }
    return FS_EXISTS;
}

static int begin(int choice) {
    Member *item=group->items+index_file;
    const char *src=item->path;
    if (item->folder) {
        int n=strlen(src);
        if (!strncasecmp(src,dest,n) && (!dest[n] || dest[n]=='\\' || dest[n]=='/')) return FS_INVALID;
    }
    d2_drive from,to;
    if (d2_disk_info(drive(src),&from) || from.generation!=group->generation ||
        d2_disk_info(drive(dest),&to) || to.generation!=target_generation) return FS_CHANGED;
    if (choice && to.revision!=revision) return FS_BUSY;
    if (join_path(target,dest,leaf(src))) return FS_LONG;
    if (group->cut && drive(dest)!=drive(src)) return FS_INVALID;
    if (group->cut && !strcasecmp(src,target)) return 0;
    if (choice==2) {
        int rc=unique_name(target,dest,leaf(src),item->folder);
        if (rc) return rc;
    } else if (!choice) {
        struct stat st;
        if (!stat(target,&st)) {
            merge=!!(st.st_mode&0040000);
            conflict=1;
            chosen=1;
            if (merge!=item->folder || !strcasecmp(src,target) || (merge && group->cut)) merge=-1;
            revision=to.revision;
            dirty=1;
            return 0;
        }
        if (errno!=ENOENT) return -errno;
    }
    if (group->cut) {
        int rc=move_file(src,target,choice==3);
        if (!rc) forget_origin(src);
        return rc;
    }
    return begin_copy(src,target,item->folder,choice==3,from.generation,to.generation);
}

static void advance(int choice) {
    if (choice==1) { skipped++; index_file++; }
    else {
        progress=progress?d2_copy_step(0):begin(choice);
        if (conflict) return;
        if (progress<0) { finish(progress); return; }
        if (!progress) { completed++; index_file++; }
    }
    if (index_file>=group->count) { finish(0); return; }
    if (!progress || ((now-shown)&0x7fffffffu)>=50) { shown=now; dirty=1; }
}

void group_paste(int drag,const char *dir,unsigned generation) {
    Group *g=drag?&dragged:&clipboard;
    if (!g->count || group) return;
    if (g->cut && drive(dir)!=drive(g->items[0].path)) {
        if (drag) g->cut=0;
        else { message("Для другого диска выберите \"Копировать\""); return; }
    }
    strcpy(dest,dir);
    target_generation=generation;
    group=g;
    completed=skipped=index_file=progress=conflict=0;
    shown=now;
    advance(0);
    dirty=1;
}

void copy_tick(void) {
    if (group && !conflict) advance(0);
}

static int px(void) { return (W-338)/2; }
static int py(void) { return (H-178)/2-5; }

void copy_draw(void) {
    int x=px(),y=py();
    panel(x,y,338,178,CANVAS);
    heading(x,y,338,group->cut?"Перемещение":"Копирование");
    const char *path=group->items[index_file].path;
    char text[320],name[FS_NAMES];
    short_name(name,leaf(path),190);
    if (conflict) {
        icon(x+23,y+65,group->items[index_file].folder?ICON_FOLDER:ICON_TEXT,1);
        snprintf(text,sizeof(text),"%s уже есть на диске %c",name,dest[0]);
        label(x+50,y+65,text,INK,275,0);
        if (merge==1) label(x+50,y+88,"Совпадающие файлы заменятся",SLATE,272,0);
        button(x+15,y+122,88,"Пропустить",chosen==0);
        button(x+110,y+122,126,"Сохранить оба",chosen==1);
        if (merge>=0) button(x+243,y+122,82,merge?"Объединить":"Заменить",chosen==2);
        return;
    }
    snprintf(text,sizeof(text),"Диск %c   →   %s",path[0],dest);
    label(x+21,y+48,text,INK,295,0);
    label(x+21,y+75,name,SLATE,201,0);
    snprintf(text,sizeof(text),"%d из %d",index_file+1,group->count);
    label(x+315-text_width(text),y+75,text,SLATE,95,0);
    tile(x+22,y+103,294,8,FAINT,3);
    tile(x+22,y+103,(index_file*1000+progress)*294/(1000*group->count),8,SEA,3);
    button(x+219,y+137,98,"Отмена",0);
}

void copy_input(int key,int x,int y) {
    x-=px(); y-=py();
    if (key==27 || (!key && (inside(x,y,316,4,18,17) || (!conflict && inside(x,y,219,137,98,21))))) {
        finish(-4);
        return;
    }
    if (!conflict) return;
    int n=merge<0?2:3;
    if (!key) {
        if (inside(x,y,15,122,88,21)) chosen=0;
        else if (inside(x,y,110,122,126,21)) chosen=1;
        else if (merge>=0 && inside(x,y,243,122,82,21)) chosen=2;
        else return;
        key=13;
    }
    if (key==D2_LEFT_ARROW) chosen=(chosen+n-1)%n;
    if (key==D2_RIGHT_ARROW || key==9) chosen=(chosen+1)%n;
    if (key==13) { conflict=0; advance(chosen+1); }
    dirty=1;
}
