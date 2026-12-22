#ifndef D2_COMMANDS_H
#define D2_COMMANDS_H

/* Обе оболочки исполняют одни и те же команды */
static inline char *shell_skip(char *p) {
    while (*p==' ' || *p=='\t') p++;
    return p;
}

static inline char *shell_token(char **cursor) {
    char *start=shell_skip(*cursor),*p=start;
    if (*p=='"') {
        start=++p;
        while (*p && *p!='"') p++;
    } else while (*p && *p!=' ' && *p!='\t') p++;
    if (*p) *p++=0;
    *cursor=shell_skip(p);
    return start;
}

int shell_tty(unsigned op,const char *s,int color);
int shell_launch(const char *name,const char *args,int background);
int shell_interactive(void);
int shell_power(int action);
int shell_command(char *line,const char *cwd);
int shell_complete(char *line,int cursor);
int shell_redirected(void);
int shell_read(int event,const char *prefix,char *line);
int shell_stream(const char *name,const char *args);
void shell_stream_output(const char *text,unsigned n);
int shell_file(const char *path,const char *args);
int shell_mask(const char *pattern,const char *s);
int shell_lookup(char *path,const char *name);

#endif
