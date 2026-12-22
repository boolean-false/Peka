/* snprintf считает и те байты, которые не уместились перед завершающим нулём */
typedef struct {
    char *dst;
    FILE *stream;
    size_t room, total;
} Output;

static int emit(Output *out, const char *s, size_t count, int fill) {
    if (count > INT_MAX - out->total) return fail(EOVERFLOW);
    out->total += count;
    if (out->stream) {
        if (s) return fwrite(s, 1, count, out->stream) == count ? 0 : -1;
        for (size_t i = 0; i < count; ++i)
            if (fputc(fill, out->stream) == EOF) return -1;
    } else {
        if (count > out->room) count = out->room;
        if (count) {
            if (s) memcpy(out->dst, s, count);
            else memset(out->dst, fill, count);
            out->room -= count;
            out->dst += count;
        }
    }
    return 0;
}

static int field_width(const char **cursor) {
    int width = 0;
    while (isdigit(**cursor)) {
        int d = *(*cursor)++ - '0';
        if (width > (INT_MAX - d) / 10) return fail(EOVERFLOW);
        width = width * 10 + d;
    }
    return width;
}

enum Length { NORMAL, SHORT, BYTE, LONG, WIDE, SIZE };
static enum Length length_spec(const char **p) {
    if (**p == 'h') {
        ++*p;
        if (**p != 'h') return SHORT;
        ++*p;
        return BYTE;
    }
    if (**p == 'l') {
        ++*p;
        if (**p != 'l') return LONG;
        ++*p;
        return WIDE;
    }
    if (**p == 'z') {
        ++*p;
        return SIZE;
    }
    return NORMAL;
}

static char *digits(char *end, unsigned long long value, unsigned base, int upper) {
    const char *alphabet = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    while (value > UINT_MAX) {
        *--end = alphabet[value % base];
        value /= base;
    }
    unsigned small = (unsigned)value;
    do {
        *--end = alphabet[small % base];
        small /= base;
    } while (small);
    return end;
}

#ifndef D2_NO_PRINTF_FLOAT
/* Точные десятичные цифры из двоичной мантиссы. Округление только один раз */
static int real_digits(char *out, unsigned hi, unsigned lo, int spec, int precision, int hash) {
    unsigned exp = hi >> 20;
    int upper = spec < 'a';
    spec = tolower(spec);
    if (exp == 2047) {
        int nan = (hi & 0xfffff) || lo;
        memcpy(out, nan ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf"), 3);
        return 3;
    }
    if (precision < 0) precision = 6;
    if (precision > 64) return fail(EOVERFLOW);
    int power = (int)(exp ? exp : 1) - 1075;
    hi = (hi & 0xfffff) | (exp ? 1u << 20 : 0);
    if (!hi && !lo) power = 0;
    while (power < 0 && !(lo & 1)) {
        lo = (lo >> 1) | (hi << 31);
        hi >>= 1;
        ++power;
    }
    /* 53 бита и максимум 1074 умножения на 5 дают до 767 цифр */
    unsigned group[112] = {hi};
    int count = 1, scale = power < 0 ? -power : 0;
    for (int shift = 24; shift >= 0 || power; ) {
        unsigned factor, carry = 0;
        if (shift >= 0) {
            factor = 256;
            carry = (lo >> shift) & 255;
            shift -= 8;
        } else if (power > 0) {
            int bits = power > 8 ? 8 : power;
            factor = 1u << bits;
            power -= bits;
        } else if (power <= -3) {
            factor = 125;
            power += 3;
        } else {
            factor = 5;
            ++power;
        }
        for (int i = 0; i < count; ++i) {
            unsigned next = group[i] * factor + carry;
            group[i] = next % 10000000;
            carry = next / 10000000;
        }
        if (carry) group[count++] = carry;
    }
    char data[784], *d = data + sizeof(data);
    for (int i = 0; i < count; ++i) {
        unsigned v = group[i];
        for (int k = 0; k < 7; ++k) {
            *--d = '0' + v % 10;
            v /= 10;
            if (i == count - 1 && !v) break;
        }
    }
    int n = (int)(data + sizeof(data) - d);
    int point = n - scale;
    if (spec == 'g' && precision == 0) precision = 1;
    int keep = spec == 'f' ? point + precision : precision + (spec == 'e');
    if (keep < n) {
        int up = keep >= 0 && d[keep] > '5';
        if (keep >= 0 && d[keep] == '5') {
            up = keep && ((d[keep-1] - '0') & 1);
            for (int k = keep + 1; !up && k < n; ++k) up = d[k] != '0';
        }
        n = keep < 0 ? 0 : keep;
        if (up) {
            int j = keep;
            while (j && d[j-1] == '9') d[--j] = '0';
            if (j) ++d[j-1];
            else { d[0] = '1'; n = 1; ++point; }
        }
    }
    int scientific = spec == 'e' || (spec == 'g' && (point <= -4 || point > precision));
    int e = point - 1;
    if (scientific) point = 1;
    if (spec == 'g') {
        precision -= point;
        if (!hash) {
            while (n && d[n-1] == '0') --n;
            if (precision > n - point) precision = n - point;
        }
    }
    char *p = out;
    if (point <= 0) *p++ = '0';
    for (int i = 0; i < point; ++i) *p++ = i < n ? d[i] : '0';
    if (precision > 0 || hash) *p++ = '.';
    for (int i = point; i < point + precision; ++i)
        *p++ = i >= 0 && i < n ? d[i] : '0';
    if (scientific) {
        *p++ = upper ? 'E' : 'e';
        *p++ = e < 0 ? '-' : '+';
        e = abs(e);
        if (e >= 100) *p++ = '0' + e / 100;
        *p++ = '0' + e / 10 % 10;
        *p++ = '0' + e % 10;
    }
    return (int)(p - out);
}

#endif

static int format_output(Output *out, const char *format, va_list args) {
    const char *p = format;
    while (*p) {
        const char *start = p;
        while (*p && *p != '%') ++p;
        if (p != start && emit(out, start, p - start, 0)) return -1;
        if (!*p) break;
        ++p;
        if (*p == '%') {
            if (emit(out, p++, 1, 0)) return -1;
            continue;
        }
        int left = 0, plus = 0, space = 0, zero = 0, hash = 0;
        for (;; ++p) {
            if (*p == '-') left = 1;
            else if (*p == '+') plus = 1;
            else if (*p == ' ') space = 1;
            else if (*p == '0') zero = 1;
            else if (*p == '#') hash = 1;
            else break;
        }
        int width, precision = -1;
        if (*p == '*') {
            ++p;
            width = va_arg(args, int);
            if (width == INT_MIN) return fail(EOVERFLOW);
            if (width < 0) {
                width = -width;
                left = 1;
            }
        } else {
            width = field_width(&p);
            if (width < 0) return -1;
        }
        if (*p == '.') {
            ++p;
            if (*p == '*') {
                ++p;
                precision = va_arg(args, int);
            } else {
                precision = field_width(&p);
                if (precision < 0) return -1;
            }
        }
        enum Length len = length_spec(&p);
        int spec = *p++;
        char prefix[2], buffer[384];
        const char *s = buffer;
        size_t n, pre = 0, zeros = 0;
        if (spec == 'c' && len == NORMAL) {
            buffer[0] = (char)va_arg(args, int);
            n = 1;
        } else if (spec == 's' && len == NORMAL) {
            s = va_arg(args, const char *);
            if (!s) s = "(null)";
            n = strnlen(s, precision < 0 ? SIZE_MAX : (size_t)precision);
#ifndef D2_NO_PRINTF_FLOAT
        } else if (spec == 'f' || spec == 'e' || spec == 'g' ||
                   spec == 'F' || spec == 'E' || spec == 'G') {
            if (len != NORMAL && len != LONG) return fail(EINVAL);
            union { double x; unsigned w[2]; } v = {.x = va_arg(args, double)};
            if (v.w[1] >> 31) prefix[pre++] = '-';
            else if (plus || space) prefix[pre++] = plus ? '+' : ' ';
            int size = real_digits(buffer, v.w[1] & 0x7fffffff, v.w[0], spec, precision, hash);
            if (size < 0) return -1;
            n = (size_t)size;
            if (zero && !left && isdigit(*buffer) && (size_t)width > pre + n)
                zeros = (size_t)width - pre - n;
#endif
        } else {
            unsigned base = 10;
            int sign = spec == 'd' || spec == 'i';
            unsigned long long value;
            if (spec == 'x' || spec == 'X' || spec == 'p') base = 16;
            else if (spec == 'o') base = 8;
            else if (!sign && spec != 'u') return fail(EINVAL);
            if (sign) {
                long long v;
                if (len == WIDE) v = va_arg(args, long long);
                else if (len == LONG) v = va_arg(args, long);
                else if (len == SIZE) v = va_arg(args, ptrdiff_t);
                else {
                    int i = va_arg(args, int);
                    v = len == SHORT ? (short)i : len == BYTE ? (signed char)i : i;
                }
                if (v < 0) {
                    prefix[pre++] = '-';
                    value = 0ull - (unsigned long long)v;
                } else {
                    if (plus || space) prefix[pre++] = plus ? '+' : ' ';
                    value = (unsigned long long)v;
                }
            } else {
                if (spec == 'p') value = (uintptr_t)va_arg(args, void *);
                else if (len == WIDE) value = va_arg(args, unsigned long long);
                else if (len == LONG) value = va_arg(args, unsigned long);
                else if (len == SIZE) value = va_arg(args, size_t);
                else {
                    unsigned i = va_arg(args, unsigned);
                    value = len == SHORT ? (unsigned short)i : len == BYTE ? (unsigned char)i : i;
                }
                if (spec == 'p' || (hash && value && base == 16)) {
                    prefix[pre++] = '0';
                    prefix[pre++] = spec == 'X' ? 'X' : 'x';
                }
            }
            s = digits(buffer + sizeof(buffer), value, base, spec == 'X');
            n = (size_t)(buffer + sizeof(buffer) - s);
            if (!value && precision == 0 && spec != 'p') n = 0;
            if (precision > (int)n) zeros = (size_t)precision - n;
            if (base == 8 && hash && !zeros && (!n || *s != '0')) zeros = 1;
            if (zero && !left && precision < 0 && (size_t)width > pre + n)
                zeros = (size_t)width - pre - n;
        }
        size_t used = pre + zeros + n;
        size_t pad = (size_t)width > used ? (size_t)width - used : 0;
        if ((!left && pad && emit(out, NULL, pad, ' ')) ||
            (pre && emit(out, prefix, pre, 0)) ||
            (zeros && emit(out, NULL, zeros, '0')) ||
            (n && emit(out, s, n, 0)) ||
            (left && pad && emit(out, NULL, pad, ' '))) return -1;
    }
    return (int)out->total;
}

int vsnprintf(char *restrict dst, size_t size, const char *restrict format, va_list args) {
    Output out = {.dst = dst, .room = size ? size - 1 : 0};
    int n = format_output(&out, format, args);
    if (size) *out.dst = 0;
    return n;
}

int snprintf(char *restrict dst, size_t size, const char *restrict format, ...) {
    va_list args;
    va_start(args, format);
    int n = vsnprintf(dst, size, format, args);
    va_end(args);
    return n;
}

int vsprintf(char *restrict dst, const char *restrict format, va_list args) {
    return vsnprintf(dst, SIZE_MAX, format, args);
}

int sprintf(char *restrict dst, const char *restrict format, ...) {
    va_list args;
    va_start(args, format);
    int n = vsprintf(dst, format, args);
    va_end(args);
    return n;
}

int vfprintf(FILE *restrict stream, const char *restrict format, va_list args) {
    Output out = {.stream = stream};
    return format_output(&out, format, args);
}

int fprintf(FILE *restrict stream, const char *restrict format, ...) {
    va_list args;
    va_start(args, format);
    int n = vfprintf(stream, format, args);
    va_end(args);
    return n;
}

int vprintf(const char *restrict format, va_list args) {
    return vfprintf(stdout, format, args);
}

int printf(const char *restrict format, ...) {
    va_list args;
    va_start(args, format);
    int n = vprintf(format, args);
    va_end(args);
    return n;
}
