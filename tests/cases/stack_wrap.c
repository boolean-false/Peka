#include "d2.h"

int main(void) {
    unsigned count = 0x40000001u + d2_buttons();
    volatile unsigned data[count];
    data[0] = 123;
    return (int)data[0];
}
