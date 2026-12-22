/* Нативный эталон - тот же гостевой код и только замена устройств */
#include <stdio.h>
#include <stdlib.h>
#include "d2.h"
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

d2_u32 d2_native_screen[D2_WIDTH*D2_HEIGHT];

int d2_sys(int port, int value) {
    static int frames;
    switch (port) {
        case D2_SERIAL:
            fputc(value, stderr);
            return 0;
        case D2_PRESENT:
#ifdef _WIN32
            if (frames==0) _setmode(_fileno(stdout),_O_BINARY);
#endif
            if (value!=D2_SCREEN) abort();
            if (fwrite(d2_native_screen, 1, sizeof(d2_native_screen), stdout)!=sizeof(d2_native_screen)) abort();
#ifdef D2_FULL_TURN
            return ++frames>=256;
#else
            return ++frames>=3;
#endif
        case D2_BUTTONS:
#ifdef D2_FULL_TURN
            return 0;
#else
            return frames==1 ? D2_RIGHT : D2_LEFT;
#endif
        default:
            abort();
    }
}
