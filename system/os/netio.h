#ifndef PEKOS_NETIO_H
#define PEKOS_NETIO_H

#include <d2_net.h>

const char *net_error(int code);
int net_ready(int fd,unsigned events,unsigned ms);
int net_exact(int fd,void *data,unsigned len,int sending);
int net_session(const char *host,unsigned port,const char *signature);
int net_handshake(int fd,const char *signature);
int net_term(const char *host,int server);
int net_screen(const char *cmd,const char *title,unsigned port,const char *signature,
               int (*run)(int,const char *,int));

#endif
