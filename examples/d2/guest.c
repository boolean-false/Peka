#include <d2_vm.h>
#include <stdio.h>

/* Протокол выбирает автор игры. Запрашиваем показание и отдаём новую мощность */
enum { SENSOR=256, MOTOR=257 };

int main(void) {
    int value=d2_sys(SENSOR, 0);
    if (value<0 || value>100) return 1;
    int power=100-value;
    if (d2_sys(MOTOR, power)<0) return 2;
    printf("D2  %d -> %d\n", value, power);
    return 0;
}
