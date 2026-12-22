#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "d2.h"

#define CHECK(x) do { if (!(x)) return -__LINE__; } while (0)

int main(void) {
    unsigned k = d2_buttons();
    unsigned char *a = malloc(110 + k);
    unsigned char *b = calloc(100, 4);
    unsigned char *c = malloc(287);
    CHECK(a && b && c && !(((uintptr_t)a | (uintptr_t)b | (uintptr_t)c) & 15));
    for (unsigned i = 0; i < 400; ++i) CHECK(!b[i]);
    memset(a, k + 41, 110);
    memset(c, 17, 287);
    unsigned char *moved = realloc(a, 1234);
    CHECK(moved && moved[109] == k + 41 && moved[0] == k + 41);
    CHECK(!realloc(moved, SIZE_MAX) && errno == ENOMEM && moved[1] == k + 41);
    CHECK(!calloc(SIZE_MAX / 2 + 1, 2) && errno == ENOMEM);
    free(b);
    free(moved);
    CHECK(c[6] == 17 && c[286] == 17);
    uintptr_t original = (uintptr_t)c;
    c = realloc(c, 2048);
    CHECK(c && (uintptr_t)c == original && c[286] == 17);
    c = realloc(c, 16);
    CHECK(c && c[15] == 17);
    free(c);
    free(NULL);
    char *large = malloc(970000);
    CHECK(large && !malloc(20000) && errno == ENOMEM);
    free(large);
    void *p = realloc(NULL, 42);
    CHECK(p && !realloc(p, 0));
    return (int)k;
}
