#include "workspace.h"
#include "pointer.h"
#include <desk.h>
#include <d2_devices.h>
#include "../os/commands.h"

int W=640,H=400,pointer_speed=100;
unsigned modifiers;
static int shape=ARROW;
int dirty=1,system_drive;
unsigned now;
Window windows[WINDOWS];
static Window *order[WINDOWS];
static int count,menu,selected=-1,desktop=-1,desktop_focus,shortcuts,quitting;
static int buttons,last_x,last_y,offset_x,offset_y,resizing,moved;
static unsigned last_click;
static Window *drag,*tracking;
static Window *closing;
static unsigned close_start;
static int leaving;
static unsigned minute;
static const struct {
    const char *title;
    int icon,x,y,w,h,minw,minh;
} kinds[]={
    {"Файлы",ICON_FOLDER,94,49,452,258,300,182},
    {"Терминал",ICON_TERM,88,61,464,250,310,174},
    {"Настройки",ICON_SETTINGS,76,35,488,300,488,300},
    {"Программы",ICON_APPS,44,23,552,324,552,324},
    {"Задачи",ICON_JOBS,103,46,434,271,420,178},
    {"Приложение",ICON_PROGRAM,204,82,232,194,182,96},
    {"О системе",ICON_PC,116,56,408,273,408,273},
};
static int menu_items[9],menu_count;
#define MENU_Y (BAR-304+(9-menu_count)*29)
static int audible;

void refresh_sound(void) {
    int value=d2_audio_caps()>0 && d2_volume(-1)!=0;
    if (audible!=value) { audible=value; dirty=1; }
}

void refresh_menu(void) {
    menu_count=0;
    menu_items[menu_count++]=FILES;
    menu_items[menu_count++]=TERM;
    for (int i=0;i<2;i++) if (prefs.pin[i].available) menu_items[menu_count++]=PIN1+i;
    menu_items[menu_count++]=APPS;
    menu_items[menu_count++]=SETTINGS;
    menu_items[menu_count++]=ABOUT;
    menu_items[menu_count++]=LOGOUT;
    menu_items[menu_count++]=POWER;
}

static void toggle_menu(int keys) {
    menu=!menu;
    if (menu) update_favorites();
    selected=menu && keys?0:-1;
}

static struct {
    char text[512],ok[48];
    Field field,second;
    void (*done)(const char *);
    void (*choice)(int);
    const char *names[3];
    int chosen;
    int input,extra,program;
    Window *owner;
} dialog;

void confirm(const char *title,const char *ok,void (*done)(const char *)) {
    snprintf(dialog.text,sizeof(dialog.text),"%s",title);
    snprintf(dialog.ok,sizeof(dialog.ok),"%s",ok);
    dialog.owner=NULL;
    dialog.done=done;
    dialog.choice=NULL;
    dialog.input=dialog.extra=0;
    for (char *p=dialog.text;*p && dialog.extra<108;p++) if (*p=='\n') dialog.extra+=18;
    file_menu=menu=0;
    dirty=1;
}

void message(const char *s) { confirm(s,"ОК",NULL); }
void error_box(int code) { message(problem(code)); }

void choose_action(const char *title,const char *one,const char *two,const char *three,void (*done)(int)) {
    confirm(title,"",NULL);
    dialog.names[0]=one;
    dialog.names[1]=two;
    dialog.names[2]=three;
    dialog.chosen=1;
    dialog.choice=done;
}

static void changed_answer(int result) {
    if (!result) { leaving=0; closing=NULL; }
    client_answer(dialog.owner,result?(result==2?"discard":"save"):NULL);
}

void query(const char *title,const char *value,void (*done)(const char *)) {
    confirm(title,"ОК",done);
    dialog.input=1;
    input_set(&dialog.field,value);
}

void ask_password(const char *title,void (*done)(const char *)) {
    query(title,"",done);
    dialog.input=3;
    strcpy(dialog.ok,"Подключить");
}

void choose_file(const char *title,const char *initial,void (*done)(const char *)) {
    query(title,initial,done);
    dialog.program=0;
    dialog.input=2;
    strcpy(dialog.ok,"Открыть");
    picker_begin(&dialog.field);
}

void choose_program(const char *title,const char *initial,void (*done)(const char *)) {
    choose_file(title,initial,done);
    dialog.program=1;
}

int modal(void) { return dialog.text[0] || copying() || file_dialog(); }

static void accepted(const char *s) { (void)s; }

void prompt_client(Window *v,int kind,const char *title,const char *initial,const char *second) {
    activate(v);
    if (kind==DESK_ALERT) { leaving=0; closing=NULL; message(title); }
    else if (kind==DESK_CHANGES) {
        choose_action(title,"Сохранить","Не сохранять","Отмена",changed_answer);
        dialog.chosen=0;
    }
    else if (kind==DESK_CONFIRM) confirm(title,*initial?initial:"ОК",accepted);
    else {
        if (kind==DESK_OPEN || kind==DESK_SAVE) choose_file(title,initial,accepted);
        else query(title,initial,accepted);
        if (kind==DESK_SAVE) strcpy(dialog.ok,"Сохранить");
        if (kind==DESK_REPLACE) {
            dialog.input=4;
            dialog.chosen=0;
            input_set(&dialog.second,second);
        }
    }
    dialog.owner=v;
}

enum { DW=416 };
#define DX ((W-DW)/2)
#define PICKER (dialog.input==2)
#define REPLACE (dialog.input==4)
#define RX ((W-362)*2/3)
#define RY (BAR-166)
#define DY ((H-(PICKER?282:dialog.input?121:95)-dialog.extra)/2)
#define BUTTON_Y (DY+(PICKER?248:dialog.input?87:61)+dialog.extra)
static int power_box;
static void power_choice(int i) {
    if (i==2 || i==3) leaving=i==2?D2_RESTART:D2_POWER_OFF;
}

static int power_x(void) { return (W-338)/2; }
static int power_y(void) { return (BAR-148)/2; }

static void draw_dialog(void) {
    if (REPLACE) {
        int x=RX,y=RY;
        panel(x,y,362,146,CANVAS);
        heading(x,y,362,"Найти и заменить");
        for (int i=0;i<2;i++) {
            int row=y+38+i*28;
            Field *f=i?&dialog.second:&dialog.field;
            label(x+17,row+3,i?"Заменить":"Найти",SLATE,83,0);
            box(x+101,row,243,23,CANVAS,dialog.chosen==i?SEA:EDGE);
            if (dialog.chosen==i) input_draw(f,x+108,row+3,228,INK,CANVAS);
            else mono(x+108,row+3,f->value,INK,228,0);
        }
        button(x+17,y+108,89,"Заменить",dialog.chosen==2);
        button(x+113,y+108,112,"Заменить все",dialog.chosen==3);
        button(x+232,y+108,112,"Найти дальше",dialog.chosen<2 || dialog.chosen==4);
        return;
    }
    if (power_box) {
        int x=power_x(),y=power_y();
        panel(x,y,338,148,CANVAS);
        heading(x,y,338,"Питание");
        icon(x+24,y+47,ICON_PC,0);
        label(x+72,y+46,"Выключить компьютер?",INK,252,0);
        label(x+72,y+66,"Программы будут закрыты.",SLATE,252,0);
        button(x+18,y+106,72,"Отмена",dialog.chosen==0);
        button(x+97,y+106,118,"Перезагрузить",dialog.chosen==1);
        button(x+222,y+106,98,"Выключить",dialog.chosen==2);
        return;
    }
    int y=BUTTON_Y;
    panel(DX,DY,DW,y-DY+34,CANVAS);
    tile(DX+1,DY+1,DW-2,24,ACCENT,2);
    rect(DX+1,DY+24,DW-2,1,RIM);
    icon(DX+7,DY+5,PICKER?ICON_FOLDER:dialog.owner?dialog.owner->icon:ICON_PC,1);
    label(DX+29,DY+5,PICKER?dialog.text:dialog.owner?dialog.owner->title:"PekOS",CAPTION,DW-38,0);
    if (PICKER) picker_draw(DX,DY,&dialog.field);
    else {
        const char *line=dialog.text;
        for (int j=0;j<=dialog.extra;j+=18) {
            label(DX+13,DY+33+j,line,INK,DW-26,0);
            line=strchr(line,'\n');
            if (!line) break;
            line++;
        }
        if (dialog.input) {
            box(DX+12,DY+54+dialog.extra,DW-24,21,CANVAS,SEA);
            Field hidden,*field=&dialog.field;
            if (dialog.input==3) {
                int n=cells_in(field->value);
                memset(hidden.value,'*',n);
                hidden.value[n]=0;
                hidden.selected=field->selected;
                char saved=field->value[field->at];
                field->value[field->at]=0;
                hidden.at=cells_in(field->value);
                field->value[field->at]=saved;
                field=&hidden;
            }
            input_draw(field,DX+17,DY+56+dialog.extra,DW-34,INK,CANVAS);
        }
    }
    if (dialog.choice) {
        for (int i=0;i<3;i++) button(DX+13+132*i,y,126,dialog.names[i],dialog.chosen==i);
        return;
    }
    int x=DX+DW-(dialog.done?233:135);
    button(x,y,123,dialog.ok,1);
    if (dialog.done) button(DX+DW-103,y,91,"Отмена",0);
}

static void answer(int ok) {
    if (REPLACE) {
        if (ok && !*dialog.field.value) { dialog.chosen=0; return; }
        int action=dialog.chosen==2?2:dialog.chosen==3?3:1;
        client_form(dialog.owner,ok?action:0,dialog.field.value,dialog.second.value);
        dialog.text[0]=0;
        dialog.owner=NULL;
        dirty=1;
        return;
    }
    if (dialog.choice) {
        void (*result)(int)=dialog.choice;
        int selected=ok?dialog.chosen+1:0;
        if (result==changed_answer && selected==3) selected=0;
        dialog.text[0]=0;
        dialog.choice=NULL;
        power_box=0;
        dirty=1;
        result(selected);
        if (result==changed_answer) dialog.owner=NULL;
        return;
    }
    if (PICKER) {
        if (ok && !picker_result(&dialog.field,dialog.program)) return;
        picker_end();
    }
    void (*done)(const char *)=dialog.done;
    dialog.text[0]=0;
    dirty=1;
    Window *v=dialog.owner;
    if (v && !ok) { leaving=0; closing=NULL; }
    dialog.owner=NULL;
    const char *result=dialog.input?dialog.field.value:"";
    int secret=dialog.input==3;
    if (v) client_answer(v,ok?result:NULL);
    else if (ok && done) done(result);
    if (secret) memset(&dialog.field,0,sizeof(dialog.field));
}

static void dialog_press(int x,int y,int twice) {
    if (REPLACE) {
        x-=RX; y-=RY;
        if (inside(x,y,340,4,18,17)) { answer(0); return; }
        for (int i=0;i<2;i++) if (inside(x,y,101,38+i*28,243,23)) {
            dialog.chosen=i;
            Field *f=i?&dialog.second:&dialog.field;
            f->selected=twice;
            f->at=byte_at(f->value,max(0,(x-104)/8));
            return;
        }
        if (inside(x,y,17,108,89,21)) dialog.chosen=2;
        else if (inside(x,y,113,108,112,21)) dialog.chosen=3;
        else if (inside(x,y,232,108,112,21)) dialog.chosen=4;
        else return;
        answer(1);
        return;
    }
    if (power_box) {
        x-=power_x(); y-=power_y();
        if (inside(x,y,316,4,18,17)) { answer(0); return; }
        if (inside(x,y,18,106,72,21)) dialog.chosen=0;
        else if (inside(x,y,97,106,118,21)) dialog.chosen=1;
        else if (inside(x,y,222,106,98,21)) dialog.chosen=2;
        else return;
        answer(1);
        return;
    }
    int row=BUTTON_Y;
    if (dialog.choice) {
        for (int i=0;i<3;i++) if (inside(x,y,DX+13+132*i,row,126,21)) {
            dialog.chosen=i;
            answer(1);
            return;
        }
        return;
    }
    if (inside(x,y,DX+DW-(dialog.done?233:135),row,123,21)) answer(1);
    else if (dialog.done && inside(x,y,DX+DW-103,row,91,21)) answer(0);
    else if (PICKER) { if (picker_press(&dialog.field,x-DX,y-DY,twice)) answer(1); }
    else if (dialog.input && inside(x,y,DX+12,DY+54+dialog.extra,DW-24,21)) {
        Field *f=&dialog.field;
        f->selected=0;
        f->at=byte_at(f->value,(x-DX-13)/8);
    }
}

static void dispatch(Window *v,int op,int a,int b) {
    switch (v->type) {
    case ABOUT: about(v,op,a,b); break;
    case FILES: files(v,op,a,b); break;
    case TERM: terminal(v,op,a,b); break;
    case SETTINGS: settings(v,op,a,b); break;
    case APPS: programs(v,op,a,b); break;
    case JOBS: jobs(v,op,a,b); break;
    case CLIENT: client(v,op,a,b); break;
    }
}

Window *front(void) {
    for (int i=count-1;i>=0;i--) if (!order[i]->hidden) return order[i];
    return NULL;
}

Window *find_window(int type) {
    for (int i=count-1;i>=0;i--) if (order[i]->type==type) return order[i];
    return NULL;
}

Window *window_at(int x,int y) {
    for (int i=count-1;i>=0;i--) {
        Window *v=order[i];
        if (!v->hidden && inside(x,y,v->x,v->y,v->w,v->h)) return v;
    }
    return NULL;
}

void activate(Window *v) {
    for (int i=0;i<count;i++) if (order[i]==v) {
        for (;i+1<count;i++) order[i]=order[i+1];
        order[i]=v;
        break;
    }
    v->hidden=0;
    desktop=-1;
    desktop_focus=0;
    menu=0;
    dirty=1;
}

Window *open_window(int type) {
    Window *v=find_window(type);
    if (v && type!=CLIENT) { activate(v); return v; }
    return new_window(type);
}

Window *new_window(int type) {
    Window *v=NULL,*prev=find_window(type);
    if (count==WINDOWS) { message("Закройте одно из окон"); return NULL; }
    for (int i=0;i<WINDOWS;i++) if (!windows[i].used) {
        v=windows+i;
        break;
    }
    memset(v,0,sizeof(*v));
    v->used=1;
    v->type=type;
    v->x=kinds[type].x;
    v->y=kinds[type].y;

    v->w=kinds[type].w;
    v->h=kinds[type].h;
    if (type==FILES || type==TERM) {
        if (type==TERM) { v->w+=(W-640)/2; v->h+=(H-400)/2; }
        v->x=(W-v->w)/2;
        v->y=(BAR-v->h)/2;
    }
    if (type==ABOUT || type==SETTINGS || type==JOBS || type==APPS) {
        v->x=(W-v->w)/2;
        v->y=(BAR-v->h)/2;
    }
    if (type!=CLIENT && type!=ABOUT && !prev) {
        snprintf(v->key,sizeof(v->key),"#%d",type);
        restore_geometry(v,kinds[type].minw,kinds[type].minh,1);
    }
    if (type==FILES && prev) {
        snprintf(v->key,sizeof(v->key),"#%d",type);
        v->x=prev->x+24;
        v->y=prev->y+24;
        if (v->x+v->w>W) v->x=80;
        if (v->y+v->h>BAR) v->y=20;
    }
    rule_created(v);
    v->icon=kinds[type].icon;
    strcpy(v->title,kinds[type].title);
    order[count++]=v;
    activate(v);
    if (type!=CLIENT) apply_rule(v,kinds[type].minw,kinds[type].minh,type!=ABOUT);
    dispatch(v,OPEN,0,0);
    if (v->used && type!=CLIENT) rule_event(v,1);
    return v->used?v:NULL;
}

void request_close(Window *v) {
    if (v->type==CLIENT && client_close(v)) return;
    close_window(v);
}

void close_window(Window *v) {
    if (v->type==FILES) cancel_drag();
    if (closing==v) closing=NULL;
    if (tracking==v) tracking=NULL;
    if (dialog.owner==v) { if (PICKER) picker_end(); dialog.owner=NULL; dialog.text[0]=0; }
    for (int i=0;i<count;i++) if (order[i]==v) {
        if (drag==v) drag=NULL;
        if (!leaving) rule_event(v,0);
        dispatch(v,CLOSE,0,0);
        v->used=0;
        count--;
        for (;i<count;i++) order[i]=order[i+1];
        dirty=1;
        break;
    }
}

int shell_power(int action) {
    leaving=action;
    return 0;
}

/* Сначала даём каждому редактору обработать очередь клавиш и предложить запись */
static void end_session(void) {
    if (!leaving || modal()) { close_start=now; return; }
    if (closing) {
        if (now-close_start>5000) {
            closing=NULL;
            leaving=0;
            message("Приложение не отвечает. Проверьте окно \"Задачи\".");
        }
        return;
    }
    for (int i=count-1;i>=0;i--) {
        Window *v=order[i];
        if (v->type==CLIENT && client_close(v)) {
            activate(v);
            closing=v;
            close_start=now;
            return;
        }
    }
    if (leaving==LOGOUT) quitting=1;
    else {
        int err=d2_request(D2_POWER,leaving,0,0,NULL,0,0);
        if (err<0) error_box(err);
    }
    leaving=0;
}

static void maximize(Window *v) {
    if (v->type==ABOUT) return;
    if (!v->maximized) {
        v->x0=v->x; v->y0=v->y; v->w0=v->w; v->h0=v->h;
        v->x=v->y=0; v->w=W; v->h=BAR;
    } else {
        v->w=min(W,v->w0); v->h=min(BAR,v->h0);
        v->x=min(v->x0,W-v->w); v->y=min(v->y0,BAR-v->h);
    }
    v->maximized=!v->maximized;
    dispatch(v,RESIZE,0,0);
    save_geometry(v);
    dirty=1;
}

static void fit(int *x,int *y,int *w,int *h) {
    *w=min(*w,W);
    *h=min(*h,BAR);
    *x=clamp(*x,0,W-*w);
    *y=clamp(*y,0,BAR-*h);
}

static void cursor(int style) {
    shape=style;
    select_pointer(shape,pointer_speed);
}

void set_screen(int width,int height,int speed) {
    if (width<640 || height<400 || width>MAX_W || height>MAX_H) return;
    int old_w=W,old_bar=BAR;
    W=width; H=height;
    shortcuts_changed();
    cancel_drag();
    pointer_speed=clamp(speed,25,200);
    drag=NULL;
    file_menu=menu=0;
    for (int i=0;i<count;i++) {
        Window *v=order[i];
        if (v->maximized) {
            v->w=W;
            v->h=BAR;
        } else if (v->w0>0) {
            v->x=v->x0; v->y=v->y0; v->w=v->w0; v->h=v->h0;
            fit(&v->x,&v->y,&v->w,&v->h);
        } else if (v->type==SETTINGS && v->x==(old_w-v->w)/2 && v->y==(old_bar-v->h)/2) {
            v->x=(W-v->w)/2;
            v->y=(BAR-v->h)/2;
        } else fit(&v->x,&v->y,&v->w,&v->h);
        dispatch(v,RESIZE,0,0);
    }
    cursor(ARROW);
    dirty=1;
}

static void cycle(void) {
    if (!count) return;
    Window *v=front();
    int i=v?v-windows:0;
    do i=(i+1)%WINDOWS; while (!windows[i].used);
    activate(windows+i);
}

static int tray(int item) {
    return W-5-54*prefs.show[SHOW_TIME]-(item!=SHOW_TIME?27*prefs.show[SHOW_SOUND]:0)
           -(item==SHOW_NETWORK?27*prefs.show[SHOW_NETWORK]:0);
}

static int tab_width(void) {
    if (prefs.show[ICONS_ONLY]) return 36;
    return count?min(132,(tray(SHOW_NETWORK)-93)/count):132;
}

static int item_y(int i) {
    return MENU_Y+7+i*29+(i>=menu_count-4?9:0)+(i>=menu_count-2?11:0);
}

static int menu_row(int x,int y) {
    for (int i=0;i<menu_count;i++)
        if (inside(x,y,12,item_y(i),192,29)) return i;
    return -1;
}

static void taskbar(Window *active) {
    rect(0,BAR,W,29,TRAY);
    rect(0,BAR,W,1,27);
    if (menu) tile(3,BAR+3,75,24,SHADOW,2);
    label(15,BAR+7,"P",ACCENT,12,1);
    label(23,BAR+7,"ekOS",LIGHT,48,1);
    rect(82,BAR+6,1,18,38);
    int w=tab_width(),x=89;
    for (int i=0;i<WINDOWS;i++) {
        Window *v=windows+i;
        if (!v->used) continue;
        if (active==v) {
            tile(x,BAR+3,w-4,24,FACE,2);
            rect(x+5,BAR+26,w-14,2,ACCENT);
        }
        if (v->type==ABOUT) logo(x+10,BAR+9,1,active==v?SEA:ACCENT,RIM,5);
        else icon(x+8,BAR+7,v->icon,1);
        if (prefs.show[ICONS_ONLY]) { x+=w; continue; }
        const char *name=v->title;
        if (v->type==CLIENT && count<=3) {
            const char *suffix=strstr(v->title,"  -  ");
            if (suffix) name=suffix+5;
        }
        char title[sizeof(v->title)];
        short_name(title,name,w-38);
        label(x+31,BAR+7,title,active==v?INK:v->hidden?29:LIGHT,w-35,0);
        x+=w;
    }
    if (prefs.show[SHOW_NETWORK]) network_icon(tray(SHOW_NETWORK)+10,BAR+7);
    if (prefs.show[SHOW_SOUND]) {
        x=tray(SHOW_SOUND)+9;
        rect(x,BAR+13,3,5,LIGHT);
        for (int i=0;i<5;i++) rect(x+3+i,BAR+13-i,1,5+2*i,LIGHT);
        if (audible) {
            rect(x+10,BAR+13,1,5,LIGHT);
            rect(x+12,BAR+11,1,9,LIGHT);
        } else line(x-1,BAR+20,x+14,BAR+7,ACCENT);
    }
    if (prefs.show[SHOW_TIME]) {
        char clock[12];
        snprintf(clock,sizeof(clock),"%02u:%02u",minute/60%24,minute%60);
        mono(W-53,BAR+7,clock,LIGHT,44,0);
    }
    if (!menu) return;
    panel(6,MENU_Y,204,BAR-5-MENU_Y,CANVAS);
    for (int i=0;i<menu_count;i++) {
        int type=menu_items[i],y=item_y(i);
        if (type==SETTINGS || type==LOGOUT) rect(18,y-5,180,1,EDGE);
        if (selected==i) tile(12,y,192,29,TINT,2);
        if (type==PIN1 || type==PIN2) {
            const Favorite *pin=prefs.pin+(type-PIN1);
            icon(21,y+6,pin->icon,1);
            label(51,y+7,pin->title,INK,151,0);
            continue;
        }
        if (type==POWER) {
            static const unsigned char edge[]={2,1,1,0,0,0,1,1,2,3};
            for (int j=0;j<10;j++) {
                rect(22+edge[j],y+10+j,2,2,INK);
                rect(34-edge[j],y+10+j,2,2,INK);
            }
            rect(26,y+20,6,1,INK);
            rect(28,y+6,2,8,22);
        }
        else icon(21,y+6,type==LOGOUT?ICON_EXIT:kinds[type].icon,1);
        label(51,y+7,type==POWER?"Питание":type==LOGOUT?"В консоль":kinds[type].title,INK,151,0);
    }
}

static void draw(void) {
    clip(0,0,W,BAR);
    shortcuts=draw_desktop(desktop);
    if (desktop>=shortcuts) desktop=-1;
    Window *active=desktop_focus?NULL:front();
    for (int i=0;i<count;i++) {
        Window *v=order[i];
        if (v->type==CLIENT) dispatch(v,FOCUS,active==v,0);
        if (v->hidden) continue;
        frame(v,active==v);
        clip(v->x+1,v->y+25,v->w-2,v->h-26);
        dispatch(v,DRAW,active==v,0);
        clip(0,0,W,BAR);
    }
    clip(0,0,W,H);
    /* Простое перемещение окон не затрагивает полосу задач */
    if (dirty || !moved) taskbar(active);
    drop_draw();
    if (file_menu) file_menu_draw();
    if (file_dialog()) file_dialog_draw();
    if (copying()) copy_draw();
    if (dialog.text[0]) draw_dialog();
    dirty=moved=0;
}

void refresh_desktop(void) {
    draw();
    flip();
}

static void menu_select(int i) {
    menu=0;
    if (i<0 || i>=menu_count) return;
    if (menu_items[i]==PIN1 || menu_items[i]==PIN2) open_program(prefs.pin[menu_items[i]-PIN1].path);
    else if (menu_items[i]==LOGOUT) leaving=LOGOUT;
    else if (menu_items[i]==POWER) {
        choose_action("Питание","Отмена","Перезагрузить","Выключить",power_choice);
        power_box=1;
        dialog.chosen=2;
    }
    else open_window(menu_items[i]);
}

static void press(int x,int y,int twice) {
    dirty=1;
    if (dialog.text[0]) { dialog_press(x,y,twice); return; }
    stop_binding();
    if (inside(x,y,3,BAR+2,79,26)) { toggle_menu(0); return; }
    if (menu) {
        menu=0;
        int item=menu_row(x,y);
        if (item>=0) menu_select(item);
        return;
    }
    if (y>=BAR) {
        if (x>=89 && x<tray(SHOW_NETWORK)) {
            int tab=(x-89)/tab_width();
            for (int i=0;i<WINDOWS;i++) if (windows[i].used && !tab--) {
                Window *v=windows+i;
                if (!desktop_focus && front()==v) v->hidden=1;
                else activate(v);
                break;
            }
        } else if (prefs.show[SHOW_TIME] && x>=tray(SHOW_TIME)) {
            update_favorites();
            if (prefs.clock.available) open_program(prefs.clock.path);
        } else if (prefs.show[SHOW_SOUND] && x>=tray(SHOW_SOUND)) sound_settings();
        else if (prefs.show[SHOW_NETWORK] && x>=tray(SHOW_NETWORK)) network_settings();
        return;
    }
    for (int i=count-1;i>=0;i--) {
        Window *v=order[i];
        int u=x-v->x,t=y-v->y,w=v->w,h=v->h;
        if (v->hidden || !inside(u,t,0,0,w,h)) continue;
        int was_active=v==front();
        activate(v);
        if (inside(u,t,w-64,4,61,17) && (v->type!=ABOUT || u>=w-22)) {
            int button=(u-w+64)/21;
            if (!button) v->hidden=1;
            else if (button==1) maximize(v);
            else request_close(v);
        } else if (t<24 && twice && was_active) maximize(v);
        else if (!v->maximized && (t<24 || (v->type!=ABOUT && u>w-15 && t>h-15))) {
            drag=v;
            resizing=t>=24;
            offset_x=resizing?x-w:u;
            offset_y=resizing?y-h:t;
        } else {
            if (v->type==CLIENT || v->type==SETTINGS) tracking=v;
            dispatch(v,twice&&was_active?DOUBLE:PRESS,u,t);
        }
        return;
    }
    desktop_focus=1;
    desktop=shortcut_at(x,y);
    if (twice && desktop>=0) shortcut_open(desktop);
    else if (desktop>=0) desktop_drag(desktop,x,y);
}

static int shape_at(int x,int y) {
    if (dropping()) return MOVE;
    if (copying()) return ARROW;
    if (drag) return resizing?DIAGONAL:MOVE;
    if (modal() && PICKER) return inside(x,y,DX+102,DY+213,302,22)?IBEAM:ARROW;
    if (modal() && REPLACE) return inside(x,y,RX+101,RY+38,243,51)?IBEAM:ARROW;
    if (dialog.text[0]) return dialog.input && inside(x,y,DX+12,DY+54+dialog.extra,DW-24,21)?IBEAM:ARROW;
    if (menu || file_menu) return ARROW;
    for (int i=count-1;i>=0;i--) {
        Window *v=order[i];
        int u=x-v->x,t=y-v->y;
        if (v->hidden || !inside(u,t,0,0,v->w,v->h)) continue;
        if (!v->maximized && v->type!=ABOUT && u>v->w-15 && t>v->h-15) return DIAGONAL;
        if (t>=24 && v->type==TERM) return IBEAM;
        if (t>=24 && v->type==CLIENT) return client_cursor(v,u,t);
        break;
    }
    return ARROW;
}

static void mouse(const d2_mouse_event *e) {
    int x=e->x,y=e->y,clicked=(e->buttons&65535)&~buttons;
    buttons=e->buttons&65535;
    modifiers=e->buttons&~65535u;
    if (!dialog.text[0] && copying()) {
        if (clicked&1) copy_input(0,x,y);
        return;
    }
    if (!dialog.text[0] && file_dialog()) {
        if (clicked&1) {
            int twice=last_click && now-last_click<425 && abs(last_x-x)<=4 && abs(last_y-y)<=4;
            last_click=twice?0:now;
            last_x=x;
            last_y=y;
            file_dialog_input(0,x,y,twice);
        }
        return;
    }
    drop_input(x,y,buttons&1);
    if (dropping() || modifiers) last_click=0;
    static int adjusted;
    if (!(buttons&1)) {
        int side=W/2-10;
        if (drag && !resizing && (x<4 || x>=W-4) &&
            (drag->type==FILES || drag->type==TERM || (drag->type==CLIENT && client_fits(drag,side)))) {
            drag->x=x<4?6:W/2+2;
            drag->y=7;
            drag->w=side;
            drag->h=H-44;
            dispatch(drag,RESIZE,0,0);
            adjusted=1;
            dirty=1;
        }
        if (drag && adjusted) save_geometry(drag);
        adjusted=0;
        drag=NULL;
    }
    if (tracking) {
        Window *v=tracking;
        if (!(buttons&1)) tracking=NULL;
        dispatch(v,tracking?TRACK:RELEASE,x-v->x,y-v->y);
    }
    int found=modal() || menu || file_menu;
    for (int i=count-1;i>=0;i--) {
        Window *v=order[i];
        int hot=0;
        if (!found && !v->hidden && inside(x,y,v->x,v->y,v->w,v->h)) {
            found=1;
            if (inside(x,y,v->x+v->w-64,v->y+4,61,17)) hot=1+(x-v->x-v->w+64)/21;
        }
        if (hot!=v->hot) { v->hot=hot; dirty=1; }
    }
    int style=shape_at(x,y);
    if (style!=shape) cursor(style);
    if (modal() && PICKER && e->wheel) picker_scroll(e->wheel);
    if (file_menu) {
        file_menu_input(0,x,y,clicked);
        return;
    }
    if ((clicked&2) && !dialog.text[0] && !menu && !drag && y<BAR) {
        last_click=0;
        Window *v=window_at(x,y);
        if (!v) {
            desktop_focus=1;
            desktop=shortcut_at(x,y);
            desktop_context(x,y,desktop);
        } else if (v->type==FILES) {
            activate(v);
            file_context(v,x,y);
        }
    } else if (clicked&1) {
        int twice=last_click && now-last_click<425 && abs(last_x-x)<=4 && abs(last_y-y)<=4;
        last_click=twice || modifiers?0:now;
        last_x=x;
        last_y=y;
        press(x,y,twice);
    } else if (drag) {
        Window *v=drag;
        adjusted=1;
        if (resizing) {
            v->w=clamp(x-offset_x,kinds[v->type].minw,W-v->x);
            v->h=clamp(y-offset_y,kinds[v->type].minh,BAR-v->y);
            dispatch(v,RESIZE,0,0);
            dirty=1;
        } else {
            int u=clamp(x-offset_x,0,W-v->w),t=clamp(y-offset_y,0,BAR-v->h);
            if (v->x!=u || v->y!=t) moved=1;
            v->x=u;
            v->y=t;
        }
    } else if (!dialog.text[0] && menu) {
        int i=menu_row(x,y);
        if (i!=selected) { selected=i; dirty=1; }
    } else if (e->wheel && !dialog.text[0]) {
        for (int i=count-1;i>=0;i--) {
            Window *v=order[i];
            if (v->hidden || !inside(x,y,v->x,v->y,v->w,v->h)) continue;
            dispatch(v,WHEEL,e->wheel,0);
            dirty=1;
            break;
        }
    }
}

static void keyboard(int k) {
    dirty=1;
    if (dialog.text[0]) {
        if (k==27 || k==13) answer(k==13);
        else if (REPLACE) {
            if (k==9) dialog.chosen=(dialog.chosen+1)%5;
            else if (dialog.chosen<2) input_key(dialog.chosen?&dialog.second:&dialog.field,k);
            else if (k==' ') answer(1);
        }
        else if (dialog.choice) {
            if (k==9 || k==D2_RIGHT_ARROW) dialog.chosen=(dialog.chosen+1)%3;
            if (k==D2_LEFT_ARROW) dialog.chosen=(dialog.chosen+2)%3;
        } else if (PICKER) picker_key(&dialog.field,k);
        else if (dialog.input) input_key(&dialog.field,k);
        return;
    }
    if (copying()) { copy_input(k,0,0); return; }
    if (file_dialog()) { file_dialog_input(k,0,0,0); return; }
    if (k==27 && dropping()) { cancel_drag(); return; }
    if (file_menu) { file_menu_input(k,0,0,0); return; }
    Window *v=front();
    if (v && v->type==SETTINGS && bind_key(k)) return;
    if (k==prefs.key[MENU_KEY]) { toggle_menu(1); return; }
    if (menu) {
        if (k==27) menu=0;
        else if (k==D2_DOWN_ARROW) selected=(selected+1)%menu_count;
        else if (k==D2_UP_ARROW) selected=(selected<=0?menu_count:selected)-1;
        else if (k==13 && selected>=0) menu_select(selected);
        return;
    }
    if (k==prefs.key[SWITCH_KEY]) cycle();
    else if (k==prefs.key[HELP_KEY]) open_guide(v?v->type:-1);
    else if (k==prefs.key[CLOSE_KEY] && v) request_close(v);
    else if (k==prefs.key[TERM_KEY]) open_window(TERM);
    else if (k==prefs.key[FILES_KEY]) open_window(FILES);
    else if (k==prefs.key[LAUNCH_KEY] && *prefs.launch.path) open_program(prefs.launch.path);
    else if (k==D2_F3 && (desktop_focus || !v)) open_window(JOBS);
    else if (desktop_focus || desktop>=0 || !v) {
        if (k==D2_F5) { load_settings(); folder_changed(); }
        else if (k==22 || k==D2_F7 || k==3 || k==24 || k==D2_F2 || k==D2_DELETE || k==16)
            desktop_action(desktop,k);
        else if (!shortcuts) return;
        else if (k==13 && desktop>=0) shortcut_open(desktop);
        else if (k==D2_DOWN_ARROW || k==9) desktop=(desktop+1)%shortcuts;
        else if (k==D2_UP_ARROW) desktop=desktop<=0?shortcuts-1:desktop-1;
        else if (k==27) desktop=-1;
    } else dispatch(v,KEY,k,0);
}

void desktop_input(void) {
    buttons=0;
    cancel_drag();
    drag=tracking=NULL;
    last_click=0;
    load_pointers(POINTER_COUNT);
    cursor(ARROW);
    d2_text_clipboard();
    dirty=1;
}

int main(void) {
    system_drive=d2_request(D2_BOOT_DRIVE,0,0,0,NULL,0,0);
    load_layout();
    load_settings();
    char cmd[LINE];
    int args=d2_arguments(cmd,sizeof(cmd));
    if (args>0 && !strcmp(cmd,"/start")) splash();
    desktop_input();
    if (args>0 && !strcmp(cmd,"/start")) run_startup();
    else if (args>0) {
        char *arg=strchr(cmd,'\n');
        if (arg) *arg++=0;
        execute(cmd,arg?arg:"",0,0);
    }
    unsigned tick=0,audio_tick=0;
    while (!quitting) {
        now=d2_millis();
        if (copying() && !*dialog.text) copy_tick();
        d2_mouse_event event;
        while (!quitting && d2_mouse(&event)>0) mouse(&event);
        for (int i=0;i<64 && !quitting;i++) {
            int k=d2_getkey();
            if (k<=0) break;
            keyboard(k);
        }
        if (quitting) break;
        if (leaving) end_session();
        else if (!modal()) run_rules();
        if (!tick || !((now-tick)&0x40000000u)) {
            if (!leaving && !modal() && d2_request(D2_POWER,D2_POWER_BUTTON,0,0,NULL,0,0)==1)
                leaving=D2_POWER_OFF;
            network_tick();
            if (prefs.show[SHOW_SOUND] && now-audio_tick>=500) { audio_tick=now; refresh_sound(); }
            unsigned clock=d2_epoch();
            unsigned m=clock==~0u?now/60000:clock/60;
            if (m!=minute) { dirty=1; minute=m; }
            for (int i=0;i<WINDOWS;i++)
                if (windows[i].used) dispatch(windows+i,TICK,0,0);
            tick=(now+40)&0x7fffffffu;
        }
        if (dirty || moved) {
            draw();
            int result=flip();
            if (result<0 && result!=D2_UNAVAILABLE) return 1;
        } else if (!copy_running()) d2_sleep_ms(16);
    }
    return 0;
}
