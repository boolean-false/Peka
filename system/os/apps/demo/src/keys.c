// @window
/* Два оператора на голос. За нотой идёт отпускание, затем карта снова свободна */
#include <desk.h>
#include <stdio.h>

static desk_view panel;
static int instrument,octave=4,last=-1,owned;
static unsigned time_start;
static const char *status="Выберите ноту";
static const char *names[]={"Клавиши","Звон","Духовые"};
static const char layout[]="awsedftgyhujk";
static const int white[]={0,2,4,5,7,9,11,12};

static void release(void) {
    if (owned) d2_audio_release();
    owned=0;
}

static const char *play(int offset) {
    /* Каждый тембр занимает 36 байт. Первый оператор модулирует второй */
    static const unsigned char bank[3][36]={
        {0,0,128,0, 2,0xf6,0x68,0,0,29,2, 0,0xc4,0x46,0,0,6},
        {0,0,128,0, 3,0xf6,0x59,0,0,19,0, 0,0xe4,0x45,0,0,8},
        {0,0,128,0, 1,0x95,0x56,0,0,32,1, 0,0x94,0x45,0,0,9}
    };
    unsigned key=(octave+1)*12+offset;
    unsigned events[]={0,0x00600090u+(key<<8),55,0x80u+(key<<8)};
    d2_fm_score score={1,100,88,(unsigned)bank[instrument],1,(unsigned)events,2};
    int caps=d2_audio_acquire();
    if (caps<0) return caps==-16?"Звук занят":"Нет звуковой карты";
    owned=1;
    if (!(caps&D2_AUDIO_FM)) { release(); return "Нужна D2 Sound FM"; }
    if (d2_sys(D2_FM_PLAY,(int)&score)<0) { release(); return "Ошибка воспроизведения"; }
    return names[instrument];
}

static void piano_key(int note,int x,int y,int w,int h,int black) {
    int ink=black?DESK_LIGHT:DESK_INK;
    int bg=black?27:DESK_PAPER;
    char label[2]={(char)(layout[note]-32),0};
    desk_add(&panel,DESK_RECT,100+note,x,y,w,h,"",note==last?DESK_ACCENT:bg);
    desk_label(&panel,x+w/2-3,y+h-21,label,note==last?DESK_INK:ink);
}

static int paint(void) {
    desk_begin(&panel,"Синтезатор",404,205);
    char text[48];
    for (int i=0;i<3;i++) {
        desk_control(&panel,DESK_BUTTON,1+i,10+86*i,9,82,names[i],i==instrument);
    }
    snprintf(text,sizeof(text),"Октава %d",octave);
    desk_label(&panel,301,11,text,DESK_SLATE);
    desk_button(&panel,4,271,9,25,"-");
    desk_button(&panel,5,368,9,25,"+");
    desk_rect(&panel,9,40,386,127,27);
    desk_rect(&panel,10,41,384,4,33);
    for (int i=0;i<8;i++) piano_key(white[i],11+48*i,46,46,117,0);
    for (int i=0;i<7;i++) if (i!=2 && i!=6) piano_key(white[i]+1,44+48*i,45,29,72,1);
    desk_label(&panel,11,178,status,DESK_SLATE);
    if (last>=0) {
        static const char *notes[]={"До","До ♯","Ре","Ре ♯","Ми","Фа","Фа ♯","Соль","Соль ♯","Ля","Ля ♯","Си"};
        snprintf(text,sizeof(text),"%s %d",notes[last%12],octave+last/12);
        desk_label(&panel,310,178,text,DESK_NAVY);
    }
    return desk_show(&panel);
}

int main(void) {
    int dirty=1;
    for (;;) {
        unsigned age=(d2_millis()-time_start)&0x7fffffffu;
        if (last>=0 && age>285) { last=-1; dirty=1; }
        if (owned && age>920) release();
        if (dirty && paint()<0) break;
        dirty=0;
        desk_event e;
        int n=desk_poll(&e);
        if (n<0) break;
        if (!n) { d2_sleep_ms(owned?10:21); continue; }
        int note=-1,k=e.value;
        if (e.kind==DESK_KEY) {
            if (k==27) break;
            k=d2_command_key(k);
            for (int i=0;layout[i];i++) if (k==layout[i]) note=i;
            if (k=='-' && octave>1) octave--;
            if ((k=='+' || k=='=') && octave<7) octave++;
            if (k>='1' && k<='3') instrument=k-'1';
        }
        if (e.kind==DESK_CLICK) {
            if (k>=100 && k<=112) note=k-100;
            if (k>0 && k<=3) instrument=k-1;
            if (k==4 && octave>1) octave--;
            if (k==5 && octave<7) octave++;
        }
        if (note>=0) {
            last=note;
            time_start=d2_millis();
            status=play(note);
        } else status=names[instrument];
        dirty=1;
    }
    release();
    return 0;
}
