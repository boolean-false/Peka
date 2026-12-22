#ifndef PEKA_NET_H
#define PEKA_NET_H

#include <d2_os.h>
#include <stdlib.h>
#include <string.h>

#include <d2_nic.h>

enum {
    D2N_WIFI_JOIN=256, D2N_WIFI_FORGET, D2N_WIFI_SAVED,
    D2_WIFI_SAVED=8
};

static inline int d2_net_call(unsigned op,int fd,unsigned arg,const void *buf,unsigned input,unsigned output) {
    return d2_request(D2_NETWORK,fd,arg,op,buf,input,output);
}
static inline int d2_net_config(d2_net_info *info) {
    return d2_net_call(D2N_INFO,0,0,info,0,sizeof(*info));
}
/* Список по имени, начиная с нуля. Конец списка возвращает -2 */
static inline int d2_wifi_scan(unsigned index,d2_wifi_info *info) {
    return d2_net_call(D2N_WIFI_SCAN,0,index,info,0,sizeof(*info));
}
/* Нулевая версия разрешает операцию без ранее открытого списка */
static inline int d2_wifi_revision(void) {
    return d2_net_call(D2N_WIFI_REVISION,0,0,0,0,0);
}
static inline int d2_wifi_join_at(const char *ssid,const char *password,unsigned revision) {
    char buf[64];
    if (!ssid) return -22;
    if (!password) password="";
    unsigned a=strlen(ssid),b=strlen(password);
    if (!a || a>31 || b>32) return -22;
    memcpy(buf,ssid,a+1);
    memcpy(buf+a+1,password,b);
    return d2_net_call(D2N_WIFI_JOIN,0,revision,buf,a+b+1,0);
}
static inline int d2_wifi_join(const char *ssid,const char *password) {
    return d2_wifi_join_at(ssid,password,0);
}
static inline int d2_wifi_leave_at(unsigned revision) {
    return d2_net_call(D2N_WIFI_LEAVE,0,revision,0,0,0);
}
static inline int d2_wifi_leave(void) {
    return d2_wifi_leave_at(0);
}
static inline int d2_wifi_forget_at(const char *ssid,unsigned revision) {
    return d2_net_call(D2N_WIFI_FORGET,0,revision,ssid,strlen(ssid)+1,0);
}
static inline int d2_wifi_forget(const char *ssid) {
    return d2_wifi_forget_at(ssid,0);
}
static inline int d2_wifi_saved(unsigned index,d2_wifi_info *info) {
    return d2_net_call(D2N_WIFI_SAVED,0,index,info,0,sizeof(*info));
}
static inline int d2_net_peer(unsigned index,d2_net_info *info) {
    return d2_net_call(D2N_PEER,0,index,info,0,sizeof(*info));
}
static inline int d2_net_lookup(const char *host,d2_net_info *info) {
    unsigned len=strlen(host);
    if (!len || len>=sizeof(*info)) return -22;
    memmove(info,host,len);
    return d2_net_call(D2N_LOOKUP,0,0,info,len,sizeof(*info));
}
static inline int d2_net_listen(unsigned port) {
    return d2_net_call(D2N_LISTEN,0,port,0,0,0);
}
static inline int d2_net_connect(const char *host,unsigned port) {
    return d2_net_call(D2N_CONNECT,0,port,host,strlen(host),0);
}
static inline int d2_net_udp(unsigned port) {
    return d2_net_call(D2N_UDP,0,port,0,0,0);
}
static inline int d2_net_accept(int fd) {
    return d2_net_call(D2N_ACCEPT,fd,0,0,0,0);
}
static inline int d2_net_write(int fd,const void *data,unsigned len) {
    return d2_net_call(D2N_WRITE,fd,0,data,len,0);
}
static inline int d2_net_read(int fd,void *data,unsigned len) {
    return d2_net_call(D2N_READ,fd,0,data,0,len);
}
static inline int d2_net_sendto(int fd,const d2_datagram *packet,unsigned len) {
    if (len>D2_NET_MTU) return -90;
    return d2_net_call(D2N_SENDTO,fd,0,packet,sizeof(packet->address)+len,0);
}
static inline int d2_net_recvfrom(int fd,d2_datagram *packet) {
    return d2_net_call(D2N_RECVFROM,fd,0,packet,0,sizeof(*packet));
}
static inline int d2_net_address(int fd,d2_address *peer) {
    return d2_net_call(D2N_ADDRESS,fd,0,peer,0,sizeof(*peer));
}
static inline int d2_net_close(int fd) {
    return d2_net_call(D2N_CLOSE,fd,0,0,0,0);
}
/* Результат - маска готовых событий, 0 по таймауту или отрицательная ошибка */
static inline int d2_net_wait(int fd,unsigned events,unsigned ms) {
    if (!events || events>15 || ms>60000) return -22;
    return d2_net_call(ms?D2N_WAIT:D2N_POLL,fd,events|(ms<<16),0,0,0);
}

/* Внешние операции начинаются только после разрешения игрока */
static inline int d2_tcp_connect(const char *host,unsigned port) {
    return d2_net_call(D2N_TCP_CONNECT,0,port,host,strlen(host),0);
}
static inline int d2_udp_connect(const char *host,unsigned port) {
    return d2_net_call(D2N_UDP_CONNECT,0,port,host,strlen(host),0);
}
static inline int d2_tcp_open(unsigned port) {
    return d2_net_call(D2N_TCP_OPEN,0,port,0,0,0);
}
static inline int d2_udp_open(unsigned port) {
    return d2_net_call(D2N_UDP_OPEN,0,port,0,0,0);
}
/* Метод, URL и заголовки - три строки с завершающим нулём. Дальше двоичное тело */
static inline int d2_http_request(const void *request,unsigned len,unsigned timeout_ms) {
    return d2_net_call(D2N_HTTP,0,timeout_ms,request,len,0);
}
static inline int d2_http_open(const char *method,const char *url,const char *headers,
                               const void *body,unsigned len,unsigned timeout_ms) {
    if (!method || !url || (len && !body) || timeout_ms>60000) return -22;
    if (!headers) headers="";
    unsigned a=strlen(method)+1,b=strlen(url)+1,c=strlen(headers)+1;
    if (len>D2_CALL_MAX || a+b+c>D2_CALL_MAX-len) return -90;
    char *buf=malloc(a+b+c+len);
    if (!buf) return -12;
    memcpy(buf,method,a);
    memcpy(buf+a,url,b);
    memcpy(buf+a+b,headers,c);
    if (len) memcpy(buf+a+b+c,body,len);
    int fd=d2_http_request(buf,a+b+c+len,timeout_ms);
    free(buf);
    return fd;
}
static inline int d2_http_status(int fd) {
    return d2_net_call(D2N_STATUS,fd,0,0,0,0);
}
static inline int d2_http_headers(int fd,char *out,unsigned capacity) {
    return d2_net_call(D2N_HEADERS,fd,0,out,0,capacity);
}

#endif
