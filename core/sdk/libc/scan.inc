/* Сканер работает прямо на диапазоне файла. За концом ресурса может не быть нуля */
typedef struct {
    const unsigned char *data;
    size_t size, pos;
    int eof;
} Input;

static int peek(Input *in) {
    if (in->pos < in->size) return in->data[in->pos];
    in->eof = 1;
    return EOF;
}

static int in_set(const char *begin, const char *end, int c) {
    int invert = *begin == '^';
    if (invert) ++begin;
    while (begin < end) {
        int lo = (unsigned char)*begin++;
        if (end - begin >= 2 && *begin == '-') {
            int hi = (unsigned char)begin[1];
            if (lo <= c && c <= hi) return !invert;
            begin += 2;
        } else if (lo == c) return !invert;
    }
    return invert;
}

static int scan_input(Input *in, const char *format, va_list args) {
    int assigned = 0;
    const char *p = format;
    while (*p) {
        int c = (unsigned char)*p++;
        if (isspace(c)) {
            while (isspace(peek(in))) ++in->pos;
            continue;
        }
        if (c != '%' || *p == '%') {
            if (c == '%') ++p;
            if (peek(in) != c) break;
            ++in->pos;
            continue;
        }
        int skip = *p == '*';
        if (skip) ++p;
        int field = field_width(&p);
        if (field < 0) return assigned ? assigned : EOF;
        enum Length len = length_spec(&p);
        int spec = *p++;
        if (spec != '[' && spec != 'c') {
            while (isspace(peek(in))) ++in->pos;
        }
        if (peek(in) == EOF) break;
        size_t width = field ? (size_t)field : SIZE_MAX;
        size_t left = in->size - in->pos;
        const char *s = (const char *)in->data + in->pos;
        size_t n = 0;
        if (spec == 's' || spec == 'c' || spec == '[') {
            if (len != NORMAL) return fail(EINVAL);
            if (spec == 'c') {
                n = field ? (size_t)field : 1;
                if (n > left) {
                    in->pos = in->size;
                    in->eof = 1;
                    break;
                }
            } else if (spec == 's') {
                while (n < width && n < left && !isspace((unsigned char)s[n])) ++n;
            } else {
                const char *begin = p;
                if (*p == '^') ++p;
                if (*p == ']') ++p;
                while (*p && *p != ']') ++p;
                if (!*p) return fail(EINVAL);
                while (n < width && n < left && in_set(begin, p, (unsigned char)s[n])) ++n;
                ++p;
            }
            if (!n) break;
            if (!skip) {
                char *dst = va_arg(args, char *);
                memcpy(dst, s, n);
                if (spec != 'c') dst[n] = 0;
            }
        } else if (spec == 'f' || spec == 'e' || spec == 'g' ||
                   spec == 'F' || spec == 'E' || spec == 'G') {
            if (len != NORMAL && len != LONG) return fail(EINVAL);
            double value = decimal(s, width < left ? width : left, &n);
            if (!n) break;
            if (!skip) {
                if (len == LONG) *va_arg(args, double *) = value;
                else *va_arg(args, float *) = (float)value;
            }
        } else {
            unsigned base;
            if (spec == 'i') base = 0;
            else if (spec == 'd' || spec == 'u') base = 10;
            else if (spec == 'o') base = 8;
            else if (spec == 'x' || spec == 'X') base = 16;
            else return fail(EINVAL);
            if (len == WIDE) return fail(EINVAL);
            int sign = spec == 'i' || spec == 'd';
            unsigned value = number(s, width < left ? width : left, &n, base, sign);
            if (!n) break;
            if (!skip) {
                if (sign) {
                    if (len == BYTE) *va_arg(args, signed char *) = (signed char)value;
                    else if (len == SHORT) *va_arg(args, short *) = (short)value;
                    else if (len == LONG) *va_arg(args, long *) = (long)value;
                    else if (len == SIZE) *va_arg(args, ptrdiff_t *) = (ptrdiff_t)value;
                    else *va_arg(args, int *) = (int)value;
                } else {
                    if (len == BYTE) *va_arg(args, unsigned char *) = (unsigned char)value;
                    else if (len == SHORT) *va_arg(args, unsigned short *) = (unsigned short)value;
                    else if (len == LONG) *va_arg(args, unsigned long *) = value;
                    else if (len == SIZE) *va_arg(args, size_t *) = value;
                    else *va_arg(args, unsigned *) = value;
                }
            }
        }
        in->pos += n;
        if (n == left && n < width && spec != 'c') in->eof = 1;
        if (!skip) ++assigned;
    }
    return !assigned && in->eof ? EOF : assigned;
}

int sscanf(const char *restrict s, const char *restrict format, ...) {
    Input in = {.data = (const unsigned char *)s, .size = strlen(s)};
    va_list args;
    va_start(args, format);
    int n = scan_input(&in, format, args);
    va_end(args);
    return n;
}
