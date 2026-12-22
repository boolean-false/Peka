#ifndef PEKA_NIC_H
#define PEKA_NIC_H

#include <d2_process.h>

/* Порт 37. Версия 1 */
enum {
    D2N_INFO=1, D2N_PEER, D2N_LOOKUP, D2N_LISTEN, D2N_CONNECT, D2N_UDP, D2N_ACCEPT,
    D2N_WRITE, D2N_READ, D2N_SENDTO, D2N_RECVFROM, D2N_ADDRESS, D2N_CLOSE,
    D2N_POLL, D2N_WAIT, D2N_TCP_CONNECT, D2N_UDP_CONNECT, D2N_TCP_OPEN,
    D2N_UDP_OPEN, D2N_HTTP, D2N_STATUS, D2N_HEADERS, D2N_ECHO,
    D2N_WIFI_SCAN, D2N_WIFI_AUTH, D2N_WIFI_LEAVE, D2N_WIFI_REVISION, D2N_WIFI_ASSOCIATE, D2N_WIFI_PROBE
};
enum {
    D2_NET_IN=1, D2_NET_OUT=2, D2_NET_READY=4, D2_NET_ASK=8,
    D2_NET_LINK=1, D2_NET_GATEWAY=2, D2_NET_CONFLICT=4, D2_NET_OVERLOAD=8, D2_NET_ROUTES=16,
    D2_NET_SERVING=32, /* Фоновый ПК обслуживает активного соседа по LAN */
    D2_NET_WIFI=64,
    D2_WIFI_LOCKED=1, D2_WIFI_ASSOCIATED=2, D2_WIFI_ACTIVE=4,
    D2_NET_AGAIN=-11, D2_NET_MTU=32700
};
typedef struct {
    unsigned flags,tx,rx,dropped;
    char ip[16],name[24];
} d2_net_info;
typedef struct {
    unsigned flags;
    char ssid[32];
} d2_wifi_info;
typedef struct {
    unsigned port;
    char host[64];
} d2_address;
typedef struct {
    d2_address address;
    unsigned char data[D2_NET_MTU];
} d2_datagram;

/* Только загрузочная программа и ядро могут задавать владельца сокета */
static inline int d2_nic(d2_call *request,unsigned owner) {
    request->op=owner;
    return d2_sys(D2_NET,(int)(__UINTPTR_TYPE__)request);
}

#endif
