/* Переводим литерал в двоичную дробь целочисленно, с одним округлением.
   Так одинаково читаются DBL_MAX и шестнадцатеричные числа на обоих этапах сборки */
#include "source.h"
#include "object.h"
#include <ctype.h>

typedef struct {
    unsigned short limb[256];
    int count;
} Natural;

static void scale(Natural *x,unsigned factor,unsigned carry) {
    for (int i=0;i<x->count;i++) {
        unsigned p=x->limb[i]*factor+carry;
        x->limb[i]=p;
        carry=p>>16;
    }
    if (carry) {
        if (x->count==256) fail("Слишком длинная константа");
        x->limb[x->count++]=carry;
    }
}
static int cmp(Natural *a,Natural *b) {
    if (a->count!=b->count) return a->count-b->count;
    for (int i=a->count-1;i>=0;i--)
        if (a->limb[i]!=b->limb[i]) return (int)a->limb[i]-b->limb[i];
    return 0;
}
static void subtract(Natural *a,Natural *b) {
    int borrow=0;
    for (int i=0;i<a->count;i++) {
        int n=(int)a->limb[i]-borrow-(i<b->count?b->limb[i]:0);
        a->limb[i]=n;
        borrow=n<0;
    }
    while (a->count && !a->limb[a->count-1]) a->count--;
}
static int token_digit(int c) {
    if (c>='0' && c<='9') return c-'0';
    if ((c|32)>='a' && (c|32)<='f') return (c|32)-'a'+10;
    return 16;
}

double cc_number(const char *text,char **end,int base) {
    Natural a,b;
    a.count=0; b.count=1; b.limb[0]=1;
    const char *s=text+(base==16?2:0);
    int power=0,decimal=0,digits=0,sticky=0;
    while (*s) {
        if (!decimal && *s=='.') { decimal=1; s++; continue; }
        int d=token_digit(*s);
        if (d>=base) break;
        if (decimal) power--;
        if (digits>=800) { sticky|=d; power++; }
        else if (digits || d) { scale(&a,base,d); digits++; }
        s++;
    }
    if (base==16) power*=4;
    if ((*s|32)==(base==16?'p':'e')) {
        s++;
        int minus=*s=='-';
        if (*s=='+' || minus) s++;
        if (!isdigit(*s)) fail("Нет показателя степени");
        int e=0;
        while (isdigit(*s)) {
            if (e<100000000) e=e*10+(*s-'0');
            s++;
        }
        power+=minus?-e:e;
    }
    *end=(char *)s;
    if (!digits || power+(base==16?4:1)*digits<(base==16?-1075:-324)) return 0;
    if (power+(base==16?4:1)*digits>(base==16?1028:310)) fail("Переполнение константы");
    if (base==10) {
        for (int i=0;i<power;i++) scale(&a,5,0);
        for (int i=power;i<0;i++) scale(&b,5,0);
    }
    while (cmp(&a,&b)>=0) { scale(&b,2,0); power++; }
    while (cmp(&a,&b)<0) { scale(&a,2,0); power--; }
    int single=(*s|32)=='f',bits=single?23:52;
    int max=single?127:1023,min=1-max;
    if (power>max) fail("Переполнение константы");
    if (power<min-bits-1) return 0;
    int exp=power<min?min:power;
    uint64_t value=0;
    for (int i=0;i<=bits+power-exp;i++) {
        value<<=1;
        if (cmp(&a,&b)>=0) { value++; subtract(&a,&b); }
        scale(&a,2,0);
    }
    int round=cmp(&a,&b);
    if (round>0 || (!round && (sticky || (value&1)))) value++;
    if (power==max && (value>>(bits+1))) fail("Переполнение константы");
    value+=(uint64_t)(exp-min)<<bits;
    if (single) {
        union { unsigned u; float f; } u;
        u.u=(unsigned)value;
        return u.f;
    }
    union { volatile unsigned w[2]; double d; } u;
    u.w[0]=(unsigned)value;
    u.w[1]=(unsigned)(value>>32);
    return u.d;
}
