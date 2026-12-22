/* Каталог строится из содержимого диска при открытии и по F5 */
#include "ui.h"

typedef struct {
    char name[FS_NAMES],title[56];
    int source,icon,kind,package;
} Program;
static Program *catalog;
static int count,index_app,offset,capacity,stale;
static char removing[LINE];
static unsigned generation,last_key;
static int prefix[56],letters;
static const char *folders[]={"apps","games"};

static void folder(char *dst,int id) {
    snprintf(dst,LINE,"%c:/%s",system_drive?'C':'A',folders[id]);
}

void programs_changed(void) { stale=1; }

static int lower(int ch);

static int compare(const char *a,const char *b) {
    while (*a && *b) {
        int diff=lower(utf8_get(&a))-lower(utf8_get(&b));
        if (diff) return diff;
    }
    return !!*a-!!*b;
}

static void refresh_list(int cols,int rows) {
    Program selected={0};
    if (count) selected=catalog[index_app];
    int was=index_app;
    count=index_app=stale=letters=0;
    for (int i=0;i<2;i++) {
        char dir[LINE],full[LINE];
        folder(dir,i);
        int next=0;
        d2_dirent e;
        while ((next=d2_next(dir,next,&e))>0) {
            if (join_path(full,dir,e.name)) continue;
            if (e.type==FS_DIR) {
                char path[LINE];
                strcpy(path,full);
                if (!package_main(path,full)) continue;
            } else if (!has_extension(e.name,"d2")) continue;
            d2_app meta;
            int described=d2_app_info(full,&meta);
            if (described && meta.kind==D2_TOOL) continue;
            if (count==capacity) {
                int n=capacity?capacity*2:16;
                Program *data=realloc(catalog,n*sizeof(Program));
                if (!data) { error_box(-12); return; }
                catalog=data;
                capacity=n;
            }
            Program *app=&catalog[count++];
            strcpy(app->name,e.name);
            app->package=e.type==FS_DIR;
            strcpy(app->title,described?meta.title:e.name);
            app->source=i;
            app->icon=described?app_icon(meta.icon):i==1?ICON_JOY:ICON_PROGRAM;
            app->icon=program_icon(full,app->icon,app->title);
            app->kind=described?meta.kind:i==1?D2_FULLSCREEN:D2_CONSOLE;
            Program added=*app;
            while (app>catalog && compare(added.title,(app-1)->title)<0) {
                *app=*(app-1);
                app--;
            }
            *app=added;
        }
    }
    index_app=count?min(was,count-1):0;
    for (int i=0;i<count;i++) {
        if (catalog[i].source==selected.source && !strcasecmp(catalog[i].name,selected.name)) {
            index_app=i;
            break;
        }
    }
    offset=clamp(offset,0,max(0,(count+cols-1)/cols-rows));
    if (index_app/cols<offset || index_app/cols>=offset+rows) offset=max(0,index_app/cols-rows+1);
}

static int program_path(char *path) {
    if (!count || index_app>=count) return 0;
    char dir[LINE];
    int src=catalog[index_app].source;
    folder(dir,src);
    return !join_path(path,dir,catalog[index_app].name);
}

static void launch(void) {
    char path[LINE];
    if (program_path(path)) open_path(path);
}

static void uninstall(const char *unused) {
    (void)unused;
    d2_drive disk;
    int rc=d2_disk_info(C,&disk);
    if (!rc) rc=disk.generation==generation?trash_put(removing):FS_CHANGED;
    if (rc) error_box(rc);
    folder_changed();
}

static void remove_app(void) {
    d2_drive disk;
    if (!system_drive || !program_path(removing) || d2_disk_info(C,&disk)) return;
    generation=disk.generation;
    char s[192];
    snprintf(s,sizeof(s),"Переместить \"%s\" в корзину?\nЛичные настройки сохранятся.",catalog[index_app].title);
    confirm(s,"В корзину",uninstall);
}

static void shortcut(void) {
    char path[LINE];
    if (!program_path(path)) return;
    int rc=create_shortcut(path,NULL,-1,-1);
    if (rc) error_box(rc);
}

static int lower(int ch) {
    if ((ch>='A' && ch<='Z') || (ch>=0x410 && ch<=0x42f)) return ch+32;
    return ch==0x401?0x451:ch;
}

static int starts_with(const char *text) {
    for (int i=0;i<letters;i++) if (!*text || lower(utf8_get(&text))!=prefix[i]) return 0;
    return 1;
}

static void type_name(int key) {
    if (now-last_key>900 || letters==56) letters=0;
    last_key=now;
    prefix[letters++]=lower(key);
    for (;;) {
        int start=letters==1?index_app+1:index_app;
        for (int i=0;i<count;i++) {
            int k=(start+i)%count;
            if (starts_with(catalog[k].title) || starts_with(catalog[k].name)) {
                index_app=k;
                return;
            }
        }
        if (letters==1) return;
        prefix[0]=lower(key);
        letters=1;
    }
}

static int position(int key,int current,int rows,int count) {
    if (!count || key==D2_HOME) return 0;
    if (key==D2_END) return count-1;
    if (key==D2_UP_ARROW) current--;
    if (key==D2_DOWN_ARROW) current++;
    if (key==D2_PAGE_UP) current-=rows;
    if (key==D2_PAGE_DOWN) current+=rows;
    return clamp(current,0,count-1);
}

static int scroll(int index,int rows,int offset) {
    if (index<offset) return index;
    if (index>=offset+rows) return index-rows+1;
    return offset;
}

static void bar(int x,int y,int h,int total,int rows,int first) {
    if (total<=rows) return;
    int size=max(8,h*rows/total);
    rect(x,y,4,h,3);
    rect(x,y+(h-size)*first/(total-rows),4,size,SHADE);
}

void programs(Window *v,int op,int a,int b) {
    int w=v->w,h=v->h,x=v->x,y=v->y,cols=(w-154)/98,rows=(h-110)/69;
    int cell=(w-156)/cols,left=145;
    if (op==OPEN || (op==TICK && stale && !v->hidden)) { refresh_list(cols,rows); dirty=1; }
    if (op==CLOSE) { free(catalog); catalog=NULL; count=index_app=offset=capacity=letters=0; }
    if (op==PRESS || op==FOCUS || (op==KEY && (a<=32 || a>0x10ffff))) letters=0;
    if (program_center(v,op,a,b)) return;
    if (op==DRAW) {
        char text[LINE];
        snprintf(text,sizeof(text),"Установлено   %d",count);
        label(x+149,y+39,text,SLATE,w-276,0);
        label(x+w-120,y+39,"Папка apps",SEA,108,0);
        for (int i=0;i<rows*cols && i+offset*cols<count;i++) {
            int k=i+offset*cols,cx=x+left+i%cols*cell,cy=y+66+i/cols*69;
            if (k==index_app) tile(cx,cy,cell-1,65,TINT,4);
            icon(cx+cell/2-16,cy+6,catalog[k].icon,0);
            short_name(text,catalog[k].title,cell-3);
            middle(cx+cell/2,cy+43,text,INK,cell-3);
        }
        if (!count) middle(x+135+(w-135)/2,y+h/2,"В каталоге пока пусто",SLATE,w-155);
        bar(x+w-8,y+65,h-120,(count+cols-1)/cols,rows,offset);
        rect(x+149,y+h-47,w-164,1,FAINT);
        if (count) {
            button(x+149,y+h-34,96,"На стол",0);
            button(x+254,y+h-34,95,"Удалить",0);
            button(x+w-126,y+h-34,110,"Открыть",1);
        }
        draw_package_dialog(v);
    } else if (op==KEY) {
        if (a==27) close_window(v);
        else if (a==D2_F5) refresh_list(cols,rows);
        else if (a==13) launch();
        else if (a==D2_DELETE) remove_app();
        else if (a==4) shortcut();
        else if (count) {
            if (a>32 && a<=0x10ffff) type_name(a);
            else if (a==D2_RIGHT_ARROW || a==D2_LEFT_ARROW)
                index_app=clamp(index_app+(a==D2_RIGHT_ARROW?1:-1),0,count-1);
            else if (a==D2_DOWN_ARROW) index_app=min(index_app+cols,count-1);
            else if (a==D2_UP_ARROW) index_app=max(index_app-cols,0);
            else index_app=position(a,index_app,rows*cols,count);
            offset=scroll(index_app/cols,rows,offset);
        }
    } else if (op==WHEEL || op==RESIZE) {
        if (op==RESIZE) offset=scroll(index_app/cols,rows,offset);
        offset=clamp(offset-(op==WHEEL?a:0),0,max(0,(count+cols-1)/cols-rows));
    } else if (op==PRESS || op==DOUBLE) {
        if (inside(a,b,w-120,33,108,25)) open_folder(system_drive?"C:/apps":"A:/apps");
        else if (inside(a,b,149,h-34,96,21)) shortcut();
        else if (inside(a,b,254,h-34,95,21)) remove_app();
        else if (inside(a,b,w-126,h-34,110,21)) launch();
        else if (inside(a,b,left,66,cell*cols,rows*69)) {
            int i=(offset+(b-66)/69)*cols+(a-left)/cell;
            if (i>=count) return;
            if (op==DOUBLE && i==index_app) launch();
            else {
                index_app=i;
                char path[LINE];
                Program *p=catalog+i;
                if (program_path(path)) program_drag(path,p->package,p->icon,p->title,x+a,y+b,
                    x+left+i%cols*cell+cell/2,y+72+(b-66)/69*69);
            }
        }
    }
}

static d2_job list[D2_TASKS],to_stop;
static int total,first,selection;
static unsigned last_refresh,available,memory,rates[D2_TASKS],active[D2_TASKS];

static Window *application(unsigned pid) {
    for (int i=0;i<WINDOWS;i++) {
        Window *v=windows+i;
        if (v->used && v->type==CLIENT && (unsigned)v->pid==pid) return v;
    }
    return NULL;
}

static int stalled(int i) {
    return application(list[i].pid) && ((now-active[i])&0x7fffffffu)>3000;
}

static void read_jobs(void) {
    int n=0;
    unsigned current=selection<total?list[selection].instance:0;
    unsigned elapsed=(now-last_refresh)&0x7fffffffu;
    for (int i=1;i<=D2_TASKS;i++) {
        d2_job j;
        if (d2_job_info(i,&j)) continue;
        const d2_job *old=list+n;
        int same=n<total && j.instance==old->instance;
        unsigned rate=0;
        if (same && elapsed && elapsed<=3000 && j.steps_hi==old->steps_hi+(j.steps<old->steps))
            rate=(j.steps-old->steps)/elapsed;
        if (!same || old->polls!=j.polls || elapsed>3000) active[n]=now;
        if (!same || j.waiting!=old->waiting || rates[n]!=rate || stalled(n) ||
            (application(j.pid) && ((now-active[n])&0x7fffffffu)>=2250)) dirty=1;
        if (current==j.instance) selection=n;
        rates[n]=rate;
        list[n++]=j;
    }
    int bytes=d2_request(D2_MEMORY,0,0,0,NULL,0,0);
    unsigned kb=bytes>0?bytes/1024:0;
    if (n!=total || available!=kb) dirty=1;
    available=kb;
    total=n;
    if (selection>=n) selection=0;
    if (first>=n) first=0;
    last_refresh=now;
}

static void terminate(const char *unused) {
    (void)unused;
    int rc=d2_request(D2_STOP,to_stop.pid,to_stop.instance,0,NULL,0,0);
    if (rc==FS_CHANGED || rc==FS_MISSING) message("Программа уже завершилась");
    else if (rc<0) error_box(rc);
    else {
        Window *v=application(to_stop.pid);
        if (v) { v->pid=0; close_window(v); }
    }
    read_jobs();
}

static void inspect(int force) {
    if (!total) return;
    d2_job *j=list+selection;
    if (!j->background) { message("Это системный процесс PekOS"); return; }
    Window *v=application(j->pid);
    if (!force) {
        if (!v) { message("У процесса нет окна"); return; }
        activate(v);
        request_close(v);
        return;
    }
    to_stop=*j;
    char text[192];
    snprintf(text,sizeof(text),"Завершить %s?\nНесохранённые изменения пропадут.",j->name);
    confirm(text,"Завершить",terminate);
}

void jobs(Window *v,int op,int a,int b) {
    int w=v->w,h=v->h,x=v->x,y=v->y,rows=max(1,(h-143)/24);
    if (op==OPEN) {
        first=selection=total=0;
        d2_device d;
        for (int i=0;!d2_request(D2_ENUM,i,0,0,&d,0,sizeof(d));i++)
            if (d.kind==D2_DEV_RAM) memory=d.value/1024;
        read_jobs();
    } else if (op==TICK && !v->hidden && ((now-last_refresh)&0x7fffffffu)>=750) read_jobs();
    else if (op==DRAW) {
        label(x+15,y+33,"Программа",SLATE,w-256,0);
        label(x+w-243,y+33,"Состояние",SLATE,124,0);
        label(x+w-91,y+33,"Память",SLATE,75,0);
        rect(x+10,y+55,w-20,rows*24+5,CANVAS);
        char s[120];
        for (int i=0;i<rows && first+i<total;i++) {
            int k=first+i,t=y+58+i*24;
            d2_job *j=list+k;
            Window *app=application(j->pid);
            if (k==selection) tile(x+16,t,w-32,23,TINT,2);
            icon(x+23,t+4,app?app->icon:ICON_TERM,1);
            label(x+47,t+4,app?app->title:j->name,INK,w-300,0);
            int hung=stalled(k);
            label(x+w-243,t+4,hung?"Нет ответа":j->waiting?"Ожидание":app?"Работает":j->background?"Фон":"Система",hung?22:INK,140,0);
            if (j->ram && !(j->ram%1048576)) snprintf(s,sizeof(s),"%u МиБ",j->ram/1048576);
            else snprintf(s,sizeof(s),"%u КиБ",j->ram/1024);
            label(x+w-94,t+4,s,INK,81,0);
        }
        bar(x+w-14,y+57,rows*24,total,rows,first);
        snprintf(s,sizeof(s),"Свободно %u из %u МиБ",available/1024,memory/1024);
        label(x+15,y+h-81,s,SLATE,191,0);
        tile(x+210,y+h-77,w-224,8,FAINT,3);
        if (memory>available) tile(x+210,y+h-77,(w-224)*(memory-available)/memory,8,SEA,3);
        if (total) {
            snprintf(s,sizeof(s),"PID %u     %u тыс. оп/с",list[selection].pid,rates[selection]);
            label(x+15,y+h-60,s,SLATE,w-35,0);
        }
        button(x+w-294,y+h-40,94,"Закрыть",0);
        button(x+w-193,y+h-40,179,"Завершить принудительно",0);
    } else if (op==WHEEL) first=clamp(first-3*a,0,max(0,total-rows));
    else if (op==RESIZE) first=clamp(first,0,max(0,total-rows));
    else if (op==KEY) {
        if (a==27) close_window(v);
        else if (a==D2_DELETE || a==13) inspect(a==D2_DELETE);
        else {
            selection=position(a,selection,rows,total);
            first=scroll(selection,rows,first);
        }
    } else if (op==PRESS || op==DOUBLE) {
        if (inside(a,b,w-294,h-40,94,21)) inspect(0);
        else if (inside(a,b,w-193,h-40,179,21)) inspect(1);
        else if (inside(a,b,10,58,w-20,rows*24) && first+(b-58)/24<total)
            selection=first+(b-58)/24;
    }
}
