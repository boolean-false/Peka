// @window
/* В таблице один период. Один генератор для графика и двух каналов потока */
#include <desk.h>
#include <stdio.h>
#include <math.h>

enum { W=192,H=72,RATE=16000,FRAMES=512 };
static desk_canvas scope;
static short table[256],samples[FRAMES*2];
static unsigned char pixels[H][W];
static int freq=220,wave,playing,mic;
static short input[4096],trace[W];
static unsigned phase;
static const char *status="Пауза";

static void generate(void) {
    for (int i=0;i<256;i++) {
        int value=i<128?i-64:191-i;
        if (wave==0) table[i]=4900*sin(i*6.28318530718/256);
        else if (wave==1) table[i]=value*76;
        else table[i]=i<128?3300:-3300;
    }
}

static void stop(void) {
    if (playing) {
        d2_pcm_close();
        d2_audio_release();
    }
    if (mic) {
        d2_capture_close();
        d2_audio_release();
        mic=0;
    }
    playing=0;
    status="Пауза";
}

static void microphone(void) {
    if (mic) { stop(); return; }
    stop();
    int caps=d2_audio_acquire();
    if (caps<0 || !(caps&D2_AUDIO_INPUT) || d2_capture_open()<0) {
        if (caps>=0) { d2_capture_close(); d2_audio_release(); }
        status=caps==-16?"Занято":"Нет входа";
        return;
    }
    mic=1;
    status="Запрос";
    for (int i=0;i<W;i++) trace[i]=0;
}

static int listen(void) {
    int rate=d2_capture_rate();
    if (!rate) return 0;
    int channels=d2_capture_channels();
    if (rate>0 && (channels==1 || channels==2)) {
        int count=d2_capture_read(input,4096/channels);
        if (count>=0) {
            if (!count) return 0;
            status="Вход";
            for (int i=0;i<W;i++) trace[i]=input[(i*count/W)*channels];
            return 1;
        }
    }
    stop();
    status=rate==-13?"Отказ":"Нет входа";
    return 1;
}

static void toggle(void) {
    if (mic) stop();
    if (playing) { stop(); return; }
    int caps=d2_audio_acquire();
    if (caps<0 || !(caps&D2_AUDIO_STREAM)) {
        if (caps>=0) d2_audio_release();
        status=caps==-16?"Занято":"Нет PCM";
        return;
    }
    playing=1;
    phase=0;
    status="Стерео";
}

static int pump(void) {
    int pending=d2_pcm_pending();
    if (pending>RATE/13) return 0;
    if (pending>=0) {
        for (int i=0;i<FRAMES;i++) {
            int p=(phase+i*freq)*256/RATE;
            samples[i*2]=table[p&255];
            samples[i*2+1]=table[(p+32)&255];
        }
        int n=d2_pcm_write(RATE,samples,FRAMES);
        if (n>=0) { phase=(phase+freq*n)%RATE; return 0; }
    }
    stop();
    status="Нет PCM";
    return 1;
}

static int show(void) {
    desk_view *v=&scope.view;
    desk_begin(v,"Осциллограф",400,217);
    v->features=DESK_ILLUSTRATION|DESK_ON_FOCUS;
    const char *names[]={"Синус","Треугольник","Меандр"};
    for (int i=0;i<3;i++) desk_control(v,DESK_BUTTON,1+i,8+i*98,5,94,names[i],!mic && i==wave);
    desk_label(v,322,8,status,DESK_SLATE);
    char text[48];
    snprintf(text,sizeof(text),"%d Гц",freq);
    if (mic) desk_label(v,10,192,"Вход PCM",DESK_INK);
    else {
        desk_button(v,4,8,189,29,"-");
        desk_label(v,47,192,text,DESK_INK);
        desk_button(v,5,111,189,29,"+");
    }
    desk_control(v,DESK_BUTTON,7,152,189,120,mic?"Остановить":"Микрофон",mic);
    desk_button(v,6,282,189,110,playing?"Пауза":"Звук");
    scope.x=8; scope.y=34;
    scope.cols=W; scope.rows=H; scope.w=W*2; scope.h=H*2;
    for (int x=0;x<W;x++) for (int y=0;y<H;y++)
        pixels[y][x]=x%16==0 || y%12==0?40:27;
    for (int ch=mic?0:1;ch>=0;ch--) {
        int prev=0;
        for (int x=0;x<W;x++) {
            int p=(x*freq*256/8000+ch*32)&255;
            int y=H/2-(mic?trace[x]/960:table[p]/180);
            if (x==0) prev=y;
            for (;;) {
                pixels[prev][x]=ch?31:12;
                if (prev==y) break;
                prev+=prev<y?1:-1;
            }
        }
    }
    return desk_bitmap(&scope,&pixels[0][0]);
}

int main(void) {
    generate();
    int dirty=1;
    for (;;) {
        if (mic && listen()) dirty=1;
        if (playing && pump()) dirty=1;
        if (dirty && show()<0) break;
        dirty=0;
        desk_event e;
        int n=desk_poll(&e);
        if (n<0) break;
        if (!n) { d2_sleep_ms(playing?12:30); continue; }
        int k=e.value;
        if (e.kind==DESK_FOCUS && !k && mic) { stop(); dirty=1; continue; }
        if (e.kind==DESK_KEY) {
            if (k==27) break;
            k=d2_command_key(k)=='m'?7:k==' '?6:k=='-'?4:k=='+' || k=='='?5:0;
        } else if (e.kind!=DESK_CLICK) continue;
        if (k==7) microphone();
        if (mic && k>=1 && k<=3) stop();
        if (k>=1 && k<=3) { wave=k-1; generate(); }
        if (k==4 && freq>55) freq/=2;
        if (k==5 && freq<1760) freq*=2;
        if (k==6) toggle();
        dirty=1;
    }
    stop();
    return 0;
}
