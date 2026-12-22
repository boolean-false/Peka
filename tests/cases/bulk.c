#include "d2.h"

static unsigned char source[256];

__attribute__((noinline)) static unsigned copy(unsigned char *dst, unsigned n, unsigned k) {
    __builtin_memset(dst, 0x7d, n);
    __builtin_memcpy(dst + k, source + 6, n - k);
    __builtin_memmove(dst + 9, dst + 2, n - 9);
    __builtin_memmove(dst, dst + 17, n - 17);
    unsigned h = 0;
    for (unsigned i = 0; i < n; ++i) h = h * 33 + dst[i];
    return h;
}

int main(void) {
    unsigned char scratch[256];
    unsigned n = (unsigned)d2_buttons();
    for (unsigned i = 0; i < 256; ++i) source[i] = (unsigned char)(i * 13 + n);
    return (int)copy(scratch, 219 + n, 8 + n);
}
