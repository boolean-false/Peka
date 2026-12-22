#include "sum.h"

const char title[]="1 + ... +";

int total(int n) {
    int sum=0;
    for (int i=1;i<=n;i++) sum+=i;
    return sum;
}
