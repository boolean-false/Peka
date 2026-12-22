#include "d2.h"

typedef unsigned u32;
typedef u32 (*transform)(u32);

static u32 add(u32 a) { return a+9; }
static u32 times(u32 a) { return a*7; }
static int values[5] = {9, 17, -45, 99, -10};

int main(void) {
    transform f = d2_buttons() ? add : times;
    unsigned sum=0;
    for (unsigned i=0; i<5; i++) sum+=f(values[i]);
    d2_fill(16384, 0x7d, 192);
    d2_move(16387,16384,189);
    unsigned char *p = (unsigned char *)16384;
    unsigned short *q = (unsigned short *)18432;
    q[2] = (unsigned short)(p[191]+sum);
    return (int)q[2];
}
