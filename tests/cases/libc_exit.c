#include <stdlib.h>
#include <stdio.h>
#include "d2.h"

__attribute__((noinline)) static void nested(int k) {
    volatile int local[4];
    local[0] = k;
    if (k == 7) abort();
    if (k == 6) _Exit(38);
    if (k) exit(32 + local[0]);
}

int main(void) {
    static char buffer[BUFSIZ];
    setbuf(stdout,buffer);
    putchar('x');
    nested(d2_buttons());
    return 17;
}
