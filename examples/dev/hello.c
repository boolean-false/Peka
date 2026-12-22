#include <stdio.h>

static int sum(int n) {
    int value=0;
    for (int i=1;i<=n;i++) value+=i;
    return value;
}

int main(void) {
    int n = 10;
    printf("Привет из PekOS! 1 + ... + %d = %d\n",
           n, sum(n));
    return 0;
}
