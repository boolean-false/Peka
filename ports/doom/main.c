/* Один порт с двумя способами запуска - с диска ОС и через стенд разработчика */
#include <stdio.h>
#include <stdlib.h>
#include <d2fs.h>
#ifdef D2_DISK
#include <d2_os.h>
#include <string.h>
#include <unistd.h>
int d2_status;
#endif
#include "d2.h"
#include "../keys.h"
#include "doomdef.h"
#include "doomstat.h"
#include "d_main.h"
#include "i_system.h"
#include "i_video.h"
#include "m_argv.h"

static unsigned previous;
static unsigned start;

void I_Init(void) {}

void I_InitGraphics(void) {
#if !defined(D2_TIMEDEMO) && !defined(D2_PLAYDEMO)
    d2_input_mode(D2_INPUT_ESCAPE|D2_INPUT_RELATIVE);
#endif
    start = d2_millis();
}

static unsigned elapsed(void) {
    return (d2_millis() - start) & 0x7fffffffu;
}

static int ticks(unsigned ms) {
    return (int)((ms / 1000) * TICRATE + (ms % 1000) * TICRATE / 1000);
}

int I_GetTime(void) { return ticks(elapsed()); }

void I_WaitVBL(int n) {
    if (n > 0) d2_sleep_ms((n * 1000 + 69) / 70);
}

/* В двух циклах ожидания отдаём управление хосту до следующего тика */
void D2_WaitTic(int last) {
    unsigned ms = elapsed();
    if (ticks(ms) != last) return;
    unsigned next = ((last % TICRATE + 1) * 1000 + TICRATE - 1) / TICRATE;
    d2_sleep_ms(next - ms % 1000);
}

void I_StartFrame(void) {}

void I_StartTic(void) {
    static const byte keys[] = {
        KEY_UPARROW, KEY_DOWNARROW, KEY_LEFTARROW, KEY_RIGHTARROW,
        ',', '.', KEY_RCTRL, ' ', KEY_RSHIFT, KEY_ENTER, KEY_ESCAPE, KEY_TAB,
        '1', '2', '3', '4', '5', '6', '7', 'y', 'n',
        KEY_MINUS, KEY_EQUALS, KEY_PAUSE, KEY_RALT, KEY_BACKSPACE,
        KEY_F2, KEY_F3, KEY_F6, KEY_F9, KEY_F10
    };
    _Static_assert(D2_KEY_F10 == (1u << (sizeof(keys) - 1)), "Неверный размер таблицы клавиш");
    unsigned now = game_keys();
    unsigned changed = now ^ previous;
    previous = now;
#if !defined(D2_TIMEDEMO) && !defined(D2_PLAYDEMO)
    /* Один переход кнопок на тик, чтобы короткий клик дошёл до игры */
    d2_mouse_event mouse;
    if (d2_mouse(&mouse)==1) {
        event_t event = {ev_mouse, (int)mouse.buttons, mouse.x*4, -mouse.y*4};
        D_PostEvent(&event);
    }
#endif
    if (!changed) return;
    for (unsigned i = 0; i < sizeof(keys); ++i) {
        unsigned mask = 1u << i;
        if (!(changed & mask)) continue;
        event_t event = {(now & mask) ? ev_keydown : ev_keyup, keys[i], 0, 0};
        D_PostEvent(&event);
    }
}

int main(void) {
#ifdef D2_DISK
    static char line[256];
    static char *args[40]={"doom","-config","CONFIG.CFG"};
    int n=d2_arguments(line,sizeof(line));
#ifdef D2_SHAREWARE
    extern int unpack_shareware(void);
    if (!unpack_shareware()) I_Error("Ошибка распаковки Doom. Проверьте архив и место на диске");
#endif
    if (n<0 || access("DOOM1.WAD",R_OK)) I_Error("Нужен DOOM1.WAD в текущем каталоге");
    myargv=args;
    myargc=3;
    int start_level=1;
    char *p=line;
    while (*p && myargc<35) {
        while (*p==' ') p++;
        if (!*p) break;
        char *token=p;
        while (*p && *p!=' ') p++;
        if (*p) *p++=0;
        if (!strcmp(token,"-d2status")) { d2_status=1; continue; }
        if (!strcmp(token,"-title")) { start_level=0; continue; }
        if (!strcmp(token,"-warp") || !strcmp(token,"-loadgame")) start_level=0;
        args[myargc++]=token;
    }
    if (start_level) {
        args[myargc++]="-warp";
        args[myargc++]="1";
        args[myargc++]="1";
    }
    args[myargc]=NULL;
#else
    static char *args[] = {
        "d2",
#ifdef D2_TIMEDEMO
        "-timedemo", D2_TIMEDEMO,
#elif defined(D2_PLAYDEMO)
        "-playdemo", D2_PLAYDEMO,
#elif !defined(D2_TITLE)
        "-warp", "1", "1",
#endif
        NULL
    };
    static const char settings[] = "screenblocks 10\nmb_used 6\nuse_mouse 1\n"
#ifdef DOOM_AUDIO
        "snd_channels 8\n"
#endif
        ;
    if (d2_mount(".doomrc", settings, sizeof(settings)-1) < 0) I_Error("Ошибка настроек");
    if (d2_sys(D2_CLOCK_MS, 0) < 0) I_Error("Нет часов ПК");
    myargv = args;
    myargc = sizeof(args) / sizeof(*args) - 1;
    if (d2_mount_resource("doom1.wad", 0) < 0) I_Error("Не подключён doom1.wad");
#endif
    D_DoomMain();
    return 0;
}
