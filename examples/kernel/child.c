/* Свой протокол. У приложения нет диска, клавиатуры или консоли PekOS */
#include <d2_process.h>

int main(void) {
    if (d2_sys(D2_DEVICE_REQUEST,0)!=-1 || d2_sys(D2_SERIAL,'!')!=-1) return 1;
    char message[]="OK";
    if (d2_request(42,0,0,0,message,sizeof(message),1)!=7 || message[0]!='+') return 2;
    d2_putc('K');
    return 0;
}
