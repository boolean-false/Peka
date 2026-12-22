/* Личные программы, состав панели и клавиши. К диску обращаемся только при изменениях */
#include "workspace.h"
#include <sys/stat.h>

Preferences prefs;
static Preferences edit;
static int recording=-1;
static Favorite *target;
static char panel_file[]="C:/home/config/panel.ini",keys_file[]="C:/home/config/keys.ini",
            start_file[]="C:/home/config/startup.ini";
static const char *panel_keys[]={"pin1","pin2","clock","guide","icons","network","sound","time"};
static const char *key_names[]={"help","next","menu","close","terminal","files","launch","program"};
static const char *start_keys[]={"first","second","third","fourth"};

static int key_code(const char *text) {
    if (*text=='F' || *text=='f') {
        int f=atoi(text+1);
        if (f>=1 && f<=10 && strlen(text)==(f==10?3u:2u)) return D2_F1+f-1;
    }
    if (!strncasecmp(text,"Ctrl+",5) && text[5] && !text[6]) {
        int k=(text[5]|32)-'a'+1;
        if (k>0 && k<=26 && k!=8 && k!=9 && k!=13) return k;
    }
    return 0;
}

static void key_text(char *dst,int k) {
    if (k>=D2_F1 && k<=D2_F10) snprintf(dst,12,"F%d",k-D2_F1+1);
    else if (k>0 && k<=26) snprintf(dst,12,"Ctrl+%c",'A'+k-1);
    else *dst=0;
}

static void describe(Favorite *item,const char *path) {
    item->icon=ICON_PROGRAM;
    item->available=0;
    strcpy(item->path,path);
    if (!*path) { *item->title=0; return; }
    if (!system_drive && (item->path[0]|32)=='c' && item->path[1]==':') item->path[0]='A';
    path=item->path;
    snprintf(item->title,sizeof(item->title),"%s",leaf(path));
    if (*path=='@') {
        static const char *names[]={"@files","@terminal","@settings","@trash","@programs","@tasks"};
        static const char *titles[]={"Файлы","Терминал","Настройки","Корзина","Программы","Задачи"};
        static const int icons[]={ICON_FOLDER,ICON_TERM,ICON_SETTINGS,ICON_TRASH,ICON_APPS,ICON_JOBS};
        for (int i=0;i<6;i++) if (!strcasecmp(names[i],path)) {
            item->icon=icons[i];
            item->available=1;
            strcpy(item->title,titles[i]);
            break;
        }
        return;
    }
    if (path[1]!=':' || (path[2]!='\\' && path[2]!='/') || in_trash(path)) return;
    struct stat s;
    if (stat(path,&s)) return;
    char exe[LINE];
    if (s.st_mode&0040000) {
        if (package_main(path,exe)) path=exe;
        else {
            item->available=1;
            item->icon=ICON_FOLDER;
            return;
        }
    }
    if (!has_extension(path,"d2") && !d2_lua_path(path)) return;
    item->icon=package_icon(path,item->title);
    item->available=1;
}

static void panel_option(const char *key,const char *value) {
    Favorite *list[]={prefs.pin,prefs.pin+1,&prefs.clock,&prefs.guide};
    for (int i=0;i<4;i++) if (!strcasecmp(key,panel_keys[i])) describe(list[i],value);
    for (int i=0;i<PANEL_FLAGS;i++)
        if (!strcasecmp(key,panel_keys[i+4])) prefs.show[i]=!strcmp(value,"1");
}

static void key_option(const char *key,const char *value) {
    if (!strcasecmp(key,"program")) describe(&prefs.launch,value);
    for (int i=0;i<HOTKEYS;i++)
        if (!strcasecmp(key,key_names[i])) prefs.key[i]=key_code(value);
}

static void startup_option(const char *key,const char *value) {
    for (int i=0;i<4;i++) if (!strcasecmp(key,start_keys[i])) describe(prefs.start+i,value);
}

void read_preferences(void) {
    memset(&prefs,0,sizeof(prefs));
    prefs.show[SHOW_TIME]=prefs.show[SHOW_NETWORK]=prefs.show[SHOW_SOUND]=1;
    prefs.key[HELP_KEY]=D2_F1;
    prefs.key[SWITCH_KEY]=D2_F6;
    prefs.key[MENU_KEY]=D2_F10;
    prefs.key[CLOSE_KEY]=23;
    panel_file[0]=keys_file[0]=start_file[0]=system_drive?'C':'A';
    ini_load(panel_file,panel_option);
    ini_load(keys_file,key_option);
    ini_load(start_file,startup_option);
    for (int i=1;i<HOTKEYS;i++)
        for (int j=0;j<i;j++) if (prefs.key[i]==prefs.key[j]) prefs.key[i]=0;
    refresh_menu();
    read_rules();
}

void run_startup(void) {
    for (int i=0;i<4;i++) {
        const Favorite *item=prefs.start+i;
        if (!item->available) continue;
        const char *path=item->path;
        if (*path!='@') {
            char exe[LINE];
            struct stat s;
            if (stat(path,&s)) continue;
            if (s.st_mode&0040000) {
                if (!package_main(path,exe)) { open_folder(path); continue; }
                path=exe;
            }
            d2_app meta;
            if (!d2_app_info(path,&meta) || meta.kind!=D2_WINDOW) continue;
        }
        open_program(path);
    }
}

/* Избранное может измениться при установке и удалении между открытиями меню */
void update_favorites(void) {
    Favorite *list[]={prefs.pin,prefs.pin+1,&prefs.clock,&prefs.guide};
    for (int i=0;i<4;i++) if (*list[i]->path) {
        char path[LINE];
        strcpy(path,list[i]->path);
        describe(list[i],path);
    }
    refresh_menu();
}

void edit_preferences(void) {
    edit=prefs;
    recording=-1;
}

int save_preferences(void) {
    int rc=0;
    if (strcmp(edit.pin[0].path,prefs.pin[0].path) || strcmp(edit.pin[1].path,prefs.pin[1].path) ||
        memcmp(edit.show,prefs.show,sizeof(edit.show))) {
        const char *keys[]={"pin1","pin2","icons","network","sound","time"};
        const char *values[]={edit.pin[0].path,edit.pin[1].path,NULL,NULL,NULL,NULL};
        for (int i=0;i<PANEL_FLAGS;i++) values[i+2]=edit.show[i]?"1":"0";
        rc=ini_merge(panel_file,keys,values,6);
        if (rc) return rc;
    }
    if (memcmp(edit.key,prefs.key,sizeof(edit.key)) || strcmp(edit.launch.path,prefs.launch.path)) {
        char names[HOTKEYS][12];
        const char *values[HOTKEYS+1];
        for (int i=0;i<HOTKEYS;i++) {
            key_text(names[i],edit.key[i]);
            values[i]=names[i];
        }
        values[HOTKEYS]=edit.launch.path;
        rc=ini_merge(keys_file,key_names,values,HOTKEYS+1);
        if (rc) return rc;
    }
    if (memcmp(edit.start,prefs.start,sizeof(edit.start))) {
        const char *values[4];
        for (int i=0;i<4;i++) values[i]=edit.start[i].path;
        rc=ini_merge(start_file,start_keys,values,4);
    }
    return rc;
}

static void picked(const char *path) {
    if (!target || !path || !*path) return;
    Favorite next;
    memset(&next,0,sizeof(next));
    describe(&next,path);
    if (!next.available) { message("Выберите программу"); return; }
    if (target!=&edit.launch && target!=edit.pin && target!=edit.pin+1) {
        d2_app meta;
        if (!d2_app_info(path,&meta) || meta.kind!=D2_WINDOW) {
            message("Для автозапуска нужна оконная программа");
            return;
        }
    }
    *target=next;
}

static void choose(Favorite *item) {
    target=item;
    choose_program("Выбрать программу",item->available && *item->path!='@'?item->path:
                system_drive?"C:/apps/":"A:/apps/",picked);
}

static void program_row(int x,int y,const Favorite *p,int w) {
    tile(x,y,w,26,FACE,2);
    if (*p->path) {
        icon(x+7,y+5,p->icon,1);
        label(x+31,y+5,p->title,p->available?INK:22,w-62,0);
        rect(x+w-26,y+5,1,16,EDGE);
        line(x+w-17,y+9,x+w-9,y+17,SLATE);
        line(x+w-17,y+17,x+w-9,y+9,SLATE);
    } else label(x+9,y+5,"+  Выбрать программу",SEA,w-12,0);
}

static void toggle(int x,int y,int yes,const char *name) {
    box(x,y+1,14,14,yes?SEA:CANVAS,yes?SEA:EDGE);
    if (yes) {
        line(x+3,y+8,x+6,y+11,LIGHT);
        line(x+6,y+11,x+11,y+5,LIGHT);
    }
    label(x+22,y,name,INK,261,0);
}

/* На экране одна свободная строка. В профиле при этом возможны пропуски */
static Favorite *startup_row(int row) {
    Favorite *empty=NULL;
    for (int i=0;i<4;i++) {
        if (*edit.start[i].path) {
            if (!row--) return edit.start+i;
        } else if (!empty) empty=edit.start+i;
    }
    return row==0?empty:NULL;
}

void draw_preferences(int page,int x,int y) {
    if (page==PANEL_PAGE) {
        label(x,y,"В меню PekOS",INK,280,1);
        for (int i=0;i<2;i++) program_row(x,y+25+i*30,edit.pin+i,306);
        rect(x,y+95,306,1,FAINT);
        label(x,y+109,"На панели",INK,304,1);
        toggle(x,y+137,edit.show[ICONS_ONLY],"Только значки окон");
        toggle(x,y+170,edit.show[SHOW_NETWORK],"Сеть");
        toggle(x+99,y+170,edit.show[SHOW_SOUND],"Звук");
        toggle(x+201,y+170,edit.show[SHOW_TIME],"Часы");
    } else if (page==KEYS_PAGE) {
        static const char *actions[]={"Гайд","Следующее окно","Меню PekOS","Закрыть окно","Терминал","Файлы"};
        for (int i=0;i<HOTKEYS;i++) {
            int t=y+i*28+(i==LAUNCH_KEY?8:0);
            if (i==LAUNCH_KEY) {
                rect(x,t-9,306,1,FAINT);
                program_row(x,t-4,&edit.launch,196);
            } else label(x,t,actions[i],INK,198,0);
            char text[12];
            key_text(text,edit.key[i]);
            button(x+207,t-2,99,i==recording?"Нажмите…":*text?text:"-",i==recording);
        }
    } else {
        label(x,y,"Открывать при входе",INK,306,1);
        for (int i=0;i<4;i++) {
            Favorite *item=startup_row(i);
            if (item) program_row(x,y+29+i*32,item,306);
        }
        rect(x,y+166,306,1,FAINT);
        button(x,y+181,154,"Правила окон",0);
        button(x+162,y+181,144,"Папка профиля",0);
    }
}

static void change_row(Favorite *item,int remove) {
    if (remove && *item->path) memset(item,0,sizeof(*item));
    else choose(item);
}

void press_preferences(int page,int x,int y) {
    if (page==PANEL_PAGE) {
        for (int i=0;i<2;i++)
            if (inside(x,y,0,25+i*30,306,26)) change_row(edit.pin+i,x>=280);
        if (inside(x,y,0,134,193,23)) edit.show[ICONS_ONLY]^=1;
        if (inside(x,y,0,165,306,26)) edit.show[x<99?SHOW_NETWORK:x<201?SHOW_SOUND:SHOW_TIME]^=1;
    } else if (page==KEYS_PAGE) {
        if (inside(x,y,0,172,196,26)) {
            change_row(&edit.launch,x>=170);
            if (!*edit.launch.path) edit.key[LAUNCH_KEY]=0;
        }
        for (int i=0;i<HOTKEYS;i++) if (inside(x,y,207,i*28+(i==LAUNCH_KEY?8:0)-2,99,21)) recording=i;
    } else {
        for (int i=0;i<4;i++) if (inside(x,y,0,29+i*32,306,26)) {
            Favorite *item=startup_row(i);
            if (item) change_row(item,x>=280);
            return;
        }
        if (inside(x,y,0,181,154,21)) open_path(system_drive?"C:/home/config/windows.ini":"A:/home/config/windows.ini");
        if (inside(x,y,162,181,144,21)) open_folder(system_drive?"C:/home/config":"A:/home/config");
    }
}

void stop_binding(void) { recording=-1; }

int bind_key(int k) {
    if (recording<0) return 0;
    int index=recording;
    recording=-1;
    if (k==27) return 1;
    if (k==8 || k==D2_DELETE) k=0;
    else if (!((k>=D2_F1 && k<=D2_F10) || (k>=1 && k<=26 && k!=9 && k!=13))) {
        message("Выберите F1-F10 или Ctrl и букву");
        return 1;
    }
    for (int i=0;i<HOTKEYS;i++) if (k && i!=index && edit.key[i]==k) {
        message("Клавиша уже занята");
        return 1;
    }
    if (k && index==LAUNCH_KEY && !*edit.launch.path) {
        message("Сначала выберите программу");
        return 1;
    }
    edit.key[index]=k;
    dirty=1;
    return 1;
}
