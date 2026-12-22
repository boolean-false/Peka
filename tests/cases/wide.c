#include "d2.h"

typedef unsigned long long U64;
typedef long long S64;

static U64 table[] = {
    0xffffffffffffffffULL, 0x7fffffffffffffffULL, 0x8000000000000000ULL, 0,
    0x1234567887654321ULL, 0x80000001fffeffffULL, 0x456defULL, 0x100000000ULL
};
static const unsigned shifts[] = {0, 1, 15, 31, 32, 33, 48, 63};

__attribute__((noinline)) static unsigned mix(U64 *out, unsigned n, unsigned count) {
    U64 a = out[n], b = out[n ^ 5];
    S64 product = (S64)(int)a * (int)b;
    U64 x = a - b;
    for (unsigned i = 1; i < count + 3; ++i) {
        unsigned shift = shifts[(n + i) & 7];
        x += (a >> shift) ^ (b << shift) ^ (U64)((S64)(a ^ x) >> shift);
        x = (x ^ (x >> 31)) * 0x100000001b3ULL;
        x = (S64)x > (S64)b ? x + a : x - b;
        x += (a < x ? 1ULL : 0x8000000000000000ULL);
        a = (x | b) - (a & b);
    }
    out[n] = (x << 19) ^ (a >> 23) ^ (x << 32);
    return (unsigned)(product >> 16) ^ (unsigned)(x >> 32);
}

int main(void) {
    unsigned n = (unsigned)d2_buttons();
    unsigned result = mix(table, n, 9);
    return (int)(result ^ (unsigned)table[n] ^ (unsigned)(table[n] >> 32));
}
