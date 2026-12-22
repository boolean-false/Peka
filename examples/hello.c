#include "d2.h"

int main(void) {
    const char *message = "Hello from D2IR!\n";
    while (*message) d2_putc(*message++);
    return 42;
}
