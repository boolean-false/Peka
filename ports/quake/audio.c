/* Обычный программный микшер игры выдаёт готовые стереопары */
#include "quakedef.h"
#include "d2.h"

enum { RATE=11025, CAPACITY=16384 };
static short ring[CAPACITY*2];
static int sent;
extern int soundtime;
static double start;

qboolean SNDDMA_Init(void) {
    int caps=d2_sys(D2_AUDIO_CAPS,0);
    if (caps<0 || !(caps&D2_AUDIO_STREAM)) return false;
    shm=&sn;
    memset(ring,0,sizeof(ring));
    sn=(dma_t){.gamealive=true,.soundalive=true,.channels=2,.samples=CAPACITY*2,
               .samplebits=16,.speed=RATE,.submission_chunk=1,.buffer=(byte *)ring};
    sent=0;
    start=Sys_FloatTime();
    return true;
}

int SNDDMA_GetDMAPos(void) {
    unsigned samples=(unsigned)((Sys_FloatTime()-start)*RATE);
    sn.samplepos=(samples&(CAPACITY-1))*2;
    return sn.samplepos;
}

void SNDDMA_Submit(void) {
    if (sent>paintedtime) sent=0;
    /* Просроченный участок кольца уже не относится к текущему звуку */
    if (sent<soundtime) sent=soundtime;
    if (paintedtime-sent>RATE/5) sent=paintedtime-RATE/5;
    while (sent<paintedtime) {
        int base=sent&(CAPACITY-1);
        int n=paintedtime-sent;
        if (n>CAPACITY-base) n=CAPACITY-base;
        int done=d2_pcm_write(RATE,ring+base*2,n);
        if (done<=0) break;
        sent+=done;
    }
}
void SNDDMA_Shutdown(void) {
    d2_pcm_close();
    shm=NULL;
}
