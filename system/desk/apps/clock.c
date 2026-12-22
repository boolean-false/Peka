#include <desk.h>
#include <stdio.h>

static void duration(char *text,unsigned elapsed) {
    if (elapsed>=3600000)
        snprintf(text,32,"%u:%02u:%02u.%u",elapsed/3600000,elapsed/60000%60,elapsed/1000%60,elapsed/100%10);
    else snprintf(text,32,"%02u:%02u.%u",elapsed/60000,elapsed/1000%60,elapsed/100%10);
}

static int show(unsigned t,unsigned elapsed,int running) {
    desk_view v;
    char text[48];
    desk_begin(&v,"Часы",216,120);
    desk_rect(&v,6,6,204,44,DESK_TEAL);
    if (t==~0u) strcpy(text,"Часы недоступны");
    else snprintf(text,sizeof(text),"%02u:%02u:%02u  UTC",t/3600%24,t/60%60,t%60);
    desk_label(&v,56,20,text,DESK_LIGHT);
    duration(text,elapsed);
    desk_label(&v,18,61,"Секундомер",DESK_INK);
    desk_add(&v,DESK_MONO,0,202-8*strlen(text),61,8*strlen(text),16,text,DESK_INK);
    desk_button(&v,1,6,88,98,running?"Пауза":"Старт");
    desk_button(&v,2,112,88,98,"Сброс");
    return desk_show(&v);
}

int main(void) {
    unsigned started=0,base=0,last=~0u,second=~0u;
    int running=0,drawn=0;
    for (;;) {
        unsigned now=d2_millis(),elapsed=base+(running?((now-started)&0x7fffffffu):0);
        desk_event e;
        int n=desk_poll(&e);
        if (n<0) return 1;
        if (n>0) {
            if (e.kind==DESK_KEY && e.value==27) return 0;
            if (e.kind==DESK_KEY && e.value==3) {
                char text[32];
                duration(text,elapsed);
                d2_clip_set(text,strlen(text));
            } else if ((e.kind==DESK_CLICK && e.value==1) || (e.kind==DESK_KEY && (e.value==' ' || e.value==13))) {
                running=!running;
                base=elapsed;
                started=now;
            } else if ((e.kind==DESK_CLICK && e.value==2) || (e.kind==DESK_KEY && e.value==D2_DELETE)) {
                base=elapsed=0;
                started=now;
                running=0;
            }
        }
        unsigned wall=d2_epoch(),next=elapsed/100;
        if (!drawn || n || next!=last || wall!=second) {
            if (show(wall,elapsed,running)<0) return 1;
            last=next;
            second=wall;
            drawn=1;
        }
        if (!n) d2_sleep_ms(running?100-elapsed%100:90);
    }
}
