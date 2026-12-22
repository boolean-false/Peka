/* Список точек доступа читаем, когда открыта страница сети. Для значка
   на рабочем столе достаточно флагов адаптера */
#include "ui.h"
#include <d2_net.h>

enum { ROWS_WIFI=4 };
static d2_wifi_info rows[ROWS_WIFI];
static d2_net_info nic;
static int first,selected,count,more,missing,scan_pending,revision,joining_revision;
static unsigned next_status;
static char joining[32];

static void scan(void) {
    d2_wifi_info extra;
    revision=d2_wifi_revision();
    scan_pending=0;
    count=0;
    while (count<ROWS_WIFI && !d2_wifi_scan(first+count,&rows[count])) count++;
    if (!count && first) { first=0; scan(); return; }
    more=count==ROWS_WIFI && !d2_wifi_scan(first+count,&extra);
    selected=clamp(selected,0,max(0,count-1));
}

static void read_status(void) {
    d2_net_info value;
    int absent=d2_net_config(&value)<0;
    if (absent) memset(&value,0,sizeof(value));
    if (missing!=absent || value.flags!=nic.flags || strcmp(value.ip,nic.ip) ||
        (revision && !scan_pending && network_visible() && revision!=d2_wifi_revision())) dirty=scan_pending=1;
    missing=absent;
    nic=value;
    next_status=(now+1000)&0x7fffffffu;
}

void network_tick(void) {
    if (!next_status || !((now-next_status)&0x40000000u)) read_status();
}

static void signal(int x,int y,int c) {
    for (int i=0;i<4;i++) rect(x+i*4,y+12-i*3,3,4+i*3,c);
}

void network_icon(int x,int y) {
    if (nic.flags&D2_NET_WIFI) signal(x,y,MINT_INK);
    else {
        box(x,y+1,16,11,SELECT,LIGHT);
        rect(x+7,y+11,2,4,LIGHT);
        rect(x+4,y+14,8,2,LIGHT);
        if (nic.flags&D2_NET_LINK) rect(x+3,y+4,10,5,MINT_INK);
        else {
            line(x+9,y+8,x+16,y+15,23);
            line(x+16,y+8,x+9,y+15,23);
        }
    }
}

static void draw(int x,int y) {
    char text[96];
    const char *state=missing?"Плата недоступна":
        nic.flags&D2_NET_CONFLICT?"Две линии Ethernet":
        nic.flags&D2_NET_OVERLOAD?"Нужен роутер":
        nic.flags&D2_NET_WIFI?"Wi-Fi":nic.flags&D2_NET_LINK?"Ethernet":"Нет подключения";
    label(x,y,state,NAVY,168,1);
    mono(x+160,y,nic.ip,SLATE,153,0);
    snprintf(text,sizeof(text),"%s    %s",nic.name,
        nic.flags&D2_NET_ROUTES?"Несколько роутеров":
        nic.flags&D2_NET_GATEWAY?"Интернет по запросу":
        nic.flags&D2_NET_LINK?"Локальная сеть":"Выберите сеть Wi-Fi");
    label(x,y+23,text,SLATE,305,0);
    box(x,y+52,306,124,CANVAS,EDGE);
    for (int i=0;i<count;i++) {
        int t=y+54+i*30,active=i==selected;
        d2_wifi_info *r=rows+i;
        if (active) rect(x+2,t,302,30,TINT);
        signal(x+10,t+8,SEA);
        label(x+35,t+8,r->ssid,INK,158,active);
        const char *mode=r->flags&D2_WIFI_ACTIVE?"Подключено":
            r->flags&D2_WIFI_SAVED?"Сохранено":r->flags&D2_WIFI_LOCKED?"Пароль":"Открытая";
        label(x+199,t+8,mode,SLATE,104,0);
    }
    if (!count) {
        label(x+16,y+90,"Сетей Wi-Fi нет",NAVY,300,1);
        label(x+16,y+115,"Роутер не найден",SLATE,305,0);
    }
    if (first || more) {
        if (first) button(x,y+186,54,"<",0);
        if (more) button(x+62,y+186,54,">",0);
    }
    if (count) {
        int saved=rows[selected].flags&D2_WIFI_ASSOCIATED;
        button(x+150,y+186,156,saved?"Забыть сеть":"Подключить",1);
    }
    button(x,y+223,140,"Обновить",0);
    button(x+203,y+223,103,"Закрыть",0);
}

static void join(const char *password) {
    int rc=d2_wifi_join_at(joining,password,joining_revision);
    if (rc==-116) message("Список сетей изменился");
    else if (rc==-13) message("Неверный пароль Wi-Fi");
    else if (rc==-2) message("Сеть больше недоступна");
    else if (rc==-22) message("Пароль должен занимать до 32 байт");
    else if (rc) error_box(rc);
    read_status();
    scan();
    if (!rc && !(nic.flags&D2_NET_WIFI))
        message("Сеть сохранена. Отключите Ethernet,\nчтобы перейти на Wi-Fi.");
}

static void connect_selected(void) {
    if (!count) return;
    d2_wifi_info *r=rows+selected;
    if (r->flags&D2_WIFI_ASSOCIATED) {
        int rc=d2_wifi_forget_at(r->ssid,revision);
        if (rc && rc!=-116) error_box(rc);
        read_status();
        scan();
    } else {
        joining_revision=revision;
        strcpy(joining,r->ssid);
        if ((r->flags&D2_WIFI_LOCKED) && !(r->flags&D2_WIFI_SAVED)) {
            char title[112];
            snprintf(title,sizeof(title),"Пароль Wi-Fi   %s",joining);
            ask_password(title,join);
        } else join("");
    }
}

static void move(int delta) {
    if (delta<0 && selected>0) selected--;
    else if (delta>0 && selected+1<count) selected++;
    else if ((delta<0 && first) || (delta>0 && more)) {
        first+=delta;
        scan();
    }
}

void network_page(Window *v,int op,int a,int b) {
    if (op==OPEN) { first=selected=0; read_status(); scan(); }
    else if (op==DRAW) {
        if (scan_pending) scan();
        draw(a,b);
        return;
    }
    else if (op==WHEEL) move(a>0?-1:1);
    else if (op==KEY) {
        if (a==D2_F5) { read_status(); scan(); }
        else if (a==D2_UP_ARROW) move(-1);
        else if (a==D2_DOWN_ARROW) move(1);
        else if (a==13) connect_selected();
    } else if (op==PRESS || op==DOUBLE) {
        if (inside(a,b,0,223,140,21)) { read_status(); scan(); }
        else if (inside(a,b,203,223,103,21)) close_window(v);
        else if (inside(a,b,2,54,302,30*count)) {
            selected=(b-54)/30;
            if (op==DOUBLE && !(rows[selected].flags&D2_WIFI_ASSOCIATED)) connect_selected();
        } else if (inside(a,b,150,186,156,21) && op==PRESS) connect_selected();
        else if (inside(a,b,0,186,54,21) && first) { first=max(0,first-ROWS_WIFI); scan(); }
        else if (inside(a,b,62,186,54,21) && more) { first+=ROWS_WIFI; scan(); }
    }
    dirty=1;
}
