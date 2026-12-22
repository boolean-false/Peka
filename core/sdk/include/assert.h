#pragma once
#include <stdlib.h>
#include <stdio.h>
#define assert(expr) ((expr)?(void)0:(fprintf(stderr,"%s(%d): %s\n",__FILE__,__LINE__,#expr),abort()))
