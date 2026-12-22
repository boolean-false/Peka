/* Сеть, проверка и запись принадлежат update.d2. Окно получает только описания и ход работы */
#include "ui.h"
#include "../os/update.h"

enum { MINE, BROWSE, UPDATES, SOURCES };
enum { IDLE, ADDRESS, TRUST, CONTENTS, DETAILS, WORKING, RESULT };
enum { MAX_ITEMS=32*49 };
static UpdateInfo *items[MAX_ITEMS],*shown[MAX_ITEMS],state;
static int page,dialog,total,count,chosen,first,loaded,loading,editing,batch;
static int pending=-1;
static char *members[FS_SLOTS];
static int file_count,file_offset;
static Field search,address;
static char report[160],selected_id[APP_ID],selected_url[APP_URL];
static int selected_page;

static int lower(int ch) {
    if ((ch>='A' && ch<='Z') || (ch>=0x410 && ch<=0x42f)) return ch+32;
    return ch==0x401?0x451:ch;
}

static int contains(const char *s,const char *pattern) {
    while (*s) {
        const char *a=s,*b=pattern;
        while (*a && *b && lower(utf8_get(&a))==lower(utf8_get(&b))) {
            if (!*b) return 1;
        }
        utf8_get(&s);
    }
    return 0;
}

static int upgrade(const UpdateInfo *app) {
    return app->installed && bundle_version(app->version)>bundle_version(app->current);
}

static int rows(Window *v) {
    if (page==SOURCES) return (v->h-113)/55;
    return (v->h-(page==BROWSE?194:208))/31;
}

static void filter(void) {
    first=chosen=count=0;
    for (int i=0;i<total;i++) {
        UpdateInfo *u=items[i];
        if ((u->stage==UP_SOURCE)!=(page==SOURCES)) continue;
        if (page==UPDATES && !upgrade(u)) continue;
        if (page==BROWSE && *search.value && !contains(u->title,search.value) &&
            !contains(u->author,search.value) && !contains(u->id,search.value)) continue;
        int pos=count++;
        if (page!=SOURCES) {
            while (pos && strcasecmp(u->title,shown[pos-1]->title)<0) {
                shown[pos]=shown[pos-1];
                pos--;
            }
        }
        shown[pos]=u;
    }
}

static void clear_items(void) {
    for (int i=0;i<total;i++) free(items[i]);
    total=count=first=chosen=loaded=0;
    report[0]=0;
}

static void clear_files(void) {
    for (int i=0;i<file_count;i++) free(members[i]);
    file_count=file_offset=0;
}

static void cancel(Window *v) {
    if (v->pid) {
        int action=UP_CANCEL;
        if (state.stage==UP_INSTALL || d2_post(v->pid,&action,sizeof(action)))
            d2_request(D2_STOP,v->pid,0,D2_LINK,NULL,0,0);
        v->pid=0;
    }
    if (loading) clear_items();
    clear_files();
    dialog=loading=batch=0;
    pending=-1;
    dirty=1;
}

static int request(Window *v,const char *cmd,const char *arg) {
    if (!system_drive || v->pid) { error_box(v->pid?FS_BUSY:FS_RO); return 0; }
    char line[LINE];
    if (snprintf(line,LINE,"--gui %s%s%s",cmd,*arg?" ":"",arg)>=LINE) { error_box(FS_LONG); return 0; }
    int pid=d2_start_linked("C:/bin/update.d2",line);
    if (pid<=0) { error_box(pid); return 0; }
    v->pid=pid;
    memset(&state,0,sizeof(state));
    state.stage=UP_CHECK;
    dialog=WORKING;
    editing=0;
    dirty=1;
    return 1;
}

static void load_list(Window *v,int online) {
    if (!request(v,online?"--catalog":"--cache","")) return;
    selected_page=page;
    *selected_url=*selected_id=0;
    if (count) {
        strcpy(selected_id,shown[chosen]->id);
        strcpy(selected_url,shown[chosen]->url);
    }
    clear_items();
    loading=online?2:1;
    dialog=IDLE;
}

static void cancel_list(Window *v) {
    int refresh=loading==2;
    cancel(v);
    if (refresh && page!=MINE) load_list(v,0);
}

void install_package(const char *path) {
    if (!has_extension(path,"pek")) { message("Выберите пакет .pek"); return; }
    Window *v=open_window(APPS);
    if (!v) return;
    if (loading) cancel(v);
    if (v->pid || dialog) { error_box(FS_BUSY); return; }
    request(v,"--install",path);
}

static void pick(Window *v,int i) {
    UpdateInfo *u=shown[i];
    if (*u->reason) { message(u->reason); return; }
    if (u->installed && !upgrade(u)) {
        char path[LINE];
        snprintf(path,sizeof(path),"C:/apps/%s",u->folder);
        open_path(path);
        return;
    }
    char arg[LINE];
    if (snprintf(arg,sizeof(arg),"%s %s %s",u->id,u->version,u->url)>=(int)sizeof(arg)) {
        error_box(FS_LONG);
        return;
    }
    if (request(v,"--pick",arg)) pending=i;
}

static void next_app(Window *v) {
    while (batch<=count) {
        int i=batch++-1;
        if (upgrade(shown[i]) && !*shown[i]->reason) {
            pick(v,i);
            if (v->pid) return;
            break;
        }
    }
    batch=0;
    load_list(v,0);
}

static void all_confirmed(const char *unused) {
    (void)unused;
    Window *v=find_window(APPS);
    if (v && !v->pid && page==UPDATES) { batch=1; next_app(v); }
}

static int send(Window *v,int action) {
    if (!d2_post(v->pid,&action,sizeof(action))) return 1;
    cancel(v);
    message("Нет ответа от программы обновления");
    return 0;
}

static void poll(Window *v) {
    UpdateInfo msg;
    int n=d2_receive(v->pid,&msg,sizeof(msg));
    if (!n) return;
    if (n!=sizeof(msg) || msg.stage<UP_CHECK || msg.stage>UP_SAVED || !msg.app) {
        cancel(v);
        message("Программа обновления остановлена");
        return;
    }
    if (msg.stage==UP_SOURCE || msg.stage==UP_ITEM) {
        if (total==MAX_ITEMS || !(items[total]=malloc(sizeof(msg)))) {
            int reason=total==MAX_ITEMS?FS_APP_LIMIT:-12;
            cancel(v);
            error_box(reason);
            return;
        }
        *items[total++]=msg;
        return;
    }
    if (msg.stage==UP_FILE) {
        if (file_count==FS_SLOTS || !(members[file_count]=malloc(strlen(msg.file)+1))) {
            int full=file_count==FS_SLOTS;
            cancel(v);
            if (full) message("В пакете слишком много файлов");
            else error_box(-12);
            return;
        }
        strcpy(members[file_count++],msg.file);
        return;
    }
    state=msg;
    dirty=1;
    if (msg.stage==UP_INSTALL) {
        if (send(v,UP_ACK)) dialog=WORKING;
    } else if (msg.stage==UP_AVAILABLE) {
        if (pending<0) { dialog=CONTENTS; return; }
        UpdateInfo *picked=shown[pending];
        if (strcmp(msg.id,picked->id) || strcmp(msg.version,picked->version) ||
            strcmp(msg.key,picked->key) || strcmp(msg.url,picked->url) || msg.size!=picked->size) {
            cancel(v);
            message("Выпуск изменился. Обновите каталог");
        } else if (send(v,UP_ACCEPT)) dialog=WORKING;
    } else if (msg.stage==UP_TRUST) dialog=TRUST;
    else if (msg.stage==UP_CHECK || msg.stage==UP_ASK || msg.stage==UP_DOWNLOAD || msg.stage==UP_VERIFY) {
        dialog=loading && msg.stage!=UP_ASK?IDLE:WORKING;
    } else {
        if (!send(v,UP_ACK)) return;
        v->pid=0;
        pending=-1;
        clear_files();
        dialog=loading=0;
        if (msg.stage==UP_LIST) {
            loaded=1;
            strcpy(report,msg.reason);
            filter();
            if (page==selected_page && *selected_url) for (int i=0;i<count;i++) {
                if (!strcmp(shown[i]->url,selected_url) && !strcmp(shown[i]->id,selected_id)) {
                    chosen=i;
                    first=max(0,chosen-rows(v)+1);
                    break;
                }
            }
        } else if (msg.stage==UP_DONE || msg.stage==UP_SAVED) {
            if (msg.stage==UP_DONE) folder_changed();
            loaded=0;
            if (batch) next_app(v);
            else if (page!=MINE) load_list(v,0);
            else dialog=RESULT;
        } else {
            batch=0;
            dialog=RESULT;
        }
    }
}

static int glyph(const UpdateInfo *u) {
    static const char *keys[]={"program","calc","clock","edit","paint","image","sound","term","joy","help","settings"};
    if (!strcmp(u->id,"peka.dev") || !strcmp(u->icon,"code")) return ICON_CODE;
    for (int i=0;i<D2_APP_ICONS;i++) if (!strcmp(keys[i],u->icon)) return app_icon(i);
    return ICON_PROGRAM;
}

static void measure(char *buf,unsigned bytes) {
    if (bytes<1048576) snprintf(buf,32,"%u КиБ",(bytes+1023)/1024);
    else {
        unsigned n=(bytes*10+524288)/1048576;
        snprintf(buf,32,"%u,%u МиБ",n/10,n%10);
    }
}

static void wrap(int x,int y,const char *s,int width,int lines,int color) {
    while (*s && lines-->0) {
        const char *p=s,*space=NULL;
        char line[LINE];
        while (*p) {
            const char *next=p;
            utf8_get(&next);
            if (next-s>=LINE) break;
            memcpy(line,s,next-s);
            line[next-s]=0;
            if (text_width(line)>width) break;
            if (*p==' ') space=p;
            p=next;
        }
        if (*p && space && space!=s) p=space;
        if (p==s) break;
        memcpy(line,s,p-s);
        line[p-s]=0;
        label(x,y,line,color,width,0);
        y+=17;
        s=p;
        while (*s==' ') s++;
    }
}

static void rail(Window *v) {
    int x=v->x,y=v->y,w=v->w,h=v->h;
    static const char *names[]={"Мои","Каталог","Обновления","Источники"};
    static const int icons[]={ICON_APPS,ICON_DOCS,ICON_DISK,ICON_NETWORK};
    for (int i=0;i<4;i++) {
        int t=y+36+i*30;
        if (page==i) tile(x+7,t,122,27,TINT,3);
        icon(x+14,t+5,icons[i],1);
        label(x+38,t+5,names[i],INK,88,0);
    }
    rect(x+15,y+h-81,106,1,EDGE);
    icon(x+14,y+h-66,ICON_DRIVE,1);
    label(x+38,y+h-66,"С диска",INK,94,0);
    icon(x+14,y+h-35,ICON_JOBS,1);
    label(x+38,y+h-35,"Задачи",INK,94,0);
    rect(x+135,y+25,1,h-27,EDGE);
    rect(x+136,y+25,w-137,h-27,CANVAS);
}

static void source_row(UpdateInfo *u,int x,int y,int w) {
    icon(x+5,y+9,u->trust==OFFICIAL?ICON_PC:ICON_NETWORK,1);
    label(x+30,y+7,u->author,INK,w-190,0);
    const char *kind=u->trust==OFFICIAL?"Официальный":u->trust==COMMUNITY?"Сообщество":"Личный";
    label(x+w-147,y+7,*u->reason?"Недоступен":kind,*u->reason?22:SEA,146,0);
    label(x+30,y+27,u->url+8,SLATE,w-33,0);
}

static void details(UpdateInfo *u,int l,int b,int w) {
    char buf[128];
    rect(l,b-116,w,1,EDGE);
    if (page==BROWSE) {
        label(l,b-102,u->title,INK,w-116,1);
        measure(buf,u->size);
        label(l+min(w-100,text_width(u->title)+55),b-102,buf,SLATE,94,0);
        wrap(l,b-79,*u->reason?u->reason:*u->description?u->description:u->notes,w,2,*u->reason?22:INK);
        label(l,b-31,u->source+8,SEA,w-135,0);
        button(l+w-126,b-34,126,!u->installed?"Установить":upgrade(u)?"Обновить":"Открыть",1);
    } else {
        snprintf(buf,sizeof(buf),"%s   %s",u->title,u->version);
        label(l,b-105,buf,INK,w,1);
        wrap(l,b-83,*u->reason?u->reason:u->notes,w,2,*u->reason?22:INK);
        label(l,b-48,u->author,SEA,w,0);
    }
}

static int top(void) { return page==BROWSE?74:71; }
static int step(void) { return page==SOURCES?55:31; }

static void draw_page(Window *v) {
    int l=v->x+149,y=v->y,w=v->w-165,b=y+v->h,n=rows(v);
    if (page==SOURCES) {
        label(l,y+41,"Источники программ",INK,w,1);
        rect(l,b-47,w,1,FAINT);
        if (count) {
            button(l,b-34,106,"Сведения",0);
            if (shown[chosen]->trust!=OFFICIAL) button(l+115,b-34,99,"Убрать",0);
        }
        button(l+w-110,b-34,110,"Добавить",1);
    } else if (page==BROWSE) {
        box(l,y+38,w-126,23,LIGHT,editing?SEA:EDGE);
        if (editing) input_draw(&search,l+7,y+42,w-142,INK,LIGHT);
        else label(l+9,y+42,*search.value?search.value:"Поиск",*search.value?INK:SLATE,w-145,0);
        button(l+w-110,y+39,110,loading?"Отмена":"Обновить",0);
    } else {
        label(l,y+41,"Программа",SLATE,w-225,0);
        label(l+w-219,y+41,"Сейчас",SLATE,74,0);
        label(l+w-144,y+41,"Новая",SLATE,72,0);
        label(l+w-69,y+41,"Размер",SLATE,73,0);
        rect(l,y+63,w,1,FAINT);
        button(l,b-34,112,loading?"Отмена":"Проверить",0);
        if (count) {
            if (count>1) button(l+w-254,b-34,135,"Обновить все",0);
            button(l+w-110,b-34,110,"Обновить",1);
        }
    }
    if (!count) {
        const char *empty=*report?report:page==BROWSE?(*search.value?"Ничего не найдено":"Обновите каталог"):
                          page==UPDATES?(total<=1?"Проверьте обновления":"Новых версий нет"):"Нет источников";
        middle(l+w/2,y+v->h/2,loading?"Получение списка...":empty,SLATE,w);
        return;
    }
    for (int i=0;i<n && first+i<count;i++) {
        int k=first+i,t=y+top()+i*step();
        UpdateInfo *u=shown[k];
        if (k==chosen) tile(l-3,t,w+6,step()-2,TINT,3);
        if (page==SOURCES) { source_row(u,l,t,w); continue; }
        icon(l+5,t+6,glyph(u),1);
        label(l+30,t+6,u->title,INK,w-(page==BROWSE?215:255),k==chosen);
        if (page==BROWSE) {
            label(l+w-181,t+6,u->author,SLATE,108,0);
            mono(l+w-64,t+6,u->version,INK,64,0);
        } else {
            mono(l+w-219,t+6,u->current,SLATE,71,0);
            mono(l+w-144,t+6,u->version,INK,70,0);
            char size[32];
            measure(size,u->size);
            label(l+w-69,t+6,size,INK,77,0);
        }
    }
    if (count>n) {
        int h=n*step()-2,len=max(8,h*n/count),x=l+w+8;
        rect(x,y+top(),3,h,FACE);
        tile(x,y+top()+first*(h-len)/(count-n),3,len,SHADE,1);
    }
    if (page!=SOURCES) details(shown[chosen],l,b,w);
}

enum { WIDTH=430 };

static int dialog_height(void) {
    if (dialog==ADDRESS || dialog==WORKING || dialog==RESULT) return 140;
    return 236;
}

static int primary_width(void) {
    return dialog==TRUST && state.local!=2?194:dialog==CONTENTS?122:98;
}

void draw_package_dialog(Window *v) {
    if (!dialog) return;
    int h=dialog_height(),x=v->x+(v->w-WIDTH)/2,y=v->y+(v->h-h)/2;
    int l=x+19,w=WIDTH-38,button_y=y+h-36;
    const char *caption="Программы",*primary="ОК";
    int back=0;
    panel(x,y,WIDTH,h,CANVAS);
    if (dialog==ADDRESS) {
        caption="Добавить источник";
        primary="Далее";
        back=1;
        label(l,y+43,"Адрес каталога или index.bin",SLATE,w,0);
        box(x+18,y+65,WIDTH-36,22,LIGHT,SEA);
        input_draw(&address,x+25,y+68,WIDTH-52,INK,LIGHT);
    } else if (dialog==CONTENTS) {
        caption="Установка с диска";
        back=1;
        primary=state.installed?"Обновить":"Установить";
        char text[128],size[32];
        icon(x+20,y+45,glyph(&state),0);
        snprintf(text,sizeof(text),"%s   %s",state.title,state.version);
        label(x+67,y+42,text,INK,WIDTH-85,1);
        label(x+67,y+63,state.source,SEA,WIDTH-85,0);
        rect(l,y+92,w,1,FAINT);
        for (int i=0;i<3 && file_offset+i<file_count;i++) {
            const char *name=members[file_offset+i];
            icon(x+21,y+102+i*20,has_extension(name,"d2")?ICON_PROGRAM:ICON_TEXT,1);
            label(x+47,y+102+i*20,name,INK,w-36,0);
        }
        if (file_count>3) {
            int length=max(6,174/file_count);
            rect(l+w-3,y+102,3,58,FACE);
            rect(l+w-3,y+102+file_offset*(58-length)/(file_count-3),3,length,SHADE);
        }
        measure(size,state.size);
        snprintf(text,sizeof(text),"Без подписи     %s     Файлов %d",size,file_count);
        label(l,y+170,text,SLATE,w,0);
    } else if (dialog==TRUST || dialog==DETAILS) {
        int drop=state.local==2,ask=dialog==TRUST;
        caption=drop?"Убрать источник":ask?"Новый источник":"Источник";
        back=ask;
        if (ask) primary=drop?"Убрать":"Доверять и добавить";
        icon(x+20,y+45,ICON_NETWORK,0);
        char name[120];
        snprintf(name,sizeof(name),"%s   /   Программ %u",state.author,state.done);
        label(x+67,y+40,name,INK,WIDTH-85,1);
        wrap(x+67,y+59,state.url,WIDTH-85,2,SEA);
        rect(l,y+96,w,1,FAINT);
        if (drop) wrap(l,y+115,"Обновления из этого источника прекратятся. Установленные программы останутся на ПК.",w,4,INK);
        else {
            label(l,y+105,ask?"Сверьте отпечаток ключа с автором":"Отпечаток ключа",INK,w,0);
            mono(l,y+129,*state.fingerprint?state.fingerprint:"-",SLATE,w,0);
            wrap(l,y+161,ask?"Добавление не устанавливает программы.":state.reason,w,2,INK);
        }
    } else if (dialog==RESULT) {
        char text[160];
        if (state.stage==UP_FAILED) strcpy(text,state.reason);
        else snprintf(text,sizeof(text),"%s   %s    %s",state.title,state.version,
                      state.stage==UP_CURRENT?"Уже установлено":"Установка завершена");
        wrap(l,y+44,text,w,3,INK);
    } else {
        const char *line=state.stage==UP_ASK?"Разрешите подключение на мониторе или роутере":
            state.stage==UP_INSTALL?"Установка":state.stage==UP_DOWNLOAD?"Загрузка":
            state.stage==UP_VERIFY?"Проверка пакета":"Проверка...";
        primary=state.stage==UP_INSTALL?NULL:"Отмена";
        label(l,y+39,line,INK,w,0);
        label(l,y+60,*state.title?state.title:state.url,SLATE,w,0);
        if (state.size && state.stage==UP_DOWNLOAD) {
            tile(l,y+84,w,5,FAINT,2);
            if (state.done) tile(l,y+84,clamp((int)((double)w*state.done/state.size),1,w),5,SEA,2);
        }
    }
    heading(x,y,WIDTH,caption);
    int bw=primary_width();
    if (back) button(x+WIDTH-bw-124,button_y,96,"Отмена",0);
    if (primary) button(x+WIDTH-bw-18,button_y,bw,primary,1);
}

static void field_key(Field *f,int key) {
    if (key==22) {
        char text[LINE];
        int n=d2_clip_get(text,LINE-1);
        if (n>0) {
            text[n]=0;
            const char *p=text;
            while (*p) {
                int c=utf8_get(&p);
                if (c>=32) input_key(f,c);
            }
        }
    } else input_key(f,key);
}

static void respond(Window *v,int op,int a,int b) {
    int h=dialog_height(),bw=primary_width();
    int press=op==PRESS || op==DOUBLE;
    int x=a-(v->w-WIDTH)/2,y=b-(v->h-h)/2;
    if (state.stage==UP_INSTALL && v->pid) return;
    if ((op==KEY && a==27) || (press && (inside(x,y,WIDTH-26,1,25,24) ||
        inside(x,y,WIDTH-bw-124,h-36,96,21)))) { cancel_list(v); return; }
    if ((op==KEY && a==13 && dialog!=WORKING) || (press && inside(x,y,WIDTH-bw-18,h-36,bw,21))) {
        if (dialog==ADDRESS) {
            if (*address.value) request(v,"--add",address.value);
        } else if (dialog==TRUST || dialog==CONTENTS) {
            if (send(v,UP_ACCEPT)) dialog=WORKING;
        } else cancel_list(v);
        return;
    }
    if (dialog==ADDRESS) {
        if (op==KEY) field_key(&address,a);
        if (press && inside(x,y,18,65,WIDTH-36,22)) {
            address.selected=0;
            address.at=byte_at(address.value,max(0,(x-25)/8));
        }
    }
    if (dialog==CONTENTS) {
        int shift=op==WHEEL?-a:op!=KEY?0:a==D2_UP_ARROW?-1:a==D2_DOWN_ARROW?1:a==D2_PAGE_UP?-3:a==D2_PAGE_DOWN?3:0;
        file_offset=clamp(file_offset+shift,0,max(0,file_count-3));
    }
}

static void select_page(Window *v,int target) {
    page=target;
    editing=0;
    filter();
    if (page!=MINE && !loaded && !v->pid) load_list(v,0);
}

static void action(Window *v) {
    if (!count) return;
    if (page==SOURCES) {
        state=*shown[chosen];
        dialog=DETAILS;
    } else pick(v,chosen);
}

static void drop(Window *v) {
    if (count && shown[chosen]->trust!=OFFICIAL) request(v,"--remove",shown[chosen]->url);
}

int program_center(Window *v,int op,int a,int b) {
    int w=v->w,h=v->h;
    if (op==OPEN) {
        page=MINE;
        input_set(&search,"");
        return 1;
    }
    if (op==CLOSE) { cancel(v); clear_items(); return 1; }
    if (op==TICK) { if (v->pid) poll(v); return 1; }
    if (op==DRAW) {
        rail(v);
        if (!page) return 0;
        draw_page(v);
        draw_package_dialog(v);
        return 1;
    }
    if (dialog) { respond(v,op,a,b); return 1; }
    if (op==KEY && a==27 && loading) { cancel_list(v); return 1; }
    if (op==KEY && a==15 && !loading) {
        choose_file("Установить пакет .pek","A:/",install_package);
        return 1;
    }
    if (op==KEY && a==9) { select_page(v,(page+1)%4); return 1; }
    if (op==PRESS || op==DOUBLE) {
        if (inside(a,b,7,36,122,120)) { select_page(v,(b-36)/30); return 1; }
        if (!loading && inside(a,b,7,h-72,122,27)) {
            choose_file("Установить пакет .pek","A:/",install_package);
            return 1;
        }
        if (inside(a,b,7,h-41,122,27)) { open_window(JOBS); return 1; }
    }
    if (!page) return 0;
    int n=rows(v);
    if (op==KEY) {
        if (a==27) {
            if (editing || (page==BROWSE && *search.value)) {
                input_set(&search,"");
                editing=0;
                filter();
            } else close_window(v);
        } else if (a==D2_F5) { if (!loading) load_list(v,1); }
        else if (loading) return 1;
        else if (a==13) action(v);
        else if (a==D2_DELETE && page==SOURCES) drop(v);
        else if (a==14 && page==SOURCES) { dialog=ADDRESS; input_set(&address,""); }
        else if ((a==D2_HOME || a==D2_END) && !editing) {
            chosen=a==D2_HOME?0:max(0,count-1);
            first=max(0,chosen-n+1);
        }
        else if (a==D2_UP_ARROW || a==D2_DOWN_ARROW || a==D2_PAGE_UP || a==D2_PAGE_DOWN) {
            int shift=a==D2_UP_ARROW?-1:a==D2_DOWN_ARROW?1:a==D2_PAGE_UP?-n:n;
            chosen=clamp(chosen+shift,0,max(0,count-1));
            if (chosen<first) first=chosen;
            if (chosen>=first+n) first=chosen-n+1;
            editing=0;
        } else if (page==BROWSE) {
            editing=1;
            if (a==6) search.selected=1;
            else { field_key(&search,a); filter(); }
        }
    } else if (op==WHEEL || op==RESIZE) {
        first=clamp(first-(op==WHEEL?a*2:0),0,max(0,count-n));
    } else if (op==PRESS || op==DOUBLE) {
        editing=0;
        if ((page==BROWSE && inside(a,b,w-126,39,110,21)) ||
            (page==UPDATES && inside(a,b,149,h-34,112,21))) {
            if (loading) cancel_list(v);
            else load_list(v,1);
        } else if (loading) return 1;
        else if (page==BROWSE && inside(a,b,149,38,w-291,23)) {
            editing=1;
            search.selected=0;
            search.at=byte_at(search.value,max(0,(a-156)/8));
        } else if (inside(a,b,146,top(),w-159,n*step())) {
            int i=first+(b-top())/step();
            if (i<count) {
                if (op==DOUBLE && chosen==i) action(v);
                else chosen=i;
            }
        } else if (b>=h-34 && b<h-13) {
            if (page==SOURCES) {
                if (inside(a,b,149,h-34,106,21)) action(v);
                else if (inside(a,b,264,h-34,99,21)) drop(v);
                else if (inside(a,b,w-126,h-34,110,21)) { dialog=ADDRESS; input_set(&address,""); }
            } else if (page==UPDATES && count>1 && inside(a,b,w-270,h-34,135,21))
                confirm("Установить все доступные обновления?","Обновить",all_confirmed);
            else if (inside(a,b,w-142,h-34,126,21)) action(v);
        }
    }
    return 1;
}
