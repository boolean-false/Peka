int islower(int c) { return c >= 'a' && c <= 'z'; }
int isupper(int c) { return c >= 'A' && c <= 'Z'; }
int isalpha(int c) { return islower(c) || isupper(c); }
int isdigit(int c) { return c >= '0' && c <= '9'; }
int isalnum(int c) { return isalpha(c) || isdigit(c); }
int isblank(int c) { return c == ' ' || c == '\t'; }
int isspace(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
int isprint(int c) { return c >= 32 && c < 127; }
int isgraph(int c) { return c > 32 && c < 127; }
int iscntrl(int c) { return (unsigned)c < 32 || c == 127; }
int ispunct(int c) { return isgraph(c) && !isalnum(c); }
int toupper(int c) { return islower(c) ? c - 32 : c; }
int tolower(int c) { return isupper(c) ? c + 32 : c; }
int isxdigit(int c) { return isdigit(c) || (tolower(c) >= 'a' && tolower(c) <= 'f'); }

void *memcpy(void *restrict dst, const void *restrict src, size_t count) {
    if (count) __builtin_memcpy(dst, src, count);
    return dst;
}

void *memmove(void *dst, const void *src, size_t count) {
    if (count) __builtin_memmove(dst, src, count);
    return dst;
}

void *memset(void *dst, int byte, size_t count) {
    if (count) __builtin_memset(dst, byte, count);
    return dst;
}

int memcmp(const void *a, const void *b, size_t count) {
    const unsigned char *x = a, *y = b;
    for (size_t i = 0; i < count; ++i)
        if (x[i] != y[i]) return x[i] - y[i];
    return 0;
}

void *memchr(const void *src, int byte, size_t count) {
    const unsigned char *p = src;
    for (size_t i = 0; i < count; ++i)
        if (p[i] == (unsigned char)byte) return (void *)(p + i);
    return NULL;
}

size_t strnlen(const char *s, size_t limit) {
    size_t i = 0;
    while (i < limit && s[i]) ++i;
    return i;
}

size_t strlen(const char *s) { return strnlen(s, SIZE_MAX); }

char *strcpy(char *restrict dst, const char *restrict src) {
    return memcpy(dst, src, strlen(src) + 1);
}

char *strncpy(char *restrict dst, const char *restrict src, size_t count) {
    size_t n = strnlen(src, count);
    memcpy(dst, src, n);
    if (count > n) memset(dst + n, 0, count - n);
    return dst;
}

char *strcat(char *restrict dst, const char *restrict src) {
    strcpy(dst + strlen(dst), src);
    return dst;
}

char *strncat(char *restrict dst, const char *restrict src, size_t count) {
    size_t n = strnlen(src, count);
    char *end = dst + strlen(dst);
    memcpy(end, src, n);
    end[n] = 0;
    return dst;
}

int strncmp(const char *a, const char *b, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        int x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (!x || x != y) return x - y;
    }
    return 0;
}

int strcmp(const char *a, const char *b) { return strncmp(a, b, SIZE_MAX); }

int strncasecmp(const char *a, const char *b, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        int x = tolower((unsigned char)a[i]), y = tolower((unsigned char)b[i]);
        if (!x || x != y) return x - y;
    }
    return 0;
}

int strcasecmp(const char *a, const char *b) { return strncasecmp(a, b, SIZE_MAX); }

char *strchr(const char *s, int c) {
    do {
        if (*s == (char)c) return (char *)s;
    } while (*s++);
    return NULL;
}

char *strrchr(const char *s, int c) {
    const char *last = NULL;
    do {
        if (*s == (char)c) last = s;
    } while (*s++);
    return (char *)last;
}

char *strstr(const char *s, const char *part) {
    size_t n = strlen(part);
    if (!n) return (char *)s;
    while (*s) {
        if (strncmp(s, part, n) == 0) return (char *)s;
        ++s;
    }
    return NULL;
}
