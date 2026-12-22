#ifndef D2_BUILD_H
#define D2_BUILD_H
#include <d2_os.h>
#include <string.h>

/* Запрос относится к одному сохранённому исходнику. Строки нумеруются с единицы */
typedef struct {
    char output[256],message[208];
    int line;
} d2_build;

static inline int d2_source(const char *file) {
    const char *s=strrchr(file,'.');
    return s && (!strcasecmp(s,".c") || !strcasecmp(s,".lua"));
}

int build_file(const char *path,d2_build *report,void (*log)(const char *));
#endif
