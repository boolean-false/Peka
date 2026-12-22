#include <stdio.h>
#include "sum.h"

#ifndef LIMIT
#define LIMIT 10
#endif

int main(void) {
    printf("%s %d = %d\n",title,LIMIT,total(LIMIT));
    return 0;
}
