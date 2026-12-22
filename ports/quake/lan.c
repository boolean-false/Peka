/* Драйвер LAN для штатного протокола Datagram в локальной сборке.
   Игра использует только локальную сеть мира */
#include "quakedef.h"
#include "net_udp.h"
#include <d2_net.h>

static int control=-1,listener=-1;
static d2_datagram packet;

static int octets(const char *text,byte *ip) {
    for (int i=0;i<4;i++) {
        unsigned n=0;
        if (*text<'0' || *text>'9') return -1;
        do {
            n=n*10+(*text++-'0');
            if (n>255) return -1;
        } while (*text>='0' && *text<='9');
        ip[i]=n;
        if (i<3 && *text++!='.') return -1;
    }
    return *text?-1:0;
}

static void format_ip(char *dest,const byte *ip) {
    snprintf(dest,16,"%u.%u.%u.%u",ip[0],ip[1],ip[2],ip[3]);
}

/* net_dgrm использует сетевой порядок байтов и для маски адреса */
unsigned long inet_addr(const char *text) {
    unsigned long n=0;
    return octets(text,(byte *)&n)?~0ul:n;
}

char *D2_AddrView(unsigned long addr) {
    static char name[16];
    format_ip(name,(const byte *)&addr);
    return name;
}

int UDP_SetSocketPort(struct qsockaddr *addr,int port) {
    if (port<1 || port>65535) return -1;
    addr->sa_data[0]=port>>8;
    addr->sa_data[1]=port;
    return 0;
}

int UDP_GetSocketPort(struct qsockaddr *addr) {
    return addr->sa_data[0]*256+addr->sa_data[1];
}

static int fill(struct qsockaddr *addr,const char *ip,int port) {
    memset(addr,0,sizeof(*addr));
    addr->sa_family=2;
    return octets(ip,addr->sa_data+2)?-1:UDP_SetSocketPort(addr,port);
}

int UDP_OpenSocket(int port) {
    int fd=d2_net_udp(port);
    return fd<0?-1:fd;
}

int UDP_CloseSocket(int fd) {
    return d2_net_close(fd);
}

int UDP_Init(void) {
    d2_net_info info;
    if (COM_CheckParm("-noudp") || d2_net_config(&info)<0) return -1;
    control=UDP_OpenSocket(0);
    if (control<0) return -1;
    strcpy(my_tcpip_address,info.ip);
    tcpipAvailable=true;
    if (!Q_strcmp(hostname.string,"UNNAMED")) Cvar_Set("hostname",info.name);
    return control;
}

void UDP_Listen(qboolean active) {
    if (!active && listener>=0) {
        UDP_CloseSocket(listener);
        listener=-1;
    } else if (active && listener<0) {
        listener=UDP_OpenSocket(net_hostport);
        if (listener<0) Con_Printf("LAN port %d busy\n",net_hostport);
    }
}

void UDP_Shutdown(void) {
    UDP_Listen(false);
    if (control>=0) UDP_CloseSocket(control);
    control=-1;
    tcpipAvailable=false;
}

int UDP_Connect(int fd,struct qsockaddr *addr) {
    return fd>0 && addr->sa_family==2?0:-1;
}

int UDP_CheckNewConnections(void) {
    return listener>0 && d2_net_wait(listener,D2_NET_IN,0)>0?listener:-1;
}

int UDP_Read(int fd,byte *data,int size,struct qsockaddr *source) {
    int n=d2_net_recvfrom(fd,&packet);
    if (n==D2_NET_AGAIN || n==-90) return 0;
    if (n<0) return -1;
    if (n>size || fill(source,packet.address.host,packet.address.port)<0) return 0;
    memcpy(data,packet.data,n);
    return n;
}

static int send_packet(int fd,byte *data,int len,int port) {
    if (len<=0 || len>D2_NET_MTU) return -1;
    packet.address.port=port;
    memcpy(packet.data,data,len);
    return d2_net_sendto(fd,&packet,len)<0?-1:len;
}

int UDP_Write(int fd,byte *data,int len,struct qsockaddr *dest) {
    format_ip(packet.address.host,dest->sa_data+2);
    return send_packet(fd,data,len,UDP_GetSocketPort(dest));
}

int UDP_Broadcast(int fd,byte *data,int len) {
    strcpy(packet.address.host,"255.255.255.255");
    return send_packet(fd,data,len,net_hostport);
}

char *UDP_AddrToString(struct qsockaddr *addr) {
    static char result[32];
    char ip[16];
    format_ip(ip,addr->sa_data+2);
    snprintf(result,sizeof(result),"%s:%d",ip,UDP_GetSocketPort(addr));
    return result;
}

int UDP_GetSocketAddr(int fd,struct qsockaddr *addr) {
    d2_address bound;
    if (d2_net_address(fd,&bound)) return -1;
    return fill(addr,bound.host,bound.port);
}

int UDP_GetNameFromAddr(struct qsockaddr *addr,char *name) {
    format_ip(name,addr->sa_data+2);
    return 0;
}

int UDP_GetAddrFromName(char *text,struct qsockaddr *addr) {
    char name[32];
    const char *colon=strchr(text,':');
    int port=net_hostport;
    unsigned n=colon?(unsigned)(colon-text):strlen(text);
    if (!n || n>=sizeof(name)) return -1;
    memcpy(name,text,n);
    name[n]=0;
    if (colon) {
        port=0;
        for (const char *p=colon+1;*p;p++) {
            if (*p<'0' || *p>'9') return -1;
            port=port*10+*p-'0';
            if (port>65535) return -1;
        }
    }
    d2_net_info info;
    if (d2_net_lookup(name,&info)) return -1;
    return fill(addr,info.ip,port);
}

int UDP_StringToAddr(char *text,struct qsockaddr *addr) {
    return UDP_GetAddrFromName(text,addr);
}

int UDP_AddrCompare(struct qsockaddr *a,struct qsockaddr *b) {
    if (a->sa_family!=b->sa_family || memcmp(a->sa_data+2,b->sa_data+2,4)) return -1;
    return UDP_GetSocketPort(a)==UDP_GetSocketPort(b)?0:1;
}
