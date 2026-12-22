/* Однопользовательская платформа Peka */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "d2.h"
#include "doomdef.h"
#include "doomstat.h"
#include "i_system.h"
#include "i_video.h"
#include "i_net.h"
#include "i_sound.h"
#include "v_video.h"
#if defined(D2_TRACE) || defined(D2_DISK)
#include "p_local.h"
#endif

int mb_used = 2;
char *sndserver_filename = "";
static ticcmd_t command;
#ifdef D2_RGBA
static unsigned palette[256];
#endif

void I_Error(char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    exit(70);
}

#ifdef D2_DISK
extern int d2_status;
extern void M_SaveDefaults(void);
#endif
void I_Quit(void) {
#ifdef D2_DISK
    M_SaveDefaults();
#endif
    exit(0);
}
ticcmd_t *I_BaseTiccmd(void) { return &command; }

byte *I_AllocLow(int length) {
    byte *ptr = calloc(1, length);
    if (!ptr) I_Error("Нет памяти под %d байт", length);
    return ptr;
}

byte *I_ZoneBase(int *size) {
    if (mb_used < 1 || mb_used > 6) I_Error("Размер зоны вне диапазона");
    *size = mb_used * 1024 * 1024;
    return I_AllocLow(*size);
}

void I_UpdateNoBlit(void) {}

void I_SetPalette(byte *rgb) {
#ifdef D2_RGBA
    for (int i = 0; i < 256; ++i) {
        const byte *c = rgb + 3 * i;
        palette[i] = c[0] | c[1] << 8 | c[2] << 16 | 0xff000000u;
    }
#else
    if (d2_palette(rgb) < 0) I_Error("Ошибка палитры");
#endif
}

void I_FinishUpdate(void) {
#ifdef D2_DISK
    /* Необязательная диагностика. Событие только при смене боезапаса */
    static int last=-1;
    if (d2_status && players[consoleplayer].mo && players[consoleplayer].ammo[am_clip]!=last) {
        char event[64];
        last=players[consoleplayer].ammo[am_clip];
        snprintf(event,sizeof(event),"D2S %d %d %d\n",gameepisode,gamemap,last);
        for (char *p=event;*p;p++) d2_putc(*p);
    }
#endif
#ifdef D2_TRACE
    player_t *p = &players[consoleplayer];
    if (p->mo) {
        printf("D2T %d %d %d %u %d %d %d %d %d %d %d\n", gametic, p->mo->x, p->mo->y,
               p->mo->angle, p->ammo[am_clip], automapactive, menuactive, paused,
               p->cmd.forwardmove, p->cmd.sidemove, p->cmd.buttons);
    }
#endif
#ifdef D2_RGBA
    for (int i = 0; i < SCREENWIDTH * SCREENHEIGHT; ++i) D2_PIXELS[i] = palette[screens[0][i]];
    int status = d2_present();
#else
    int status = d2_present8(screens[0]);
#endif
    if (status < 0) I_Error("Ошибка экрана");
    if (status > 0) I_Quit();
}

void I_ReadScreen(byte *dest) {
    memcpy(dest, screens[0], SCREENWIDTH * SCREENHEIGHT);
}

void I_InitNetwork(void) {
    static doomcom_t local;
    doomcom = &local;
    doomcom->id = DOOMCOM_ID;
    doomcom->numnodes = doomcom->numplayers = doomcom->ticdup = 1;
    netgame = false;
}

void I_NetCmd(void) { I_Error("Сеть недоступна"); }

/* Эффекты и музыка используют отдельные интерфейсы */
void I_Tactile(int on, int off, int count) { (void)on; (void)off; (void)count; }
void I_SubmitSound(void) {}
#ifdef DOOM_AUDIO
#include "effects.inc"
#include "music.inc"
#else
void I_SetChannels(void) {}
int I_GetSfxLumpNum(sfxinfo_t *info) { (void)info; return -1; }
int I_SoundIsPlaying(int handle) { (void)handle; return 0; }
int I_StartSound(int id, int volume, int sep, int pitch, int priority) {
    (void)id; (void)volume; (void)sep; (void)pitch; (void)priority;
    return -1;
}
void I_UpdateSoundParams(int handle, int volume, int sep, int pitch) {
    (void)handle; (void)volume; (void)sep; (void)pitch;
}
void I_StopSound(int handle) { (void)handle; }
void I_SetMusicVolume(int volume) { (void)volume; }
int I_RegisterSong(void *data) { (void)data; return -1; }
void I_PlaySong(int handle, int loop) { (void)handle; (void)loop; }
void I_PauseSong(int handle) { (void)handle; }
void I_ResumeSong(int handle) { (void)handle; }
void I_StopSong(int handle) { (void)handle; }
void I_UnRegisterSong(int handle) { (void)handle; }
#endif
