#include "island.h"

typedef struct { int x, y; } Point;
enum { UNIT = 8, RISE = 6, SPAN = 2 * UNIT };

static int sine(int turn) {
    static const short quarter[65] = {
        0,6,13,19,25,31,38,44,50,56,62,68,74,80,86,92,98,104,109,115,121,126,
        132,137,142,147,152,157,162,167,172,177,181,185,190,194,198,202,206,209,
        213,216,220,223,226,229,231,234,237,239,241,243,245,247,248,250,251,
        252,253,254,255,255,256,256,256
    };
    int q = turn & 63;
    int v = quarter[turn & 64 ? 64 - q : q];
    return turn & 128 ? -v : v;
}

/* Высота ребра в центре пикселя. У соседних граней совпадают границы */
static void edge(int *heights, int left, const Point *a, const Point *b) {
    if (a->x > b->x) {
        const Point *swap = a;
        a = b;
        b = swap;
    }
    int w = b->x - a->x, dy = b->y - a->y;
    int y = (2 * a->y + 1) * w + dy;
    for (int x = a->x; x < b->x; ++x) {
        heights[x - left] = y / (2 * w);
        y += 2 * dy;
    }
}

static void strip(int x, int y, int end, unsigned color) {
    if (y < 0) y = 0;
    if (end > D2_HEIGHT) end = D2_HEIGHT;
    for (; y < end; ++y) D2_PIXELS[y * D2_WIDTH + x] = color;
}

/* Четыре нижние вершины столбца идут от дальней к ближней */
static void column(const Column *cell, const Material *colors,
                   const Column *east, const Column *south,
                   const Point *a, const Point *b, const Point *c, const Point *d) {
    int far[SPAN], near[SPAN];
    int left = b->x < d->x ? b->x : d->x;
    int right = b->x > d->x ? b->x : d->x;
    edge(far, left, a, b);
    edge(far, left, a, d);
    edge(near, left, c, b);
    edge(near, left, c, d);
    for (int i = cell->bottom; i < cell->top; ++i) {
        if (!cell->block[i]) continue;
        int top = i + 1 == cell->top || !cell->block[i + 1];
        if (!top && east->block[i] && south->block[i]) continue;
        const Material *m = &colors[cell->block[i]];
        for (int x = left; x < right; ++x) {
            int base = near[x - left] - i * RISE;
            int side = (x < c->x) == (b->x < d->x);
            if (!(side ? east : south)->block[i])
                strip(x, base - RISE, base, side ? m->east : m->south);
            if (top) strip(x, far[x - left] - (i + 1) * RISE, base - RISE, m->top);
        }
    }
}

void draw(const Island *model, const Camera *camera) {
    Point grid[SIDE + 1][SIDE + 1];
    const int s = sine(camera->angle), c = sine(camera->angle + 64);
    for (int z = 0; z <= SIDE; ++z) {
        for (int x = 0; x <= SIDE; ++x) {
            int u = x - SIDE / 2, v = z - SIDE / 2;
            Point *p = &grid[z][x];
            p->x = (160 * 256 + (u * c - v * s) * UNIT + 128) / 256;
            p->y = (164 * 256 + (u * s + v * c) * 3 + 128) / 256;
        }
    }
    /* Обход от дальнего края к ближнему даёт порядок перекрытия без буфера глубины */
    int dx = s < 0 ? -1 : 1, dz = c < 0 ? -1 : 1;
    for (int j = 0; j < SIDE; ++j) {
        int z = dz < 0 ? SIDE - 1 - j : j;
        int v = dz < 0 ? z + 1 : z;
        for (int i = 0; i < SIDE; ++i) {
            int x = dx < 0 ? SIDE - 1 - i : i;
            int u = dx < 0 ? x + 1 : x;
            const Column *cell = &model->cells[z][x];
            if (cell->top) {
                static const Column empty = {0};
                const Column *east = i + 1 < SIDE ? &model->cells[z][x + dx] : &empty;
                const Column *south = j + 1 < SIDE ? &model->cells[z + dz][x] : &empty;
                column(cell, model->colors, east, south, &grid[v][u], &grid[v][u + dx],
                       &grid[v + dz][u + dx], &grid[v + dz][u]);
            }
        }
    }
}
