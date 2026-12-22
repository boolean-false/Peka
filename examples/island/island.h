#ifndef D2_ISLAND_H
#define D2_ISLAND_H

#include "d2.h"

enum { SIDE = 24, LEVELS = 24 };
enum {
    AIR, BASALT, CLIFF, SLATE, SOIL, MOSS, GRASS, LEAF, NEEDLE, BARK, SAND, FOAM,
    STREAM, BRICK, CHALK, TILE, DARK, LIGHT, GOLD, FLOWER
};

typedef struct {
    d2_u8 block[LEVELS];
    int bottom, top;
} Column;

typedef struct {
    d2_u32 top, east, south;
} Material;

typedef struct {
    Column (*cells)[SIDE];
    const Material *colors;
} Island;

typedef struct {
    int angle, tick;
} Camera;

void draw(const Island *model, const Camera *camera);
void sky(int tick);

#endif
