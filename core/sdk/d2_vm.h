#ifndef D2_VM_H
#define D2_VM_H

typedef unsigned int d2_u32;
typedef unsigned char d2_u8;

/* Порт - константа от 0 до 65535. Назначение определяет хост */
int d2_sys(int port, int value);
#ifdef __D2CC__
/* Один SYS. Адрес и размер - константы, область зарезервирована при сборке */
int d2_sys_buffer(int port, int address, int bytes);
#endif
void d2_move(int dst, int src, int bytes);
void d2_fill(int dst, int byte, int bytes);

#endif
