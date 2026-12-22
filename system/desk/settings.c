/* Видеорежим, звук и оформление принадлежат ПК. Масштаб корпуса хранится у игрока */
#include "../os/version.h"
#include "../os/update.h"
#include "../os/commands.h"
#include "workspace.h"
#include <desk_image.h>

static int choice,section,resolution,speed,volume,master=100,slider;
static const int widths[]={640,800,960,1024};
static const char *sections[]={"Экран","Вид","Звук","Сеть","Устройства","Панель","Клавиши","При входе"};
static const int icons[]={ICON_PC,ICON_PAINT,ICON_SOUND,ICON_NETWORK,ICON_SETTINGS,ICON_DESK,ICON_CODE,ICON_APPS};
static char config[]="C:/home/config/desktop.ini";
static char wallpaper[LINE],pending[LINE];
static desk_image *background;
static const char *report;
static unsigned ram,sound,usb[2];
static char models[D2_DEV_FDD+1][32];
static d2_drive disks[2];
static int present_disk[2];

static void devices(void) {
    ram=sound=usb[0]=usb[1]=0;
    memset(models,0,sizeof(models));
    d2_info info;
    if (!d2_describe(0,&info)) strcpy(models[0],info.model);
    d2_device d;
    for (int i=0;!d2_request(D2_ENUM,i,0,0,&d,0,sizeof(d));i++) {
        if (d.kind==D2_DEV_RAM) ram=d.value;
        if (d.kind<=D2_DEV_FDD && !d2_describe(d.handle,&info)) strcpy(models[d.kind],info.model);
        if (d.kind==D2_DEV_AUDIO) sound=d.caps;
        if (d.kind==D2_DEV_SHARED && d.value) usb[usb[0]?1:0]=d.value;
    }
    for (int i=0;i<2;i++) present_disk[i]=!d2_disk_info(i,&disks[i]);
}

static int mode_index(int width) {
    for (int i=0;i<4;i++) if (widths[i]==width) return i;
    return 0;
}

static int available(int width) {
    d2_video d;
    for (unsigned i=0;!d2_mode_info(i,&d);i++)
        if ((int)d.w==width && d.h*8==d.w*5) return 1;
    return 0;
}

static int desired_width,sensitivity;
static char selected_image[LINE];

static void appearance(const char *key,const char *value) {
    if (!strcasecmp(key,"theme")) theme=clamp(atoi(value),0,2);
    if (!strcasecmp(key,"width")) desired_width=widths[mode_index(atoi(value))];
    if (!strcasecmp(key,"mouse")) sensitivity=clamp(atoi(value),25,200);
    if (!strcasecmp(key,"volume")) master=clamp(atoi(value),0,100);
    if (!strcasecmp(key,"image")) strcpy(selected_image,value);
}

static void current_settings(void) {
    resolution=mode_index(W);
    speed=pointer_speed;
    choice=theme;
    strcpy(pending,wallpaper);
    volume=master;
    edit_preferences();
}

void load_settings(void) {
    config[0]=system_drive?'C':'A';
    desired_width=640;
    sensitivity=master=100;
    theme=0;
    *selected_image=0;
    ini_load(config,appearance);
    if (!available(desired_width)) desired_width=640;
    apply_theme(theme);
    load_colors();
    read_preferences();
    set_screen(desired_width,desired_width*5/8,sensitivity);
    d2_volume(master);
    refresh_sound();
    if (strcmp(wallpaper,selected_image) || (!background && *selected_image)) {
        free(background);
        background=NULL;
        strcpy(wallpaper,selected_image);
        if (*wallpaper) {
            background=malloc(sizeof(desk_image));
            if (background && desk_bmp_load(background,wallpaper)) { free(background); background=NULL; }
        }
    }
    load_coast(background?-1:mode_index(desired_width));
    current_settings();
}

void draw_background(void) {
    if (!background) { coast(); return; }
    rect(0,0,W,BAR,TRAY);
    int w=background->w,h=background->h;
    int k=min(W*1024/w,BAR*1024/h);
    int a=w*k/1024,b=h*k/1024;
    bitmap((W-a)/2,(BAR-b)/2,a,b,background->data,w,h);
}

static void save(void) {
    int width=widths[resolution];
    if (!available(width)) { message("Видеорежим недоступен"); return; }
    desk_image *image=background;
    int changed=strcmp(wallpaper,pending);
    if (changed) {
        image=NULL;
        if (*pending) {
            image=malloc(sizeof(desk_image));
            int err=image?desk_bmp_load(image,pending):-12;
            if (err) { free(image); error_box(err); return; }
        }
    }
    int err=save_preferences();
    if (!err && (width!=W || choice!=theme || speed!=pointer_speed || volume!=master || changed)) {
        const char *keys[]={"theme","width","mouse","volume","image"};
        char style[12],mode[12],mouse[12],level[12];
        snprintf(style,sizeof(style),"%d",choice);
        snprintf(mode,sizeof(mode),"%d",width);
        snprintf(mouse,sizeof(mouse),"%d",speed);
        snprintf(level,sizeof(level),"%d",volume);
        const char *values[]={style,mode,mouse,level,pending};
        err=ini_merge(config,keys,values,5);
    }
    if (err) { if (image!=background) free(image); error_box(err); return; }
    if (image!=background) free(background);
    background=image;
    strcpy(wallpaper,pending);
    load_settings();
    report="Сохранено";
    folder_changed();
}

static const char *themes[]={"Берег","Контур","Комета"};
static const char *video_name(void) { return models[D2_DEV_VIDEO]; }
static const char *audio_name(void) {
    return !sound?"Без звуковой карты":models[D2_DEV_AUDIO];
}

static UpdateInfo update;
static char restart_version[24];

static void check_update(Window *v) {
    memset(&update,0,sizeof(update));
    if (*restart_version) {
        update.stage=UP_DONE;
        strcpy(update.version,restart_version);
    } else {
        int pid=d2_start_linked("C:/bin/update.d2","--window");
        if (pid>0) {
            v->pid=pid;
            update.stage=UP_CHECK;
        } else {
            update.stage=UP_FAILED;
            strcpy(update.reason,problem(pid));
        }
    }
    dirty=1;
}

static void poll_update(Window *v) {
    UpdateInfo msg;
    int n=d2_receive(v->pid,&msg,sizeof(msg));
    if (!n) return;
    if (n!=(int)sizeof(msg) || msg.stage<UP_CHECK || msg.stage>UP_FAILED ||
        msg.version[sizeof(msg.version)-1] || msg.reason[sizeof(msg.reason)-1]) {
        update.stage=UP_FAILED;
        strcpy(update.reason,"Программа обновления остановлена");
        d2_request(D2_STOP,v->pid,0,D2_LINK,NULL,0,0);
        v->pid=0;
    } else {
        update=msg;
        if (msg.stage==UP_DONE) strcpy(restart_version,msg.version);
        if (msg.stage==UP_INSTALL || msg.stage>=UP_DONE) {
            int ack=UP_ACK;
            d2_post(v->pid,&ack,sizeof(ack));
            if (msg.stage>=UP_DONE) v->pid=0;
        }
    }
    dirty=1;
}

static void draw_update(int x,int y) {
    char line[128];
    int s=update.stage;
    if (s==UP_AVAILABLE) {
        snprintf(line,sizeof(line),"Доступна PekOS %s",update.version);
        label(x+23,y+166,line,INK,355,0);
        unsigned tenths=(update.size*10+524288)/1048576;
        snprintf(line,sizeof(line),"Загрузка   %u,%u МиБ",tenths/10,tenths%10);
        label(x+23,y+187,line,SLATE,355,0);
        button(x+171,y+227,95,"Позже",0);
        button(x+275,y+227,109,"Обновить",1);
    } else if (s==UP_DONE) {
        snprintf(line,sizeof(line),"PekOS %s установлена",update.version);
        label(x+23,y+166,line,INK,355,0);
        label(x+23,y+187,"Перезагрузите ПК для запуска новой версии",SLATE,360,0);
        button(x+147,y+227,95,"Позже",0);
        button(x+251,y+227,133,"Перезагрузить",1);
    } else if (s==UP_FAILED || s==UP_CURRENT) {
        label(x+23,y+166,s==UP_FAILED?"Не удалось обновить PekOS":"Установлена последняя версия",INK,355,0);
        if (s==UP_FAILED) label(x+23,y+187,update.reason,SLATE,360,0);
        button(x+275,y+227,109,"Назад",0);
    } else {
        if (s==UP_DOWNLOAD) {
            snprintf(line,sizeof(line),"Загрузка PekOS %s",update.version);
            unsigned percent=update.size?update.done*100/update.size:0;
            if (percent>100) percent=100;
            char text[16];
            snprintf(text,sizeof(text),"%u%%",percent);
            label(x+344,y+166,text,SLATE,56,0);
            tile(x+24,y+198,360,7,FAINT,2);
            if (percent) tile(x+24,y+198,360*percent/100,7,SEA,2);
        } else if (s==UP_ASK) {
            strcpy(line,"Нужен доступ к сети");
            label(x+23,y+187,"Подтвердите адрес на мониторе или роутере",SLATE,360,0);
        } else strcpy(line,s==UP_INSTALL?"Установка PekOS":s==UP_VERIFY?"Проверка образа":"Проверка обновлений");
        label(x+23,y+166,line,INK,318,0);
        if (s!=UP_INSTALL) button(x+275,y+227,109,"Отмена",0);
    }
}

static void cancel_update(Window *v) {
    if (!v->pid) return;
    int action=UP_CANCEL;
    if (update.stage==UP_INSTALL || d2_post(v->pid,&action,sizeof(action)))
        d2_request(D2_STOP,v->pid,0,D2_LINK,NULL,0,0);
    v->pid=0;
}

static void update_action(Window *v,int primary) {
    if (update.stage==UP_INSTALL) return;
    if (primary && update.stage==UP_DONE) { shell_power(D2_RESTART); return; }
    if (primary && update.stage==UP_AVAILABLE) {
        int action=UP_ACCEPT;
        if (!d2_post(v->pid,&action,sizeof(action))) update.stage=UP_DOWNLOAD;
    } else {
        cancel_update(v);
        update.stage=0;
    }
    dirty=1;
}

void about(Window *v,int op,int a,int b) {
    static unsigned checked,available_ram;
    if (op==OPEN) { update.stage=0; v->pid=0; }
    if (op==CLOSE) { cancel_update(v); return; }
    if (op==TICK && v->pid) poll_update(v);
    if (op==PRESS) {
        if (!update.stage) {
            if (inside(a,b,252,103,133,21)) check_update(v);
        } else {
            int x=update.stage==UP_DONE?251:275;
            if (inside(a,b,x,227,384-x,21)) update_action(v,1);
            else if ((update.stage==UP_AVAILABLE || update.stage==UP_DONE) &&
                     inside(a,b,x-104,227,95,21)) update_action(v,0);
        }
    }
    if (op==OPEN || (op==TICK && !v->hidden && now-checked>=1000)) {
        unsigned old=available_ram,old_audio=sound,old_disk=disks[A].generation;
        checked=now;
        devices();
        available_ram=d2_request(D2_MEMORY,0,0,0,NULL,0,0);
        if (old!=available_ram || old_audio!=sound || old_disk!=disks[A].generation) dirty=1;
    } else if (op==KEY && (a==27 || a==13)) {
        if (!update.stage) {
            if (a==27) close_window(v);
            else check_update(v);
        } else if (a==27 || update.stage==UP_AVAILABLE || update.stage>=UP_DONE) update_action(v,a==13);
    }
    else if (op==DRAW) {
        int x=v->x,y=v->y,l=x+144;
        char line[128];
        gull(x+22,y+45);
        logotype(l,y+49,3,INK);
        label(l,y+85,D2_OS_NAME,INK,235,0);
        snprintf(line,sizeof(line),"%s     %s",models[0],models[D2_DEV_CPU]);
        label(l,y+110,line,SLATE,235,0);
        rect(x+21,y+150,364,1,EDGE);
        if (update.stage) { draw_update(x,y); return; }
        button(x+252,y+103,133,"Обновления",0);
        static const char *names[]={"Память","Видео","Накопители","Звук"};
        for (int i=0;i<4;i++) label(x+24,y+163+23*i,names[i],SLATE,105,0);
        snprintf(line,sizeof(line),"%u МиБ     Свободно %u КиБ",ram/1048576,available_ram/1024);
        label(l,y+163,line,INK,252,0);
        snprintf(line,sizeof(line),"%s     %d x %d",video_name(),W,H);
        label(l,y+186,line,INK,252,0);
        snprintf(line,sizeof(line),"A   %s",models[D2_DEV_FDD][0]?models[D2_DEV_FDD]:"-");
        label(l,y+209,line,INK,121,0);
        if (present_disk[C]) snprintf(line,sizeof(line),"C   %s",models[D2_DEV_HDD]);
        else strcpy(line,"C   -");
        label(l+128,y+209,line,INK,124,0);
        label(l,y+232,audio_name(),INK,252,0);
    }
}

static void preview(int x,int y) {
    tile(x,y,126,79,BORDER,3);
    rect(x+3,y+3,120,72,48);
    for (int j=-10;j<=10;j++) {
        int r=10;
        while (r*r+j*j>100) r--;
        rect(x+80-r,y+50+j,2*r+1,1,20);
    }
    if (theme==1) tile(x+75,y+38,18,18,48,7);
    for (int i=0;i<120;i++) {
        int level=53+(i>40?80-i:i)/6+i/13;
        rect(x+3+i,y+level,1,75-level,61);
    }
    rect(x+53,y+79,20,7,BORDER);
    tile(x+35,y+86,56,4,BORDER,1);
}

static void range(int x,int y,const char *label_text,int val,int low,int high) {
    char text[16];
    int n=(val-low)*300/(high-low);
    label(x,y,label_text,INK,230,0);
    snprintf(text,sizeof(text),"%d%%",val);
    label(x+301-text_width(text),y,text,SLATE,60,0);
    rect(x+1,y+33,300,3,EDGE);
    rect(x+1,y+33,n,3,ACCENT);
    tile(x+n-5,y+26,12,17,INK,2);
    rect(x+n-3,y+28,8,13,theme==1?FACE:ACCENT);
}

static void draw_devices(int x,int y) {
    char text[128];
    snprintf(text,sizeof(text),"Peka %s     %s     %u МиБ ОЗУ",models[0],models[D2_DEV_CPU],ram/1048576);
    label(x,y,text,INK,310,0);
    snprintf(text,sizeof(text),"%s     %s",video_name(),audio_name());
    label(x,y+24,text,SLATE,310,0);
    rect(x,y+56,306,1,FAINT);
    for (int i=0;i<2;i++) {
        int drive=i?A:C,t=y+72+68*i;
        const d2_drive *d=disks+drive;
        icon(x,t,ICON_DRIVE,0);
        label(x+44,t,i?"A:    Дисковод":"C:    Жёсткий диск",INK,262,0);
        if (!present_disk[drive] || !d->sectors) strcpy(text,present_disk[drive]?"Нет носителя":"Нет устройства");
        else if (!d->mounted) strcpy(text,"Нет тома D2FS");
        else {
            unsigned size=d->sectors/2,free=d->free_bytes/1024;
            int mb=size>4096;
            snprintf(text,sizeof(text),"Свободно %u из %u %s%s",mb?free/1024:free,mb?size/1024:size,
                     mb?"МиБ":"КиБ",d->writable?"":"    RO");
            tile(x+44,t+43,258,5,FAINT,1);
            tile(x+44,t+43,size?(size-free)*258/size:0,5,SEA,1);
        }
        label(x+44,t+20,text,SLATE,266,0);
    }
    for (int i=0;i<2 && usb[i];i++) {
        int left=x+i*154;
        icon(left,y+196,ICON_USB,1);
        snprintf(text,sizeof(text),"%c:/ USB-%04u",d2_drive_letter(SHARED_S+i),usb[i]);
        label(left+24,y+196,text,INK,126,0);
    }
}

static void swatches(int x,int y) {
    static const int sky[]={177,100,172},water[]={106,100,137},accent[]={236,235,211};
    static const int bg[]={39,27,39},lines[]={171,177,172};
    label(x,y+18,"Тема",INK,130,0);
    button(x+184,y+15,122,"Палитра",0);
    for (int i=0;i<3;i++) {
        int u=x+i*105;
        tile(u,y+43,96,75,i==choice?SEA:EDGE,3);
        rect(u+2,y+45,92,71,sky[i]);
        rect(u+2,y+97,92,19,water[i]);
        box(u+12,y+54,72,48,bg[i],16);
        rect(u+13,y+55,70,10,accent[i]);
        rect(u+76,y+58,4,4,16);
        for (int j=0;j<3;j++) rect(u+20,y+74+j*7,j==0?38:j==1?50:24,2,lines[i]);
        middle(u+48,y+126,themes[i],INK,98);
    }
    rect(x,y+158,306,1,FAINT);
    label(x,y+182,"Обои",INK,70,0);
    if (*pending) {
        label(x+62,y+182,leaf(pending),SEA,146,0);
        button(x+215,y+180,91,"Маяк",0);
    } else label(x+303-text_width("Маяк"),y+182,"Маяк",SEA,62,0);
}

static void draw_settings(Window *v,int x,int y) {
    rect(x+133,y+25,354,273,CANVAS);
    rect(x+132,y+25,1,273,EDGE);
    for (int i=0;i<PAGE_COUNT;i++) {
        int t=y+32+i*28;
        if (section==i) tile(x+8,t,118,26,TINT,2);
        icon(x+14,t+5,icons[i],1);
        label(x+38,t+5,sections[i],INK,88,0);
    }
    label(x+14,y+269,"О системе",SEA,108,0);
    int l=x+154;
    if (!section) {
        label(l,y+43,"Разрешение",INK,200,0);
        for (int i=0;i<4;i++) {
            int yy=y+70+i*21;
            char mode[24];
            tile(l+1,yy+2,11,11,SHADE,3);
            tile(l+2,yy+3,9,9,CANVAS,3);
            if (i==resolution) tile(l+3,yy+4,7,7,SEA,2);
            snprintf(mode,sizeof(mode),"%d x %d",widths[i],widths[i]*5/8);
            label(l+22,yy,mode,INK,130,0);
        }
        preview(l+174,y+62);
        rect(l,y+166,306,1,FAINT);
        range(l,y+183,"Скорость мыши",speed,25,200);
    } else if (section==1) swatches(l,y+25);
    else if (section==2) {
        label(l,y+43,"Звуковая карта",INK,295,0);
        label(l,y+75,audio_name(),SHADE,310,0);
        rect(l,y+113,306,1,FAINT);
        if (sound) range(l,y+143,"Громкость",volume,0,100);
    } else if (section==3) {
        network_page(v,DRAW,l,y+40);
        return;
    } else if (section==4) draw_devices(l,y+43);
    else draw_preferences(section,l,y+43);
    label(l,y+267,report,SHADE,111,0);
    button(x+277,y+263,81,"Отмена",0);
    button(x+366,y+263,109,"Применить",1);
}

static void image_name(const char *s) { strcpy(pending,s); }

void settings(Window *v,int op,int a,int b) {
    int dx=(v->w-488)/2,dy=(v->h-300)/2;
    if (op==OPEN) {
        section=slider=0;
        current_settings();
        report="";
        devices();
    } else if (op==CLOSE) stop_binding();
    else if (op==TICK && section==4 && !v->hidden) {
        static unsigned last;
        if (now-last>=1000) {
            unsigned s=usb[0],t=usb[1];
            last=now;
            devices();
            if (s!=usb[0] || t!=usb[1]) dirty=1;
        }
    }
    else if (op==DRAW) draw_settings(v,v->x+dx,v->y+dy);
    else if (op==RELEASE) slider=0;
    else if (op==PRESS || op==DOUBLE || op==TRACK) {
        a-=dx; b-=dy;
        report="";
        if (op!=TRACK) {
            slider=0;
            if (inside(a,b,7,32,119,PAGE_COUNT*28)) {
                section=(b-32)/28;
                if (section==3) network_page(v,OPEN,0,0);
                if (section==4) devices();
            } else if (inside(a,b,7,261,116,29)) open_window(ABOUT);
            else if (section==3) network_page(v,op,a-154,b-40);
            else if (inside(a,b,277,263,81,24)) close_window(v);
            else if (inside(a,b,366,263,109,24)) save();
            else if (section>=PANEL_PAGE) press_preferences(section,a-154,b-43);
            else if (section==1 && inside(a,b,338,40,122,21))
                open_path(system_drive?"C:/home/themes/palette.ini":"A:/home/themes/palette.ini");
            else if (!section && inside(a,b,154,70,150,84)) resolution=(b-70)/21;
            else if (!section && inside(a,b,148,207,313,22)) slider=1;
            else if (section==1 && inside(a,b,154,67,306,110)) choice=(a-154)/105;
            else if (section==1 && *pending && inside(a,b,369,205,91,21)) pending[0]=0;
            else if (section==1 && inside(a,b,154,198,306,34))
                choose_file("Рисунок BMP",*pending?pending:"C:/HOME/PICTURES/",image_name);
            else if (section==2 && sound && inside(a,b,148,167,313,22)) slider=2;
        }
        if (slider) {
            int n=clamp(a-155,0,300);
            if (slider==1) speed=25+(175*n+150)/300;
            else volume=(100*n+150)/300;
            dirty=1;
        }
    } else if (op==WHEEL && section==3) network_page(v,op,a,b);
    else if (op==KEY) {
        report="";
        int step=a==D2_LEFT_ARROW?-1:a==D2_RIGHT_ARROW?1:0;
        if (a==27) close_window(v);
        else if (a==9) {
            section=(section+1)%PAGE_COUNT;
            if (section==3) network_page(v,OPEN,0,0);
        } else if (section==3) network_page(v,op,a,b);
        else if (a==13) save();
        else if (a==D2_F5) devices();
        else if (!section && a==D2_UP_ARROW) resolution=max(0,resolution-1);
        else if (!section && a==D2_DOWN_ARROW) resolution=min(3,resolution+1);
        else if (!section) speed=clamp(speed+5*step,25,200);
        else if (section==1) choice=(choice+3+step)%3;
        else if (section==2 && sound) volume=clamp(volume+5*step,0,100);
    }
}
void sound_settings(void) {
    Window *v=open_window(SETTINGS);
    if (v) { section=2; devices(); }
}


int network_visible(void) {
    Window *v=section==3?find_window(SETTINGS):NULL;
    return v && !v->hidden;
}

void network_settings(void) {
    Window *v=open_window(SETTINGS);
    if (v) { section=3; network_page(v,OPEN,0,0); }
}
