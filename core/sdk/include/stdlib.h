#ifndef D2_STDLIB_H
#define D2_STDLIB_H

#include <stddef.h>

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX 32767

void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *ptr, size_t size);
void free(void *ptr);

int abs(int n);
long labs(long n);
double atof(const char *s);
double strtod(const char *restrict s, char **restrict end);
int atoi(const char *s);
long atol(const char *s);
long strtol(const char *restrict s, char **restrict end, int base);
unsigned long strtoul(const char *restrict s, char **restrict end, int base);
int rand(void);
void srand(unsigned seed);
char *getenv(const char *key);
_Noreturn void abort(void);
_Noreturn void exit(int status);
_Noreturn void _Exit(int status);

#endif
