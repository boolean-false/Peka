#include "d2.h"

__attribute__((noinline)) static int sum(volatile int *data, unsigned count, int depth) {
    volatile int *local = __builtin_alloca(count * sizeof(int));
    int value = 0;
    for (unsigned i = 0; i < count; ++i) local[i] = data[i] * 2 + depth;
    if (depth) value = sum(local, count - 1, depth - 1);
    return value + local[count - 1] + local[0];
}

int main(void) {
    unsigned n = 5 + d2_buttons();
    int total = 0;
    for (unsigned round = 0; round < 40; ++round) {
        volatile int vla[n + round];
        for (unsigned i = 0; i < n + round; ++i) vla[i] = (int)(i + round);
        total += sum(vla, n + round, 2);
    }
    return total;
}
