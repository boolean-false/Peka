#include "system.h"
#include <d2_net.h>

enum { NETWORKS=8 };
typedef struct { char ssid[32],ticket[64]; } Network;
typedef struct {
    unsigned count,automatic;
    Network saved[NETWORKS];
} Profiles;

static const char path[]="/sys/wifi.dat";
static Profiles profiles;
static unsigned next_check;

static int radio(int op,unsigned arg,void *data,unsigned len,unsigned cap) {
    d2_call r={1,0,0,arg,op,D2_ADDR(data),len,cap};
    int rc=d2_nic(&r,0);
    if (!rc && r.output!=cap) return FS_IO;
    return rc;
}

static int index_of(const char *ssid) {
    for (unsigned i=0;i<profiles.count;i++)
        if (!strcmp(profiles.saved[i].ssid,ssid)) return i;
    return -1;
}

static int probe(Network *n) {
    return radio(D2N_WIFI_PROBE,0,n->ticket,strlen(n->ticket),0);
}

static int select_network(Network *n,unsigned revision) {
    return radio(D2N_WIFI_ASSOCIATE,revision,n->ticket,strlen(n->ticket),0);
}

/* После сна у гостя остаётся память, у нового адаптера нет подключения */
unsigned wifi_poll(void) {
    if (!profiles.automatic) return 60000;
    unsigned now=d2_millis(),left=(next_check-now)&0x7fffffffu;
    if (left && left<=1000) return left;
    next_check=(now+1000)&0x7fffffffu;
    for (unsigned i=0;i<profiles.count;i++)
        if (select_network(profiles.saved+i,0)!=FS_MISSING) break;
    return 1000;
}

void wifi_init(void) {
    if (boot_drive!=C) return;
    Volume *v=&volumes[C];
    int id=fs_find(v,0,path);
    Profiles data;
    if (id<=0 || fs_read_private(v,id,&data,sizeof(data))!=sizeof(data) ||
        data.count>NETWORKS || data.automatic>1) return;
    for (unsigned i=0;i<data.count;i++) {
        Network *n=data.saved+i;
        if (!*n->ssid || !*n->ticket || n->ssid[31] || n->ticket[63]) return;
    }
    profiles=data;
    wifi_poll();
}

static int save(const Profiles *data) {
    if (boot_drive!=C) return -30;
    if (!memcmp(&profiles,data,sizeof(profiles))) return 0;
    int rc=save_settings(&volumes[C],path,data,sizeof(*data),FS_SYSTEM|FS_PRIVATE);
    if (!rc) profiles=*data;
    return rc==FS_RO?-30:rc;
}

static int join(char *buf,unsigned bytes,unsigned revision) {
    if (!bytes || bytes>64 || !*buf || !memchr(buf,0,bytes)) return FS_INVALID;
    unsigned len=strlen(buf);
    if (len>31 || bytes-len-1>32) return FS_INVALID;
    int index=index_of(buf);
    if (index<0 && profiles.count==NETWORKS) return FS_WIFI_LIMIT;
    Network net;
    if (index>=0 && bytes==len+1 && probe(profiles.saved+index)>=0) {
        if (revision && radio(D2N_WIFI_REVISION,0,NULL,0,0)!=(int)revision) return FS_CHANGED;
        net=profiles.saved[index];
    } else {
        memset(&net,0,sizeof(net));
        strcpy(net.ssid,buf);
        memcpy(net.ticket,buf,bytes);
        int rc=radio(D2N_WIFI_AUTH,revision,net.ticket,bytes,sizeof(net.ticket));
        if (rc) return rc;
    }
    Profiles next=profiles;
    if (index<0) index=next.count++;
    memmove(next.saved+1,next.saved,index*sizeof(net));
    next.saved[0]=net;
    next.automatic=1;
    int rc=save(&next);
    if (rc) return rc;
    return select_network(&net,revision);
}

static int forget(const char *ssid) {
    int index=index_of(ssid);
    if (index<0) return FS_MISSING;
    int current=probe(profiles.saved+index)==1;
    Profiles next=profiles;
    next.count--;
    memmove(next.saved+index,next.saved+index+1,(next.count-index)*sizeof(Network));
    memset(next.saved+next.count,0,sizeof(Network));
    if (!next.count) next.automatic=0;
    int rc=save(&next);
    if (rc || !current) return rc;
    radio(D2N_WIFI_LEAVE,0,NULL,0,0);
    next_check=0;
    wifi_poll();
    return 0;
}

int wifi_command(d2_mailbox *mail,unsigned *reply) {
    d2_call *r=&mail->msg;
    char *buf=(char *)mail->data;
    unsigned op=r->flags,arg=r->pos;
    if (op==D2N_WIFI_REVISION) return radio(op,0,NULL,0,0);
    if (op==D2N_WIFI_JOIN) return join(buf,r->input,arg);
    if (op==D2N_WIFI_LEAVE) {
        if (arg && radio(D2N_WIFI_REVISION,0,NULL,0,0)!=(int)arg) return FS_CHANGED;
        Profiles next=profiles;
        next.automatic=0;
        int rc=save(&next);
        return rc?rc:radio(op,arg,NULL,0,0);
    }
    if (op==D2N_WIFI_FORGET) {
        if (!r->input || r->input>32 || buf[r->input-1]) return FS_INVALID;
        if (arg && radio(D2N_WIFI_REVISION,0,NULL,0,0)!=(int)arg) return FS_CHANGED;
        return forget(buf);
    }
    if (r->output<sizeof(d2_wifi_info)) return FS_INVALID;
    d2_wifi_info *info=(d2_wifi_info *)buf;
    if (op==D2N_WIFI_SCAN) {
        int rc=radio(op,arg,info,0,sizeof(*info));
        if (rc) return rc;
        int index=index_of(info->ssid);
        if (index>=0 && probe(profiles.saved+index)>=0) info->flags|=D2_WIFI_SAVED;
    } else if (op==D2N_WIFI_SAVED) {
        if (arg>=profiles.count) return FS_MISSING;
        memset(info,0,sizeof(*info));
        strcpy(info->ssid,profiles.saved[arg].ssid);
        info->flags=D2_WIFI_SAVED;
    } else return FS_INVALID;
    *reply=sizeof(*info);
    return 0;
}
