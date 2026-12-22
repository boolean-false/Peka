/* Диагностика по локальной сети. По сети передаётся только номер запроса */
#include "system.h"
#include "version.h"
#include "netio.h"

enum { TERM_PORT=7413, REPORT=2048, VER=1, NET, MEM, DF, PS };
static const char *names[]={"EXIT","VER","NET","MEM","DF","PS"};

static int report(unsigned char op,char *out) {
    if (op==VER) return snprintf(out,REPORT,"%s\n",D2_OS_NAME);
    if (op==NET) {
        d2_net_info n;
        int rc=d2_net_config(&n);
        if (rc) return rc;
        return snprintf(out,REPORT,"%s    %s    Приём %u Б    Передача %u Б\n",n.name,n.ip,n.rx,n.tx);
    }
    if (op==MEM) return snprintf(out,REPORT,"Свободно %u КиБ ОЗУ\n",d2_request(D2_MEMORY,0,0,0,NULL,0,0)/1024u);
    int len=0;
    if (op==DF) {
        for (int i=0;i<VOLUMES;i++) {
            d2_drive disk;
            if (d2_disk_info(i,&disk) || !disk.mounted) continue;
            len+=snprintf(out+len,REPORT-len,"%c:    %u КиБ    Свободно %u КиБ\n",
                          d2_drive_letter(i),disk.sectors/2,disk.free_bytes/1024);
        }
    } else if (op==PS) {
        for (int i=1;i<=D2_TASKS && len<REPORT-128;i++) {
            d2_job j;
            if (d2_job_info(i,&j)) continue;
            len+=snprintf(out+len,REPORT-len,"%3u   %-20.20s   %u КиБ   %s\n",j.pid,j.name,j.ram/1024,
                          j.background?"Фон":j.waiting?"Ожидание":"Активно");
        }
    } else return -71;
    return len;
}

static int serve(int fd) {
    char text[REPORT];
    for (;;) {
        int rc=d2_net_wait(fd,D2_NET_IN,60000);
        if (rc<0) return rc;
        if (!rc) continue;
        unsigned char op;
        rc=net_exact(fd,&op,1,0);
        if (rc || !op) return rc;
        int n=report(op,text);
        if (n<0 || n>=REPORT) return -71;
        rc=net_exact(fd,&n,4,1);
        if (!rc) rc=net_exact(fd,text,n,1);
        if (rc) return rc;
    }
}

static int client(int fd,const char *name) {
    char text[REPORT],line[LINE];
    const char *tip="VER   NET   MEM   DF   PS      EXIT   Выйти";
    puts(tip);
    for (;;) {
        snprintf(line,LINE,"%s> ",name);
        int n=d2_request(D2_TTY,D2_PROMPT,0,0,line,strlen(line)+1,LINE);
        unsigned char op=0;
        if (n>=0) {
            while (op<=PS && strcasecmp(line,names[op])) op++;
            if (op>PS) { puts(tip); continue; }
        }
        int rc=net_exact(fd,&op,1,1);
        if (rc || !op) return rc;
        rc=net_exact(fd,&n,4,0);
        if (rc) return rc;
        if (n<0 || n>=REPORT) return -71;
        rc=net_exact(fd,text,n,0);
        if (rc) return rc;
        text[n]=0;
        fputs(text,stdout);
    }
}

int net_term(const char *host,int server) {
    d2_net_info remote,local;
    int rc=d2_net_lookup(host,&remote);
    if (rc) return rc;
    rc=d2_net_config(&local);
    if (rc) return rc;
    if (!strcmp(remote.ip,local.ip)) return -22;
    int fd;
    if (server) {
        int listener=d2_net_listen(TERM_PORT);
        if (listener<0) return listener;
        printf("Только диагностика. На %s введите NET TERM %s    Ctrl+C  Отмена\n",remote.name,local.name);
        for (;;) {
            fd=d2_net_wait(listener,D2_NET_IN,60000);
            if (!fd) continue;
            if (fd<0) break;
            fd=d2_net_accept(listener);
            if (fd<0) break;
            d2_address peer;
            if (!d2_net_address(fd,&peer) && !strcmp(peer.host,remote.ip)) break;
            d2_net_close(fd);
        }
        d2_net_close(listener);
    } else fd=d2_net_connect(remote.ip,TERM_PORT);
    fd=net_handshake(fd,"D2T1");
    if (fd<0) return fd;
    if (server) printf("Подключён %s    Ctrl+C  Отключить\n",remote.name);
    rc=server?serve(fd):client(fd,remote.name);
    d2_net_close(fd);
    if (!rc) puts("Сеанс завершён");
    return rc;
}
