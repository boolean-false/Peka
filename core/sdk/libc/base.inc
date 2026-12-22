/* Один модуль для выборочного связывания. Все адреса относятся к памяти гостя */
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int errno;

extern unsigned __d2_heap_base(void);
extern unsigned __d2_heap_size(void);
extern _Noreturn void __d2_exit(int);
void __d2_flush_output(void);

_Noreturn void _Exit(int status) { __d2_exit(status); }
_Noreturn void exit(int status) { __d2_flush_output(); _Exit(status); }
_Noreturn void abort(void) { __builtin_trap(); }

#include "bytes.inc"
#include "numbers.inc"
