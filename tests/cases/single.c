/* Память, вызов, промежуточное округление и преобразование битов binary32 */
#include "d2.h"

typedef union { float x; unsigned u; } Number;
static volatile float table[4]={1.234567f,0x1p-140f,-3.1415926f,-0.0f};

__attribute__((noinline)) static float step(float a,float b) {
    return (a+b)*1.007f / (b+1.5f);
}

__attribute__((noinline)) static long long chooseWide(float x,float y) {
    return !(x<y) ? 0x712345678LL : 0x234567891LL;
}

/* На NaN переход по отрицанию x<y отличается от x>=y */
__attribute__((noinline)) static unsigned order(float x,float y) {
    volatile unsigned mask=0;
    if (x==y) mask+=1;
    if (x!=y) mask+=2;
    if (x<y) mask+=4;
    if (x>=y) mask+=8;
    if (x>y) mask+=16;
    if (x<=y) mask+=32;
    if (!(x<y)) mask+=64;
    if (!(x>=y)) mask+=128;
    if (!(x>y)) mask+=256;
    if (!(x<=y)) mask+=512;
    volatile unsigned result=(x>=y)*3u + (!(x>y))*5u + (x==y)*7u + (x!=y)*11u;
    long long wide=chooseWide(x,y);
    return mask ^ result ^ (unsigned)(wide >> 5);
}

int main(void) {
    unsigned k=d2_buttons();
    float x=table[k&3], y=(float)(0x80000080u+65*k);
    volatile double huge=1.0e308;
    if (!k && ((k?x:huge)!=huge || (k?x:1.0e308)!=huge)) return -1;
    volatile double zero=0.0;
    Number neg={.x=(float)-zero},abs0={.x=(float)__builtin_fabs(-zero)};
    if (neg.u!=0x80000000u || abs0.u!=0) return -2;
    Number p={.x=x},q={.u=0x3f800001+k};
    Number nan={.u=0x7fc00000};
    unsigned check=p.u ^ (unsigned)y ^ order(k==4?nan.x:x,k==5?nan.x:0);
    for (unsigned i=0;i<9;i++) {
        x=step(x,q.x);
        q.x=(float)((double)q.x+0.00000273);
    }
    table[0]=x;
    p.x=table[0];
    return (int)(check^p.u^q.u^(unsigned)(int)(x*1000000.0f));
}
