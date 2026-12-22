/* Лексический разбор остаётся в Dev. В окно уходят только видимые строки и индексы палитры */
#include <desk.h>
#include <ctype.h>

static int keyword(const char *s,int n,int lua) {
    const char *dict=lua?
        "and break do else elseif end false for function goto if in local nil not or repeat return then true until while":
        "auto break case char const continue default do double else enum extern float for goto if inline int long register return short signed sizeof static struct switch typedef union unsigned void volatile while restrict _Bool _Static_assert NULL true false";
    while (*dict) {
        const char *word=dict;
        while (*dict && *dict!=' ') dict++;
        if (dict-word==n && !memcmp(word,s,n)) return 1;
        if (*dict) dict++;
    }
    return 0;
}

static int lua_bracket(const char *s) {
    if (*s!='[') return 0;
    int i=1;
    while (s[i]=='=') i++;
    return s[i]=='['?i+1:0;
}

static const char *lua_long(const char *s,int n) {
    s+=n;
    while (*s) {
        if (*s++!=']') continue;
        int i=0;
        while (s[i]=='=') i++;
        if (i==n-2 && s[i]==']') return s+i+1;
    }
    return s;
}

void highlight(const char *text,unsigned char *colors,int lua) {
    const char *p=text;
    while (*p) {
        const char *start=p;
        int color=DESK_INK,c=(unsigned char)*p++;
        if ((!lua && c=='/' && *p=='/') || (lua && c=='-' && *p=='-')) {
            color=35;
            p++;
            int n=lua?lua_bracket(p):0;
            if (n) p=lua_long(p,n);
            else while (*p && *p!='\n') p++;
        } else if (!lua && c=='/' && *p=='*') {
            color=35;
            p++;
            while (*p && !(p[0]=='*' && p[1]=='/')) p++;
            if (*p) p+=2;
        } else if (lua && c=='[' && lua_bracket(start)) {
            p=lua_long(start,lua_bracket(start));
            color=33;
        } else if (c=='"' || c=='\'') {
            color=33;
            while (*p && *p!='\n') {
                if (*p==c) { p++; break; }
                if (*p=='\\' && p[1]) p++;
                p++;
            }
        } else if (isdigit(c)) {
            color=DESK_NAVY;
            while (isalnum((unsigned char)*p) || *p=='.' || *p=='_') p++;
        } else if (isalpha(c) || c=='_' || (!lua && c=='#')) {
            while (isalnum((unsigned char)*p) || *p=='_') p++;
            if (c=='#' || keyword(start,p-start,lua)) color=46;
            else if (*p=='(') color=DESK_NAVY;
        }
        memset(colors+(start-text),color,p-start);
    }
}
