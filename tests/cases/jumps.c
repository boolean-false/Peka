#include <setjmp.h>
#include <math.h>
#include "d2.h"

static jmp_buf mark;
static volatile int visits;
__attribute__((noinline)) static int descend(int depth,int code) {
    volatile int work[17];
    work[0]=depth;
    if (!depth) longjmp(mark,code);
    return descend(depth-1,code)+work[0];
}

int main(void) {
    int k=d2_buttons();
    double x=0.25+k*0.125;
    double y=(sin(x)+cos(x)+tan(x)+atan(x)+atan2(x,2.0))*1000;
    int n=setjmp(mark);
    if (!n) {
        ++visits;
        return descend(4,k);
    }
    return visits*10000+(int)floor(y)+(int)ceil(pow(x,2.0))+n;
}
