/* Нативный эталон для небольших программ, читающих кнопки */
#include <stdio.h>
#include <stdlib.h>
#include "d2.h"
#undef main

int guest_main(void);
static int keys;

int d2_sys(int port, int arg) {
    if (port == D2_BUTTONS && arg == 0) return keys;
    abort();
}

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    keys = atoi(argv[1]);
    printf("%d\n", guest_main());
    return 0;
}
