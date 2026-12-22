#include "d2.h"

/* Кадр должен пережить рекурсивный вызов и остановку между командами */
__attribute__((noinline)) static unsigned walk(unsigned n) {
    volatile unsigned local[8];
    local[n & 7] = 3 + n * 11;
    unsigned next = n ? walk(n - 1) : 5;
    return next * 7 + local[n & 7];
}

int main(void) {
    unsigned n = (unsigned)d2_buttons();
    return (int)(walk(n + 2) ^ walk(3));
}
