/* Полноэкранный текстовый сеанс для двух пользователей */
#include "../../system/os/system.h"
#include "../../system/os/netio.h"

static int host_game(unsigned port) {
    int listen=d2_net_listen(port);
    if (listen<0) return listen;
    int fd;
    for (;;) {
        int ch=d2_getkey();
        if (ch==27 || ch==3) { fd=-4; break; }
        fd=d2_net_wait(listen,D2_NET_IN,80);
        if (fd) {
            if (fd>0) fd=d2_net_accept(listen);
            break;
        }
    }
    d2_net_close(listen);
    return fd;
}

int net_screen(const char *cmd,const char *title,unsigned port,const char *signature,
               int (*run)(int,const char *,int)) {
    char host[LINE],line[96];
    if (d2_arguments(host,LINE)<0) return 1;
    if (!strcmp(host,"/?") || !strcmp(host,"--help")) {
        printf("%s   Создать сеанс     %s имя   Присоединиться\n",cmd,cmd);
        return 0;
    }
    d2_net_info local;
    int rc=d2_net_config(&local);
    if (rc<0) { puts(net_error(rc)); return 1; }
    console_init();
    clear(BLACK);
    banner(BLACK,title);
    int hosting=!*host;
    if (hosting) {
        at(3,5,"Ожидание второго игрока",WHITE);
        at(3,7,"На другом компьютере введите",GRAY);
        snprintf(line,sizeof(line),"%s %s",cmd,local.name);
        at(3,9,line,MINT);
        if (!(local.flags&D2_NET_LINK)) at(3,12,"Проверьте Wi-Fi или Ethernet",YELLOW);
        at(3,23,"Esc   Отмена",GRAY);
        present(-1,-1);
    }
    int fd=net_handshake(hosting?host_game(port):d2_net_connect(host,port),signature);
    if (fd<0) rc=fd;
    else {
        d2_address peer;
        d2_net_info info;
        rc=d2_net_address(fd,&peer);
        if (!rc) {
            rc=d2_net_lookup(peer.host,&info);
            if (!rc) rc=run(fd,info.name,hosting);
        }
        d2_net_close(fd);
    }
    if (rc==-104 || rc==-32) { puts("Собеседник отключился"); return 0; }
    if (rc<0 && rc!=-4) { puts(net_error(rc)); return 1; }
    return 0;
}
