#include <libc.c>

typedef unsigned long long U64;
typedef long long I64;
U64 __udiv64(U64 a,U64 b) {
    if (!b) __builtin_trap();
    if (!(a>>32)) return b>>32?0:(unsigned)a/(unsigned)b;
    U64 q=0,mask=1;
    while (b<=(a>>1)) { mask<<=1; b<<=1; }
    while (mask) {
        if (b<=a) { q|=mask; a-=b; }
        b>>=1; mask>>=1;
    }
    return q;
}
U64 __urem64(U64 a,U64 b) { return a-__udiv64(a,b)*b; }
I64 __div64(I64 a,I64 b) {
    U64 q=__udiv64(a<0?0-(U64)a:(U64)a,b<0?0-(U64)b:(U64)b);
    return (I64)((a<0)!=(b<0)?0-q:q);
}
I64 __rem64(I64 a,I64 b) { return (I64)((U64)a-(U64)__div64(a,b)*(U64)b); }
