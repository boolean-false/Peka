double sqrt(double x) { return __builtin_sqrt(x); }
double fabs(double x) { return __builtin_fabs(x); }

int abs(int n) { return n < 0 ? -n : n; }
long labs(long n) { return n < 0 ? -n : n; }

static unsigned digit(int c) {
    if (isdigit(c)) return (unsigned)(c - '0');
    return isalpha(c) ? (unsigned)(tolower(c) - 'a') + 10 : 36;
}

/* Число может быть ограничено шириной поля или концом ресурса без нулевого байта */
static unsigned number(const char *s, size_t limit, size_t *used, unsigned base, int sign) {
    size_t i = 0;
    *used = 0;
    if (base == 1 || base > 36) {
        errno = EINVAL;
        return 0;
    }
    while (i < limit && isspace((unsigned char)s[i])) ++i;
    int neg = i < limit && s[i] == '-';
    if (neg || (i < limit && s[i] == '+')) ++i;
    if ((!base || base == 16) && limit - i >= 3 && s[i] == '0' &&
        (s[i + 1] == 'x' || s[i + 1] == 'X') && isxdigit((unsigned char)s[i + 2])) {
        i += 2;
        base = 16;
    }
    if (!base) base = (i < limit && s[i] == '0') ? 8 : 10;
    unsigned max = sign ? (unsigned)INT_MAX + neg : UINT_MAX;
    unsigned cutoff = max / base, last = max % base, value = 0;
    int overflow = 0;
    for (; i < limit; ++i) {
        unsigned d = digit((unsigned char)s[i]);
        if (d >= base) break;
        if (value > cutoff || (value == cutoff && d > last)) overflow = 1;
        value = value * base + d;
        *used = i + 1;
    }
    if (overflow) {
        errno = ERANGE;
        return sign && neg ? 0u - max : max;
    }
    return neg ? 0u - value : value;
}

long strtol(const char *restrict s, char **restrict end, int base) {
    size_t used;
    long n = (long)number(s, SIZE_MAX, &used, base, 1);
    if (end) *end = (char *)s + used;
    return n;
}

unsigned long strtoul(const char *restrict s, char **restrict end, int base) {
    size_t used;
    unsigned long n = number(s, SIZE_MAX, &used, base, 0);
    if (end) *end = (char *)s + used;
    return n;
}

int atoi(const char *s) { return (int)strtol(s, NULL, 10); }
long atol(const char *s) { return strtol(s, NULL, 10); }

static unsigned rng = 1;
void srand(unsigned seed) { rng = seed; }
int rand(void) {
    rng = rng * 1103515245u + 12345;
    return (int)((rng >> 16) & RAND_MAX);
}
