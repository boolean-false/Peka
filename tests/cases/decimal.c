#include "d2.h"

__attribute__((noinline)) static double adjust(double x, int sign, double y) {
    return sign ? -(x - 3.25) / y : (x + 5.5) * y;
}

int main(void) {
    unsigned k = (unsigned)d2_buttons();
    unsigned big = k & 4 ? 4000000000U + k : 123456789U + k;
    double x = adjust((double)(int)k - 3.0, k & 1, 0.5);
    double y = (double)big + (x < 0.0 ? 13.75 : 22.75);
    return (int)((unsigned)y ^ (unsigned)(int)(x * 100.0));
}
