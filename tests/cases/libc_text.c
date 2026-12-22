#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "d2.h"

static unsigned hash(unsigned v, const char *s) {
    for (; *s; ++s) v = 33 * v + (unsigned char)*s;
    return v;
}

int main(void) {
    int k = d2_buttons();
    char s[120], buf[128];
    memset(s, '_', sizeof(s));
    strncpy(s, "R8", 5);
    if (s[2] || s[4] || s[5] != '_') return -1;
    strcat(s, " abc");
    strncat(s, "1234", 3);
    if (strcmp(s, "R8 abc123") || !strstr(s, "bc1") || strstr(s, "xyz")) return -2;
    if (strchr(s, 0) != s + strlen(s) || strrchr(s, 'a') != s + 3) return -3;
    if (memchr(s, '1', 6) || memcmp("\xff", "\x7f", 1) <= 0) return -4;
    memmove(s + 2, s, 10);
    if (strcmp(s, "R8R8 abc123")) return -5;
    s[4] = (char)toupper('a' + k);
    int d = (int)strtol("-0x57!", NULL, 0);
    int n = snprintf(buf, sizeof(buf), "%+06d|%.2i|%#06x|%#o|%*.*s|%c|%%|%zu",
                     d * k, k, (unsigned)k, (unsigned)k, k - 4, k, s, 'A' + k, strlen(s));
    if (n != (int)strlen(buf)) return -6;
    unsigned h = hash(0, buf);
    int r = snprintf(buf, 1 + k, "foo %s", s);
    if (r != snprintf(NULL, 0, "foo %s", s) || (int)strlen(buf) != k) return -7;
    h = hash(h, buf);
    long long value = -9223372036854775807LL - 1 + k;
    sprintf(buf, "%lld %#llX %hhu %hd", value, (unsigned long long)value, 261 + k, 65535 - k);
    char word[8];
    int num;
    unsigned x;
    if (sscanf("d2 -13/af", "%7s %i/%x", word, &num, &x) != 3 || num != -13 || x != 175) return -8;
    h = hash(hash(h, word), buf);
    char *end;
    if (strtod("  -1.25e+2K", &end) != -125 || *end != 'K' || atof(".5") != .5) return -9;
    if (strtod("1e-", &end) != 1 || *end != 'e' || strtod(" +.x", &end) != 0 || *end != ' ') return -10;
    float f; double g;
    if (sscanf("3.75 -1.5e-2", "%f %lf", &f, &g) != 2 || f != 3.75f || g != -.015) return -11;
    sprintf(buf, "%+08.3f|%.5g|%.2e|%.0f|%.0f|%#.3g|%f|%g|%.8f|%.5g|%G",
            f + k, g, 9.999, 2.5, 3.5, .001, -0.0, .00000125, .000000009, 99999.9, 1e240);
    return (int)hash(h, buf);
}
