#include <stdarg.h>
#include "d2.h"

static long long gather(int base, ...) {
    va_list list, copy;
    va_start(list, base);
    va_copy(copy, list);
    int a = va_arg(list, int);
    double b = va_arg(list, double);
    long long c = va_arg(list, long long);
    const int *p = va_arg(list, const int *);
    int d = va_arg(copy, int);
    va_end(list);
    va_end(copy);
    return c + (a - d * 2) + (int)(b * 10) + base * 7 + *p;
}

static long long (*volatile callback)(int, ...) = gather;

static int first(int n, ...) {
    if (!n) return -1;
    va_list list;
    va_start(list, n);
    int value = va_arg(list, int);
    va_end(list);
    return value;
}

int main(void) {
    int k = d2_buttons();
    const int n = 21 + k;
    long long a = gather(n, k + 1, 0.125 * n, 0x112345678LL, &n);
    long long b = callback(k, -k, -0.5 * n, -0xf12345678LL, &n);
    return (int)(a ^ (a >> 32) ^ b ^ (b >> 32)) + first(0) + first(1, n);
}
