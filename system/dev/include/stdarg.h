#pragma once
typedef unsigned char *va_list;
unsigned char *__d2_args(void);
#define va_start(list,last) ((list)=__d2_args())
#define va_copy(dst,src) ((dst)=(src))
#define __va_step(type) ((sizeof(type)+3)&~3u)
#define va_arg(list,type) (*(type *)(((list)+=__va_step(type))-__va_step(type)))
#define va_end(list) ((void)0)
