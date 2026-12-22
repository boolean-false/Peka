#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "d2.h"

#define CHECK(x) do { if (!(x)) return -__LINE__; } while (0)

int main(void) {
    int k = d2_buttons();
    char *end;
    const char *bad = "  +zz";
    CHECK(!strtol(bad, &end, 10) && end == bad);
    CHECK(strtol("  -0x80000000q", &end, 0) == INT_MIN && *end == 'q');
    CHECK(strtol("-2147483649", NULL, 10) == INT_MIN && errno == ERANGE);
    errno = 0;
    CHECK(strtoul("4294967296", NULL, 0) == UINT_MAX && errno == ERANGE);
    errno = 0;
    CHECK(strtoul("-1", NULL, 10) == UINT_MAX && errno == 0);
    CHECK(strtol("07785", &end, 0) == 63 && *end == '8');
    CHECK(strtol("Z", &end, 36) == 35 && !*end);
    CHECK(atoi(" -45") == -45 && abs(-k) == k);
    CHECK(!strcasecmp("D2.TXT", "d2.txt") && strncasecmp("a2", "A1", 2) > 0);
    CHECK(!getenv("SECRET") && !strcmp(getenv("HOME"), "."));
    CHECK(sqrt((double)(k * k)) == k && fabs(-(double)k) == k);
    char buf[9];
    CHECK(snprintf(buf, sizeof(buf), "%.*d", INT_MAX, 5) == INT_MAX && !strcmp(buf, "00000000"));
    CHECK(snprintf(buf, sizeof(buf), "%*d!", INT_MAX, 5) == -1 && errno == EOVERFLOW);
    CHECK(snprintf(buf, sizeof(buf), "value %a", 1.0) == -1 && errno == EINVAL);
    CHECK(snprintf(buf, sizeof(buf), "%.65f", 1.0) == -1 && errno == EOVERFLOW);
    CHECK(sscanf("123xyz", "%*3d%3[a-z]", buf) == 1 && !strcmp(buf, "xyz"));
    short neg;
    unsigned char byte;
    unsigned long wide;
    size_t size;
    CHECK(sscanf("-15 77 ff 23", "%hd %hho %lx %zu", &neg, &byte, &wide, &size) == 4);
    CHECK(neg == -15 && byte == 63 && wide == 255 && size == 23);
    return k;
}
