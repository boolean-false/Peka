/* Сначала на соседнем ПК запустите lua reply.lua */
#include <d2_net.h>
#include <stdio.h>

static d2_datagram message;

int main(void) {
    int fd=d2_net_udp(0);
    if (fd<0) { printf("Нет сокета   %d\n",fd); return 1; }
    strcpy(message.address.host,"255.255.255.255");
    message.address.port=7420;
    const char hello[]="Привет из C!";
    memcpy(message.data,hello,sizeof(hello));
    int n=d2_net_sendto(fd,&message,sizeof(hello));
    if (n>=0) n=d2_net_wait(fd,D2_NET_IN,5000);
    if (n>0) n=d2_net_recvfrom(fd,&message);
    d2_net_close(fd);
    if (n<=0) { puts("Нет ответа. Запустите reply.lua на другом ПК."); return 1; }
    printf("%s   %.*s\n",message.address.host,n,(char *)message.data);
    return 0;
}
