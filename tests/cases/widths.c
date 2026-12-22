#include "d2.h"

int main(void) {
    int a=d2_buttons()-17;
    signed char narrow=(signed char)a;
    unsigned short x=(unsigned short)(a*19);
    return (narrow*251 + x) / 3;
}
