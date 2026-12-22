#include "d2.h"

int main(void) {
    unsigned x = 0x93af0551u + 19u * d2_buttons();
    return (int)(__builtin_bswap32(x) ^ __builtin_bswap16(x) ^
                 __builtin_bitreverse32(x) ^ __builtin_bitreverse16(x) ^ __builtin_bitreverse8(x));
}
