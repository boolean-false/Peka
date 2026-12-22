/* Заставка запускается из autoexec только при входе в систему */
#include "ui.h"

static void chime(void) {
    if (d2_sys(D2_AUDIO_CAPS,0)<=0) return;
    FILE *f=fopen(system_drive?"C:/SYS/START.PCM":"A:/SYS/START.PCM","rb");
    if (!f) return;
    enum { SAMPLES=22400 };
    unsigned char *data=malloc(SAMPLES);
    if (data && fread(data,1,SAMPLES,f)==SAMPLES) {
        unsigned sound[]={0,16000,SAMPLES,D2_ADDR(data)};
        if (!d2_sys(D2_SOUND_LOAD,D2_ADDR(sound))) d2_sys(D2_SOUND_PLAY,0x80800000u);
    }
    free(data);
    fclose(f);
}

void splash(void) {
    d2_input_mode(D2_INPUT_ESCAPE);
    clip(0,0,W,H);
    rect(0,0,W,H,NIGHT);
    int x=W/2-85,y=H/2-21;
    logotype(x,y,5,TERM_INK);
    for (int i=0;i<6;i++) {
        tile(x+35*i,y+48,5,3,i==5?ACCENT:MINT_INK,1);
        flip();
        if (!i) chime();
        d2_sleep_ms(i==5?185:85);
    }
}
