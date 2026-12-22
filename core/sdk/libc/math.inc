#define MATH_ONE(name) extern double __d2_math_##name(double); \
    double name(double x) { return __d2_math_##name(x); }
#define MATH_TWO(name) extern double __d2_math_##name(double,double); \
    double name(double x,double y) { return __d2_math_##name(x,y); }
MATH_ONE(sin)
MATH_ONE(cos)
MATH_ONE(tan)
MATH_ONE(atan)
MATH_ONE(ceil)
MATH_ONE(floor)
MATH_TWO(atan2)
MATH_TWO(pow)
#undef MATH_ONE
#undef MATH_TWO

/* В файле задана длина, в строке читаем до первого неподходящего символа */
static double decimal(const char *s, size_t limit, size_t *used) {
    size_t i = 0;
    *used = 0;
    while (i < limit && isspace((unsigned char)s[i])) ++i;
    int neg = i < limit && s[i] == '-';
    if (neg || (i < limit && s[i] == '+')) ++i;
    int dot = 0, power = 0;
    double v = 0;
    while (i < limit) {
        if (!dot && s[i] == '.') { dot = 1; ++i; continue; }
        if (!isdigit((unsigned char)s[i])) break;
        if (v < 1e15) v = v * 10 + (s[i] - '0');
        else ++power;
        power -= dot;
        *used = ++i;
    }
    if (!*used) return 0;
    if (i < limit && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        int minus = i < limit && s[i] == '-';
        if (minus || (i < limit && s[i] == '+')) ++i;
        int exp = 0;
        while (i < limit && isdigit((unsigned char)s[i])) {
            if (exp < 100000000) exp = exp * 10 + s[i] - '0';
            *used = ++i;
        }
        power += minus ? -exp : exp;
    }
    if (v && power) {
        if (power < -340) v = 0;
        else if (power > 308) v = pow(10, 400);
        else {
            if (power < -308) { v /= 1e308; power += 308; }
            double scale = pow(10, (double)abs(power));
            v = power < 0 ? v / scale : v * scale;
        }
        if (!v || v > 1.7976931348623157e308) errno = ERANGE;
    }
    return neg ? -v : v;
}

double strtod(const char *restrict s, char **restrict end) {
    size_t used;
    double value = decimal(s, SIZE_MAX, &used);
    if (end) *end = (char *)s + used;
    return value;
}

double atof(const char *s) { return strtod(s, NULL); }
