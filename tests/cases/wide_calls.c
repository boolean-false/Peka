#include "d2.h"

typedef unsigned long long Word;
typedef Word (*Operation)(Word, double, Word);

static Word sum(Word a, double v, Word b) { return a + (unsigned)(int)v + b; }
static Word product(Word a, double v, Word b) { return a * b - (unsigned)(int)v; }

static Operation operations[] = {sum, product};

__attribute__((noinline)) static Word walk(Word value, int n) {
    if (!n) return value;
    Word before = operations[n & 1](value, n * 2.5, 0x8000000000000007ULL);
    Word inner = walk(before, n - 1);
    Word after = operations[(n ^ 1) & 1](inner, n * 3.0, value);
    return before ^ after ^ inner;
}

int main(void) {
    unsigned n = (unsigned)d2_buttons();
    Word a = walk(0xface12459876ULL, n + 2);
    Word b = walk(a, n + 1);
    return (int)(a ^ (a >> 32) ^ b ^ (b >> 32));
}
