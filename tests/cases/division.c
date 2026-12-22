#include "d2.h"

typedef unsigned long long U64;
typedef long long S64;

/* Нулевым может быть каждое слово делителя по отдельности */
static U64 numerators[] = {
    0xffffffffffffffffULL, 0x8000000000000000ULL, 0x7fffffffffffffffULL, 0x010000000000ULL,
    0x80000001fffeffffULL, 0x1234567887654321ULL, 0xfffffff1ULL, 0
};
static U64 denominators[] = {
    0x100000000ULL, 123, 0xfffffffffffffffdULL, 0x7fffffffULL,
    0x04321123456ULL, 0xfedcba9800000000ULL, 0x80000000ULL, 1
};

int main(void) {
    unsigned n = (unsigned)d2_buttons();
    U64 h = 1;
    for (unsigned i = 0; i < 8; ++i) {
        U64 x = numerators[i], y = denominators[i ^ n];
        S64 a = (S64)x, b = (S64)y;
        h = h * 33 + (x / y);
        h = h * 33 + (x % y);
        h = h * 33 + (U64)(a / b);
        h = h * 33 + (U64)(a % b);
    }
    return (int)(h ^ (h >> 32));
}
