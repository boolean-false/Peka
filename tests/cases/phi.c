#include "d2.h"

int main(void) {
    int a=5, b=8;
    for (int n=d2_buttons()+13; n>0; n--) {
        int next = a+b;
        a=b;
        b=next;
    }
    return a;
}
