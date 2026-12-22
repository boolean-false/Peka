#ifndef D2_BOOT_H
#define D2_BOOT_H

#include "d2.h"

#define W D2_WIDTH
#define H D2_HEIGHT
#define SPLIT 122
#define RGB(r,g,b) (0xff000000u | ((b) << 16) | ((g) << 8) | (r))
#define COLOR(c) RGB(((c) >> 16) & 255, ((c) >> 8) & 255, (c) & 255)

static inline void dot(int x, int y, d2_u32 color) {
    if ((unsigned)x < W && (unsigned)y < H) D2_PIXELS[y*W+x] = color;
}

static inline void line(int x, int y, int length, d2_u32 color) {
    for (int i=0; i<length; i++) dot(x+i, y, color);
}

void title(int phase);
#endif
