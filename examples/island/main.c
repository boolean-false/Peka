#include "island.h"

#define COLOR(c) (0xff000000u | ((c) & 255u) << 16 | ((c) & 0xff00u) | ((c) >> 16))
#define SHADES(a,b,c) {COLOR(a), COLOR(b), COLOR(c)}

static const Material palette[] = {
    {0, 0, 0},
    SHADES(0x5b4767, 0x332945, 0x201e3e), SHADES(0x826379, 0x61405f, 0x3c3358),
    SHADES(0xb49898, 0x855973, 0x554569), SHADES(0xc87c5f, 0x9c5155, 0x6a4053),
    SHADES(0x62ad73, 0x347672, 0x295469), SHADES(0xb2d975, 0x6baa60, 0x4a8670),
    SHADES(0x4da27a, 0x246574, 0x223f5b), SHADES(0x87ce74, 0x418579, 0x21536b),
    SHADES(0x9d6450, 0x754259, 0x4a3348), SHADES(0xffdf8d, 0xe59a60, 0xa8635d),
    SHADES(0xd2fff3, 0x7fe3ec, 0x50c5d6), SHADES(0x4de5df, 0x24b7ce, 0x387cc1),
    SHADES(0xff8f53, 0xef5348, 0xb23047), SHADES(0xfff9dc, 0xffd7a8, 0xcb9a9f),
    SHADES(0x65577d, 0x433456, 0x282847), SHADES(0x484266, 0x2d2745, 0x1b1937),
    SHADES(0xfffacc, 0xfff888, 0xffbe50), SHADES(0xffdd66, 0xf59638, 0xcc5351),
    SHADES(0xffb995, 0xf36c67, 0xc24665)
};

static Column terrain[SIDE][SIDE];
static const Island island = {terrain, palette};

static void put(int x, int z, int y, int material) {
    Column *cell = &island.cells[z][x];
    if (!cell->top || y < cell->bottom) cell->bottom = y;
    if (y >= cell->top) cell->top = y + 1;
    cell->block[y] = (d2_u8)material;
}

static void layer(int x, int z, int y, int r, int color) {
    for (int dz = -r; dz <= r; ++dz)
        for (int dx = -r; dx <= r; ++dx)
            if (r <= 1 || dx * dx + dz * dz < r * r + 2)
                put(x + dx, z + dz, y, color);
}

static void tree(int x, int z, int h) {
    for (int y = 8; y < 8 + h; ++y) put(x, z, y, BARK);
    for (int j = 0; j < h; ++j) {
        int r = (h - j) / 3;
        layer(x, z, 10 + j, r, (j + 1 == h || j == 2) ? NEEDLE : LEAF);
    }
}

static void lighthouse(int x, int z) {
    layer(x, z, 8, 3, SLATE);
    for (int y = 9; y <= 16; ++y) {
        int r = y < 11 ? 2 : 1;
        layer(x, z, y, r, (y == 11 || y == 12 || y == 15) ? BRICK : CHALK);
    }
    put(x, z + 2, 9, DARK);
    put(x, z + 2, 10, DARK);
    put(x + 1, z, 14, DARK);
    put(x, z + 1, 13, DARK);
    layer(x, z, 17, 2, TILE);
    for (int y = 18; y < 21; ++y) {
        layer(x, z, y, 1, LIGHT);
        for (int j = 0; j < 4; ++j)
            put(x + (j & 1 ? 1 : -1), z + (j & 2 ? 1 : -1), y, DARK);
    }
    layer(x, z, 21, 2, BRICK);
    layer(x, z, 22, 1, BRICK);
    put(x, z, 23, GOLD);
}

static void build(void) {
    for (int z = 1; z < SIDE - 1; ++z) {
        for (int x = 1; x < SIDE - 1; ++x) {
            unsigned seed = ((x * 211u + z * 173u + x * z * 27u) * 2654435761u) >> 24;
            int dx = x - 12, dz = z - 12;
            int radius = dx * dx + dz * dz;
            if (radius > 96 + (int)(seed & 31)) continue;
            int base = (radius >> 5) + (int)(seed % 3);
            int top = radius > 94 ? 6 : 8;
            for (int y = base; y < top; ++y) {
                int stone = ((seed + y) % 4 == 0) ? SLATE : CLIFF;
                int material = y == base ? BASALT : (y == top - 1 ? SOIL : stone);
                put(x, z, y, material);
            }
            put(x, z, top, top == 6 ? SLATE : (seed & 2 ? MOSS : GRASS));
            if (top == 8 && (seed & 15) == 0) put(x, z, 9, FLOWER);
            if (dx == 0 && dz > 0) put(x, z, top, SAND);
        }
    }
    for (int z = 3; z < 23; ++z) {
        int x = z < 10 ? 16 : z < 15 ? 15 : 14;
        for (int k = 0; k < 2; ++k)
            for (int y = z > 20 ? 0 : 7; y <= 8; ++y)
                put(x + k, z, y, (y == 8 && (z + k) % 4 == 0) || (z == 22 && k == 1 && y > 4) ? FOAM : STREAM);
    }
    for (int x = 13; x <= 17; ++x) {
        put(x, 15, 9, BARK);
        put(x, 16, 9, BARK);
    }
    tree(5, 11, 6);
    tree(6, 15, 4);
    tree(10, 5, 5);
    tree(18, 10, 7);
    tree(19, 14, 5);
    tree(10, 18, 4);
    lighthouse(10, 11);
}

int main(void) {
    d2_putc('D');
    d2_putc('2');
    d2_putc('\n');
    build();
    Camera view = {23, 0};
    for (;;) {
        sky(view.tick);
        draw(&island, &view);
        if (d2_present()) return 0;
        int keys = d2_buttons();
        if (!(keys & D2_ACTION)) {
            view.tick = (view.tick + 1) & 1023;
            view.angle = (view.angle + (keys & D2_LEFT ? -2 : keys & D2_RIGHT ? 4 : 1)) & 255;
        }
    }
}
