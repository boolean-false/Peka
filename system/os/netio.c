#include "system.h"
#include "netio.h"

const char *net_error(int code) {
    switch (code) {
        case -9: return "Соединение закрыто";
        case -11: return "Ресурс пока занят";
        case -13: return "Доступ запрещён";
        case -24: return "Исчерпан лимит открытых соединений";
        case -32: case -104: return "Связь с другим ПК прервалась";
        case -38: return "Внешняя сеть отключена или недоступна";
        case -71: return "Неожиданный ответ другой программы";
        case -90: return "Слишком большой пакет или ответ";
        case -98: return "Порт уже занят";
        case -100: return "Нет связи. Проверьте Wi-Fi или Ethernet";
        case -101: return "Нет выхода в интернет. Проверьте настройки роутера";
        case -110: return "Истекло время ожидания";
        case -111: return "Нет ответа. Сначала запустите программу на другом ПК";
        case -113: return "ПК не найден. Проверьте NET PEERS";
        default: return problem(code);
    }
}

int net_ready(int fd,unsigned events,unsigned ms) {
    int ready=d2_net_wait(fd,events,ms);
    return ready<0?ready:ready?0:-110;
}

int net_exact(int fd,void *data,unsigned len,int sending) {
    unsigned char *p=data;
    while (len) {
        int n=sending?d2_net_write(fd,p,len):d2_net_read(fd,p,len);
        if (n==D2_NET_AGAIN) {
            int rc=net_ready(fd,sending?D2_NET_OUT:D2_NET_IN,30000);
            if (rc) return rc;
            continue;
        }
        if (n<=0) return n?n:-104;
        len-=n;
        p+=n;
    }
    return 0;
}

/* Короткая сигнатура разделяет прикладные протоколы на одном порту */
int net_session(const char *host,unsigned port,const char *signature) {
    int fd;
    if (*host) fd=d2_net_connect(host,port);
    else {
        int listener=d2_net_listen(port);
        if (listener<0) return listener;
        do fd=d2_net_wait(listener,D2_NET_IN,60000); while (!fd);
        if (fd>0) fd=d2_net_accept(listener);
        d2_net_close(listener);
    }
    return net_handshake(fd,signature);
}

int net_handshake(int fd,const char *signature) {
    if (fd<0) return fd;
    char hello[4];
    memcpy(hello,signature,4);
    int rc=net_exact(fd,hello,4,1);
    if (!rc) rc=net_exact(fd,hello,4,0);
    if (!rc && memcmp(hello,signature,4)) rc=-71;
    if (!rc) return fd;
    d2_net_close(fd);
    return rc;
}
