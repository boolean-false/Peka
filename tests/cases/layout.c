#include "d2.h"

/* Массив пересёк бы экран при последовательном размещении объектов с адреса 4096 */
_Alignas(64) unsigned char resource[70000];

int main(void) {
    int n = d2_buttons();
    if (n == 8) return d2_present();
    unsigned base = (unsigned)resource;
    if (base < D2_SCREEN + D2_WIDTH * D2_HEIGHT * 4 || (base & 63)) return -1;
    if (resource[n] || resource[69999]) return -2;
    resource[69999] = (unsigned char)n;
    return resource[69999];
}
