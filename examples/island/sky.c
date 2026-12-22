#include "island.h"

#define RGB(r,g,b) (0xff000000u | ((b) << 16) | ((g) << 8) | (r))

static unsigned randomize(unsigned x) {
    x = (x ^ (x >> 13)) * 0x45d9f3bu;
    return x ^ (x >> 16);
}

static void line(int x, int y, int len, unsigned color) {
    int end = x + len;
    if (x < 0) x = 0;
    if (end > D2_WIDTH) end = D2_WIDTH;
    for (; x < end; ++x) D2_PIXELS[y * D2_WIDTH + x] = color;
}

void sky(int tick) {
    for (int y = 0; y < D2_HEIGHT; ++y) {
        int t = y & ~3;
        unsigned tint = t < 124 ? RGB(24 + t, 23 + t / 2, 73 + t * 3 / 4) :
                                  RGB(148 + (t - 124) * 3 / 2, 85 + (t - 124), 166);
        line(0, y, D2_WIDTH, tint);
    }
    for (int i = 0; i < 170; ++i) {
        unsigned n = randomize(i + 73);
        int x = n % 320, y = 2 + (n >> 9) % 114;
        unsigned star = ((i + tick / 4) & 7) == 0 ? RGB(255,235,216) : RGB(163,140,196);
        line(x, y, 1, star);
        if (i % 22 == 3) {
            line(x - 1, y, 3, RGB(255,235,216));
            line(x, y - 1, 1, star);
            line(x, y + 1, 1, star);
        }
    }
    for (int y = -38; y <= 38; ++y) {
        for (int x = -38; x <= 38; ++x) {
            int d = x * x + y * y;
            if (d > 38 * 38) continue;
            unsigned c = d > 32 * 32 ? RGB(111,73,154) : d > 27 * 27 ? RGB(188,108,177) :
                         y < 9 ? RGB(255,234,173) : RGB(255,198,140);
            D2_PIXELS[(54 + y) * D2_WIDTH + 256 + x] = c;
        }
    }
    for (int i = 0; i < 32; ++i) {
        unsigned n = randomize(239 + i * 7);
        int x = (int)((n + tick / 2) % 424) - 78;
        int y = 62 + (n >> 12) % 130;
        int w = 12 + (n >> 20) % 61;
        line(x, y, w, RGB(255,168,173));
        line(x + 6, y + 1, w - 9, RGB(200,121,182));
        if (i & 1) line(x + 7, y - 1, w / 3, RGB(255,214,178));
    }
}
