/* net - адреса, файлы и HTTP. Другой компьютер передаёт только содержимое файла */
#include "system.h"
#include "commands.h"
#include "netio.h"
#include "version.h"
#include <errno.h>
#include <sys/stat.h>

enum { FILE_PORT=7410, BLOCK=16384 };
static char block[BLOCK];

static void help(void) {
    puts("net [status]           Адрес, линия и трафик этого ПК\n"
         "net wifi               Показать сети Wi-Fi\n"
         "net join сеть [пароль] Подключиться и сохранить сеть\n"
         "net leave              Отключить Wi-Fi\n"
         "net saved              Сохранённые сети\n"
         "net forget сеть        Удалить сохранённую сеть\n"
         "net peers              Доступные компьютеры\n"
         "net ping имя           Проверить связь внутри мира\n"
         "net recv файл          Принять новый файл на этот ПК\n"
         "net send имя файл      Отправить его на ПК с net recv\n"
         "net serve файл         Отдать один файл по запросу\n"
         "net fetch имя файл     Забрать файл у net serve\n"
         "net get URL [файл]     Вывести в терминал или сохранить на диск\n"
         "net term /s имя        Разрешить этому ПК диагностику по LAN\n"
         "net term имя           Открыть консоль диагностики соседа\n"
         "chat [имя]             Чат вдвоём\n"
         "five [имя]             Пять в ряд\n"
         "Имя можно заменить адресом. Ctrl+C прерывает ожидание.");
}

static int status_line(void) {
    d2_net_info n;
    int rc=d2_net_config(&n);
    if (rc) return rc;
    const char *info=n.flags&D2_NET_CONFLICT?"Подключите только одну линию к ПК":
        n.flags&D2_NET_OVERLOAD?"Для трёх и более ПК нужен роутер":
        n.flags&D2_NET_ROUTES?"В линии несколько роутеров":
        n.flags&D2_NET_GATEWAY?"Доступ в интернет по разрешению игрока":
        n.flags&D2_NET_LINK?"Локальная сеть":"Нет подключения. Выберите сеть через net wifi";
    printf("M1 LAN    %s    %s    %s\n%s\n",n.name,n.ip,
           n.flags&D2_NET_WIFI?"Wi-Fi":n.flags&D2_NET_LINK?"Ethernet":"",info);
    printf("Принято %u Б    Отправлено %u Б    Потери %u\n",n.rx,n.tx,n.dropped);
    puts("net peers   Соседи     net /?   Все операции");
    return 0;
}

static int wifi(int saved) {
    d2_wifi_info ap;
    for (unsigned i=0;;i++) {
        int rc=saved?d2_wifi_saved(i,&ap):d2_wifi_scan(i,&ap);
        if (rc==-2) {
            if (saved) { if (!i) puts("Нет сохранённых сетей"); return 0; }
            if (!i) puts("Сетей Wi-Fi нет. Поставьте роутер.");
            else puts("net join сеть [пароль]    net leave");
            return 0;
        }
        if (rc<0) return rc;
        if (saved) { puts(ap.ssid); continue; }
        printf("  %s    %s    %s\n",ap.ssid,ap.flags&D2_WIFI_LOCKED?"Пароль":"Открытая",
               ap.flags&D2_WIFI_ACTIVE?"Подключено":ap.flags&D2_WIFI_SAVED?"Сохранено":"");
    }
}

static int peers(void) {
    d2_net_info n;
    for (unsigned i=0;;i++) {
        int rc=d2_net_peer(i,&n);
        if (rc==-2) {
            if (!i) puts("Других включённых компьютеров нет. Проверьте net status.");
            return 0;
        }
        if (rc<0) return rc;
        printf("  %-16s  %s\n",n.name,n.ip);
    }
}

static int ping(const char *host) {
    d2_net_info peer;
    int rc=d2_net_lookup(host,&peer);
    if (rc) return rc;
    unsigned offset=strlen(peer.ip)+1;
    strcpy(block,peer.ip);
    for (int i=0;i<32;i++) block[offset+i]=i;
    unsigned start=d2_millis();
    rc=d2_net_call(D2N_ECHO,0,0,block,offset+32,32);
    if (rc<0) return rc;
    if (rc!=32) return -71;
    for (int i=0;i<32;i++) if (block[i]!=i) return -71;
    printf("Ответ от %s   %s   32 Б   %u мс\n",peer.name,peer.ip,(d2_millis()-start)&0x7fffffffu);
    return 0;
}

static int transmit(int fd,FILE *src,unsigned bytes) {
    int rc=net_exact(fd,&bytes,4,1);
    while (!rc && bytes) {
        unsigned n=bytes>BLOCK?BLOCK:bytes;
        if (fread(block,1,n,src)!=n) return -5;
        rc=net_exact(fd,block,n,1);
        bytes-=n;
    }
    if (rc) return rc;
    int ack;
    rc=net_exact(fd,&ack,4,0);
    return rc?rc:ack? -5:0;
}

/* Публикуем результат переименованием только после успешной записи на тот же том */
static int receive(int fd,const char *name,int http,unsigned *saved) {
    unsigned size=0,total=0;
    int rc=http?0:net_exact(fd,&size,4,0);
    if (rc) return rc;
    if (size>128u*1024*1024) return -90;
    char temp[LINE];
    unsigned base=0;
    for (unsigned i=0;name[i];i++) if (name[i]=='/' || name[i]=='\\' || name[i]==':') base=i+1;
    if (!name[base] || base+17>=LINE) return FS_INVALID;
    memcpy(temp,name,base);
    snprintf(temp+base,LINE-base,"~net%08x.tmp",fd);
    if (!strcasecmp(temp,name)) return FS_INVALID;
    FILE *f=fopen(temp,"wbx");
    if (!f) return -errno;
    while (http || total<size) {
        unsigned n=size-total;
        int got=http?d2_net_read(fd,block,BLOCK):net_exact(fd,block,n>BLOCK?BLOCK:n,0);
        if (got<0) { rc=got; break; }
        if (http && !got) break;
        unsigned count=http?(unsigned)got:n>BLOCK?BLOCK:n;
        if (fwrite(block,1,count,f)!=count) { rc=errno?-errno:FS_IO; break; }
        total+=count;
    }
    if (fclose(f) && !rc) rc=errno?-errno:FS_IO;
    if (!rc && rename(temp,name)) rc=-errno;
    if (rc) remove(temp);
    *saved=total;
    return rc;
}

static int download(const char *url,const char *file,unsigned *saved) {
    const char *headers=file?NULL:"User-Agent: PekOS/" PEK_VERSION " (curl)\nAccept: text/plain";
    int fd=d2_http_open("GET",url,headers,NULL,0,20000);
    if (fd<0) return fd;
    int ready=d2_net_wait(fd,D2_NET_READY|D2_NET_ASK,0);
    if (ready==D2_NET_ASK) puts("Подтвердите адрес на мониторе или на роутере.");
    int rc=ready<0?ready:-110;
    for (int i=0;rc==-110 && i<3;i++) rc=net_ready(fd,D2_NET_READY,60000);
    if (!rc) {
        int code=d2_http_status(fd);
        if (code<200 || code>=300) {
            printf("HTTP %d   Загрузка отменена\n",code);
            if (code>=300 && code<400) puts("Переход по другому адресу требует отдельного запроса.");
            rc=-71;
        } else if (file) rc=receive(fd,file,1,saved);
        else for (;;) {
            int n=d2_net_read(fd,block,BLOCK);
            if (n<=0) { rc=n; break; }
            if (fwrite(block,1,n,stdout)!=(unsigned)n) { rc=FS_IO; break; }
        }
    }
    d2_net_close(fd);
    return rc;
}

static int transfer_file(const char *cmd,const char *host,const char *name,int sending) {
    unsigned bytes=0;
    struct stat st;
    FILE *src=NULL;
    int exists=!stat(name,&st);
    if (!sending && exists) return FS_EXISTS;
    if (!sending && errno!=ENOENT) return -errno;
    if (!strcasecmp(cmd,"get")) return download(host,name,&bytes);
    if (sending) {
        if (!exists) return -errno;
        if (st.st_mode&0040000) return FS_IS_DIR;
        src=fopen(name,"rb");
        if (!src) return -errno;
        bytes=st.st_size;
    }
    if (!*host) {
        d2_net_info info;
        int rc=d2_net_config(&info);
        if (rc) { if (src) fclose(src); return rc; }
        char line[128];
        snprintf(line,sizeof(line),"На другом ПК   NET %s %s файл      Ctrl+C  Отмена",sending?"FETCH":"SEND",info.name);
        puts(line);
    }
    int pull=!strcasecmp(cmd,"fetch") || !strcasecmp(cmd,"serve");
    int fd=net_session(host,FILE_PORT,pull?"D2F1":"D2S1");
    int rc=fd<0?fd:0;
    if (fd>=0) {
        if (sending) rc=transmit(fd,src,bytes);
        else {
            rc=receive(fd,name,0,&bytes);
            net_exact(fd,&rc,4,1);
        }
        d2_net_close(fd);
    }
    if (src) fclose(src);
    if (!rc) printf("%s   %u Б\n",sending?"Отправлено":"Получено",bytes);
    return rc;
}

int main(void) {
    char args[LINE],*p=args;
    if (d2_arguments(args,sizeof(args))<0) return 1;
    char *cmd=shell_token(&p);
    char *host=shell_token(&p);
    char *file=shell_token(&p);
    int rc=0;
    if (!*p && !*host && (!*cmd || !strcasecmp(cmd,"status"))) rc=status_line();
    else if (!*p && !*host && !strcasecmp(cmd,"wifi")) rc=wifi(0);
    else if (!*p && !*host && !strcasecmp(cmd,"saved")) rc=wifi(1);
    else if (!*p && *host && !*file && !strcasecmp(cmd,"forget")) {
        rc=d2_wifi_forget(host);
        if (!rc) puts("Сеть удалена");
    }
    else if (!*p && *host && !strcasecmp(cmd,"join")) {
        rc=d2_wifi_join(host,file);
        if (rc==-13 || rc==-2) {
            puts(rc==-13?"Неверный пароль Wi-Fi":"Сеть не найдена. Проверьте NET WIFI");
            return 1;
        }
        if (!rc) { puts("Сеть сохранена в PekOS"); rc=status_line(); }
    } else if (!*p && !*host && !strcasecmp(cmd,"leave")) {
        rc=d2_wifi_leave();
        if (!rc) puts("Wi-Fi отключён");
    }
    else if (!*p && !*host && !strcasecmp(cmd,"peers")) rc=peers();
    else if (!*p && *host && !*file && !strcasecmp(cmd,"ping")) rc=ping(host);
    else if (!*p && *host && !*file && !strcasecmp(cmd,"get")) rc=download(host,NULL,NULL);
    else if (!*p && *host && !strcasecmp(cmd,"term")) {
        int server=!strcasecmp(host,"/s");
        if (server!=!!*file) { help(); return 1; }
        rc=net_term(server?file:host,server);
    }
    else if (!*p && *host && !*file && (!strcasecmp(cmd,"recv") || !strcasecmp(cmd,"serve")))
        rc=transfer_file(cmd,"",host,!strcasecmp(cmd,"serve"));
    else if (!*p && *host && *file && (!strcasecmp(cmd,"send") || !strcasecmp(cmd,"fetch") || !strcasecmp(cmd,"get"))) {
        rc=transfer_file(cmd,host,file,!strcasecmp(cmd,"send"));
        if (!rc && !strcasecmp(cmd,"get")) printf("Загружено   %s\n",file);
    } else {
        help();
        return strcmp(cmd,"/?") && strcasecmp(cmd,"--help") && strcasecmp(cmd,"help");
    }
    if (rc<0) { puts(net_error(rc)); return 1; }
    return 0;
}
