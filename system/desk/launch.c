/* Рабочий стол и файловый менеджер читают описание программы из файла D2 */
#include "workspace.h"
#include "../os/commands.h"
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

typedef struct {
    char name[FS_NAMES],caption[FS_NAMES];
    int type,icon,cell;
} Shortcut;

static Shortcut *icons;
static int count,stale=1;
static char desk[]="C:/HOME/DESKTOP";

const char *leaf(const char *name) {
    const char *p=name;
    while (*name) {
        if (*name=='/' || *name=='\\') p=name+1;
        name++;
    }
    return p;
}

int same_file(const char *a,const char *b) {
    int id=d2_request(D2_STAT,0,0,D2_STAT_ID,a,strlen(a)+1,0);
    return id>0 && id==d2_request(D2_STAT,0,0,D2_STAT_ID,b,strlen(b)+1,0);
}

int join_path(char *dst,const char *folder,const char *file) {
    int n=strlen(folder);
    const char *divider=!n || folder[n-1]=='\\' || folder[n-1]=='/'?"":"/";
    if (n+strlen(divider)+strlen(file)>=LINE) return FS_LONG;
    strcpy(dst,folder);
    strcat(dst,divider);
    strcat(dst,file);
    return 0;
}

int change_dir(const char *name) {
    return d2_request(D2_CHDIR,0,0,0,name,strlen(name)+1,0);
}

int has_extension(const char *name,const char *ext) {
    const char *suffix=strrchr(leaf(name),'.');
    return suffix && !strcasecmp(suffix+1,ext);
}

static void trim(char *line) {
    while (*line && *line!='\r' && *line!='\n') line++;
    *line=0;
}

static int read_link(const char *path,char *target,char *label) {
    FILE *f=fopen(path,"r");
    if (!f) return FS_MISSING;
    char data[LINE],title[FS_NAMES],buf[BUFSIZ];
    setbuf(f,buf);
    int ok=fgets(data,LINE,f)!=NULL;
    if (ok && label && fgets(title,sizeof(title),f)) {
        trim(title);
        if (*title) strcpy(label,title);
    }
    fclose(f);
    if (!ok) return FS_INVALID;
    trim(data);
    for (char *s=data;*s;s++) if (*s=='\\') *s='/';
    if (!*data || strlen(data)>=LINE-1) return FS_INVALID;
    if (*data=='@' || data[1]==':') strcpy(target,data);
    else {
        int n=(*data=='/' || *data=='\\')?2:leaf(path)-path;
        if (n+strlen(data)>=LINE) return FS_LONG;
        memcpy(target,path,n);
        strcpy(target+n,data);
    }
    return 0;
}

static int symbol(const char *name) {
    if (!strcasecmp(name,"@files")) return ICON_PC;
    if (!strcasecmp(name,"@terminal")) return ICON_TERM;
    if (!strcasecmp(name,"@settings")) return ICON_SETTINGS;
    if (!strcasecmp(name,"@programs")) return ICON_APPS;
    if (!strcasecmp(name,"@tasks")) return ICON_JOBS;
    if (!strcasecmp(name,"@trash")) return ICON_TRASH;
    if (!strcasecmp(name,"@help")) return ICON_HELP;
    return ICON_PROGRAM;
}

int package_icon(const char *exe,char *title) {
    d2_app meta;
    int described=d2_app_info(exe,&meta);
    if (title && described && strlen(meta.title)<FS_NAMES) strcpy(title,meta.title);
    return program_icon(exe,described?app_icon(meta.icon):ICON_PROGRAM,title);
}

int folder_icon(const char *name) {
    if (!strcasecmp(name,"DOCUMENTS")) return ICON_DOCS;
    if (!strcasecmp(name,"PICTURES")) return ICON_PICS;
    if (!strcasecmp(name,"DESKTOP")) return ICON_DESK;
    if (!strcasecmp(name,"TRASH")) return ICON_TRASH;
    return ICON_FOLDER;
}

static int resolve_icon(const char *path,int type,char *caption) {
    char target[LINE];
    if (type==FS_FILE && has_extension(path,"LNK")) {
        if (read_link(path,target,caption)) return ICON_PROGRAM;
        if (*target=='@') return symbol(target);
        path=target;
        struct stat st;
        if (!stat(path,&st) && (st.st_mode&0040000)) type=FS_DIR;
    }
    const char *name=leaf(path);
    if (type==FS_DIR) {
        char exe[LINE];
        if (package_main(path,exe)) return package_icon(exe,caption);
        return folder_icon(name);
    }
    if (has_extension(name,"pek")) return ICON_DISK;
    if (has_extension(name,"D2")) {
        d2_app meta;
        int fallback=d2_app_info(path,&meta)?app_icon(meta.icon):ICON_PROGRAM;
        return program_icon(path,fallback,caption);
    }
    if (has_extension(name,"C") || has_extension(name,"H") || has_extension(name,"LUA")) return ICON_CODE;
    if (has_extension(name,"BAT")) return ICON_TERM;
    if (has_extension(name,"BMP") || has_extension(name,"PNG")) return ICON_IMAGE;
    if (has_extension(name,"WAV")) return ICON_SOUND;
    return ICON_TEXT;
}

int path_icon(const char *path,int type) { return resolve_icon(path,type,NULL); }

static void associated(const char *path) {
    char application[1][LINE];
    if (handlers(path,application,1)) execute(application[0],path,0,0);
    else open_with(path);
}

static void follow(const char *path,int depth,int program) {
    if (depth>6) { error_box(-40); return; }
    if (*path=='@') {
        int id=symbol(path);
        if (id==ICON_TRASH) open_folder("C:/HOME/TRASH");
        else if (id==ICON_APPS) open_window(APPS);
        else if (id==ICON_JOBS) open_window(JOBS);
        else if (id==ICON_PROGRAM) error_box(FS_INVALID);
        else if (id==ICON_HELP) open_guide(-1);
        else open_window(id==ICON_PC?FILES:id==ICON_TERM?TERM:SETTINGS);
        return;
    }
    struct stat s;
    if (stat(path,&s)) { error_box(FS_MISSING); return; }
    if (s.st_mode&0040000) {
        char exe[LINE];
        if (!in_trash(path) && package_main(path,exe)) follow(exe,depth+1,1);
        else open_folder(path);
        return;
    }
    if (has_extension(path,"LNK")) {
        char target[LINE];
        int rc=read_link(path,target,NULL);
        if (rc) error_box(rc);
        else follow(target,depth+1,program);
        return;
    }
    if (has_extension(path,"pek")) { install_package(path); return; }
    if (!has_extension(path,"D2") && !has_extension(path,"BAT") && !(program && d2_lua_path(path))) {
        associated(path);
        return;
    }
    char cwd[LINE],dir[LINE];
    int n=leaf(path)-path;
    if (n<=0 || n>=LINE) { error_box(FS_INVALID); return; }
    memcpy(dir,path,n);
    dir[n]=0;
    if (d2_getcwd(cwd,LINE)) strcpy(cwd,system_drive?"C:/":"A:/");
    int rc=change_dir(dir);
    if (rc) { error_box(rc); return; }
    if (has_extension(path,"BAT")) {
        if (open_window(TERM)) {
            char command[LINE];
            if (snprintf(command,LINE,"\"%s\"",path)>=LINE) error_box(FS_LONG);
            else shell_command(command,dir);
            folder_changed();
        }
    } else execute(path,"",0,0);
    if (change_dir(cwd)) change_dir(system_drive?"C:/":"A:/");
}

void open_path(const char *path) { follow(path,0,0); }
void open_program(const char *path) { follow(path,0,1); }

void open_guide(int type) {
    const char *topic=type==FILES?"files":type==TERM?"terminal":type==APPS?"apps":
                      type==SETTINGS?"settings":type==ABOUT?"update":"";
    char name[FS_NAMES];
    Window *v=front();
    if (type==CLIENT && v) {
        strcpy(name,v->key);
        char *dot=strrchr(name,'.');
        if (dot) *dot=0;
        topic=name;
    }
    update_favorites();
    if (!prefs.guide.available) { message("Гайд не установлен"); return; }
    if (type==CLIENT && v && !strcasecmp(v->key,leaf(prefs.guide.path))) return;
    if (has_extension(prefs.guide.path,"d2") || d2_lua_path(prefs.guide.path)) execute(prefs.guide.path,topic,0,0);
    else open_path(prefs.guide.path);
}

void shortcuts_changed(void) { stale=1; invalidate_desktop(); }

static int full;
static void load_icons(void) {
    count=stale=0;
    desk[0]=system_drive?'C':'A';
    full=system_drive && trash_full();
    int next=0;
    d2_dirent e;
    while (count<100 && (next=d2_next(desk,next,&e))>0) {
        if (!(count%8)) {
            Shortcut *items=realloc(icons,(count+8)*sizeof(Shortcut));
            if (!items) break;
            icons=items;
        }
        char full[LINE];
        if (join_path(full,desk,e.name)) continue;
        Shortcut *s=icons+count++;
        strcpy(s->name,e.name);
        strcpy(s->caption,e.name);
        if (e.type==FS_FILE && has_extension(e.name,"LNK")) s->caption[strlen(e.name)-4]=0;
        s->type=e.type;
        s->icon=resolve_icon(full,e.type,s->caption);
    }
}

static int rows(void) { return BAR/68; }
static int visible(void) { return min(count,W/96*rows()); }

static int trash_icon(int i) {
    return icons[i].icon==ICON_TRASH && !strcasecmp(icons[i].name,"trash.lnk");
}

static void place_grid(void) {
    int used[100]={0},n=visible(),cols=W/96,lines=rows(),last=(cols-1)*10+lines-1;
    for (int i=0;i<n;i++) {
        int at=icon_cell(icons[i].name);
        icons[i].cell=-1;
        if (at>=0 && at/10<cols && at%10<lines && !used[at]) {
            used[at]=1;
            icons[i].cell=at;
        }
    }
    for (int i=0;i<n;i++) if (trash_icon(i) && icons[i].cell<0 && !used[last]) {
        icons[i].cell=last;
        used[last]=1;
    }
    int next=0;
    for (int i=0;i<n;i++) if (icons[i].cell<0) {
        while (used[next/lines*10+next%lines]) next++;
        icons[i].cell=next/lines*10+next%lines;
        used[icons[i].cell]=1;
    }
}

void shortcut_position(int i,int *x,int *y) {
    int cell=icons[i].cell;
    *x=48+cell/10*96;
    *y=18+cell%10*68;
    if (trash_icon(i) && cell==(W/96-1)*10+rows()-1) {
        *x=W-48;
        *y=H-98;
    }
}

void place_icon(const char *name,int x,int y) {
    load_icons();
    place_grid();
    int cell=clamp(x/96,0,W/96-1)*10+clamp((y-7)/68,0,rows()-1);
    int prior=-1;
    for (int i=0;i<visible();i++) if (!strcasecmp(name,icons[i].name)) prior=icons[i].cell;
    if (prior<0) return;
    for (int i=0;i<visible();i++)
        if (icons[i].cell==cell && prior!=cell) save_cell(icons[i].name,prior);
    save_cell(name,cell);
    place_grid();
    invalidate_desktop();
    dirty=1;
    save_layout();
}

int shortcut_path(int id,char *path) {
    return id>=0 && id<count && !join_path(path,desk,icons[id].name);
}

int shortcut_info(int id,char *title) {
    if (id<0 || id>=count) return ICON_PROGRAM;
    if (title) strcpy(title,icons[id].caption);
    return icons[id].icon;
}

int shortcut_target(int id,char *path) {
    if (!shortcut_path(id,path)) return 0;
    if (icons[id].type==FS_DIR) return icons[id].icon==ICON_FOLDER || icons[id].icon==ICON_TRASH;
    if (!has_extension(path,"lnk")) return 0;
    char link[LINE];
    strcpy(link,path);
    if (read_link(link,path,NULL)) return 0;
    if (!strcasecmp(path,"@trash")) { strcpy(path,trash); return 1; }
    struct stat s;
    return *path!='@' && !stat(path,&s) && (s.st_mode&0040000);
}

int create_shortcut(const char *path,const char *label,int x,int y) {
    char link[LINE],title[FS_NAMES],name[FS_NAMES];
    const char *file=leaf(path);
    if (!*file || strlen(file)>=sizeof(title)) return FS_INVALID;
    strcpy(title,file);
    if (has_extension(title,"d2")) title[strlen(title)-3]=0;
    if (strlen(title)>FS_NAMES-5) return FS_LONG;
    snprintf(name,sizeof(name),"%s.lnk",title);
    desk[0]=system_drive?'C':'A';
    if (join_path(link,desk,name)) return FS_LONG;
    int fd=open(link,O_WRONLY|O_CREAT|O_EXCL,0666);
    if (fd<0) return -errno;
    char data[LINE+64];
    int n=snprintf(data,sizeof(data),"%s%s%s",path,label?"\n":"",label?label:"");
    int rc=n<0 || n>=(int)sizeof(data)?FS_LONG:write(fd,data,n)==n?0:-errno;
    if (close(fd) && !rc) rc=-errno;
    if (rc) unlink(link);
    else {
        folder_changed();
        if (x>=0) place_icon(name,x,y);
    }
    return rc;
}

int shortcuts_draw(int selected) {
    if (stale) { load_icons(); place_grid(); }
    int n=visible();
    for (int i=0;i<n;i++) {
        int x,y;
        shortcut_position(i,&x,&y);
        char text[FS_NAMES];
        short_name(text,icons[i].caption,82);
        int w=text_width(text)+10;
        icon(x-16,y,icons[i].icon==ICON_TRASH && full?ICON_FULL:icons[i].icon,0);
        tile(x-w/2,y+35,w,17,selected==i?ACCENT:TRAY,2);
        middle(x+1,y+36,text,selected==i?CAPTION:LIGHT,86);
    }
    return n;
}

int shortcut_at(int x,int y) {
    for (int i=0;i<visible();i++) {
        int u,v;
        shortcut_position(i,&u,&v);
        if (inside(x,y,u-45,v-3,90,58)) return i;
    }
    return -1;
}

void shortcut_open(int id) {
    if (id<0 || id>=count) return;
    char path[LINE];
    if (shortcut_path(id,path)) open_path(path);
}
