#include "d2.h"

typedef struct __attribute__((packed)) {
    unsigned char size;
    short bias;
    unsigned value;
} Item;

typedef struct {
    unsigned char index;
    Item items[2][3];
    int (*apply)(int);
    const Item *base;
} Table;

static int triple(int n) { return n * 3; }
static int extra(int n) { return n + 7; }

extern Table slots[2];
const Item *origin = &slots[1].items[0][2];
Table slots[2] = {
    {4, {{{2, -17, 200}, {4, 25, 300}, {8, -9, 400}}}, triple, &slots[1].items[1][1]},
    {7, {{[2] = {3, 5, 600}}, {{2, -31, 777}, {4, -11, 999}, {8, 41, 101}}}, extra, &slots[0].items[0][1]}
};

__attribute__((noinline)) static int read_table(const Table *table, unsigned index) {
    const Item *item = &table->items[index & 1][index % 3];
    return table->apply((int)(table->index + item->size + item->value + table->base->value))
           + item->bias - table->base->bias;
}

int main(void) {
    unsigned n = (unsigned)d2_buttons();
    return read_table(&slots[n & 1], n) + read_table(&slots[1 - (n & 1)], n ^ 3) + (int)origin->value;
}
