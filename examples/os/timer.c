/* Фоновая задача без stdio. Команда start timer 1000 создаёт метку через секунду */
#include <d2_os.h>
#include <fcntl.h>
#include <stdlib.h>

int main(void) {
    char args[256];
    int ms=d2_arguments(args,sizeof(args))>0?atoi(args):1000;
    if (ms<1 || ms>60000) return 1;
    unsigned start=d2_millis();
    d2_sleep_ms(ms);
    unsigned elapsed=(d2_millis()-start)&0x7fffffffu;
    char line[]="0000000000 ms\n";
    int first=10;
    do { line[--first]='0'+elapsed%10; elapsed/=10; } while (elapsed);
    int size=sizeof(line)-1-first;
    const char path[]="timer.txt";
    if (d2_request(D2_OPEN,3,0,O_WRONLY|O_CREAT|O_TRUNC,path,sizeof(path),0)<0) return 2;
    int n=d2_request(D2_WRITE,3,0,0,line+first,size,0);
    return d2_request(D2_CLOSE,3,0,0,0,0,0)<0 || n!=size?3:0;
}
