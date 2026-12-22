/* Планировщик и файловые вызовы PekOS. Таблица дескрипторов принадлежит процессу */
#include "system.h"
#include <d2_net.h>
#include <d2_app.h>
#include <d2_usb.h>
#include "bundle.h"
#include "version.h"
#include <d2_batch.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

enum { OPEN_MAX=32, BUFFER_MAX=256*1024 };
typedef struct {
    Volume *v;
    Volume *image;
    unsigned generation,flags,len,capacity,revision;
    int id,buffered;
    unsigned char *data;
} Handle;

typedef struct {
    unsigned used;
    unsigned char *extra;
    unsigned char data[D2_PACKET];
} Packet;

typedef struct {
    int id,background,parent,waiting,admin,shell,installer;
    unsigned instance,polls;
    d2_launch_memory shortage;
    int fault;
    int doc_id,doc_drive,doc_dir;
    unsigned doc_generation;
    FsEntry doc_entry;
    char doc_path[LINE];
    unsigned until;
    unsigned net_fd,net_events,net_until;
    WorkingDir wd;
    char name[FS_NAMES],path[LINE],args[LINE],input[LINE+1];
    unsigned input_len;
    Handle files[OPEN_MAX];
    // Обычному процессу не нужны буферы связи и захвата вывода
    Packet *up,*down;
    unsigned char *clipboard;
    unsigned clip_len;
    unsigned capture;
    int stream,delivery,pending,interruptible,tty_dirty;
    unsigned requested;
    char env[D2_ENV_MAX][LINE];
} Process;

static Process procs[D2_TASKS];
static unsigned sequence;
// Внутри чтения с терминала может выполниться фоновая задача
static d2_mailbox mailboxes[2];
static int focus;
static unsigned idle_ms;
static int launch(Process *parent,const char *name,const char *args,int background);
static void finish(Process *p,int state,int code);

unsigned free_memory(void) {
    d2_task t={.op=D2_AVAILABLE};
    return d2_control(&t);
}

static int stale(Handle *file) {
    if (!file->v) return -9;
    if (refresh(file->v-volumes) || file->generation!=file->v->disk.generation) return FS_CHANGED;
    if (file->v->disk.kind==D2_DEV_SHARED && file->revision!=fs_entry(file->v,file->id)->revision)
        return FS_CHANGED;
    return 0;
}

static int writable(int flags) { return (flags&O_ACCMODE)!=O_RDONLY; }

static int commit(Handle *f) {
    if (!f->buffered) return 0;
    int err=stale(f);
    if (err) return err;
    FsEntry *e=fs_entry(f->v,f->id);
    err=fs_replace(f->v,e->parent,e->name,f->data,f->len);
    if (err<0) return err;
    free(f->data);
    f->data=NULL;
    f->capacity=f->buffered=0;
    f->revision=e->revision;
    return 0;
}

static int release(Handle *f,int normal) {
    int err=normal?commit(f):0;
    if (f->image) free(f->image->packed);
    free(f->image);
    free(f->data);
    memset(f,0,sizeof(*f));
    return err;
}

/* Номер 0 проверяет занятость всего тома перед форматированием */
int in_use(Volume *v,int id,int writing) {
    int drive=v-volumes;
    for (int i=0;i<D2_TASKS;i++) {
        Process *p=&procs[i];
        if (!p->id) continue;
        if (writing && p->wd.generation[drive]==v->disk.generation &&
            (id?p->wd.dirs[drive]==id:p->wd.drive==drive)) return 1;
        for (int j=3;j<OPEN_MAX;j++) {
            Handle *f=&p->files[j];
            if (v==f->v && v->disk.generation==f->generation && (!id || f->id==id) &&
                (writing || writable(f->flags))) return 1;
        }
    }
    return 0;
}

static int acquire(Handle *f, Location *loc, int flags) {
    if (f->v || (flags&O_ACCMODE)==3 || (!writable(flags) && (flags&O_TRUNC))) return FS_INVALID;
    Volume *v=loc->v;
    int id=fs_find(v,loc->dir,loc->path);
    if (id==FS_MISSING && (flags&O_CREAT)) id=fs_create(v,loc->dir,loc->path,FS_FILE);
    else if (id>=0 && (flags&O_EXCL) && (flags&O_CREAT)) return FS_EXISTS;
    if (id<0) return id;
    FsEntry *e=fs_entry(v,id);
    if (!e || e->type==FS_DIR) return FS_IS_DIR;
    if (e->flags&FS_PRIVATE) return FS_RO;
    if (writable(flags) && (!(v->disk.caps&D2_DISK_WRITABLE) || (e->flags&FS_SYSTEM))) return FS_RO;
    if (in_use(v,id,writable(flags))) return FS_BUSY;
    f->v=v;
    f->id=id;
    f->generation=v->disk.generation;
    f->revision=e->revision;
    f->flags=flags;
    f->buffered=(flags&O_TRUNC)!=0;
    f->len=f->buffered?0:e->size;
    return f->len;
}

/* Малые файлы, открытые на замену, публикуются целиком при закрытии */
static int write_at(Handle *f,unsigned pos,const void *data,unsigned n) {
    if (!writable(f->flags)) return -9;
    if (f->flags&O_APPEND) pos=f->len;
    if (!n) return 0;
    if (pos>f->v->disk.value*512-n) return FS_FULL;
    unsigned end=pos+n;
    if (f->buffered && end>BUFFER_MAX) {
        int err=commit(f);
        if (err) return err;
    }
    if (f->buffered) {
        if (end>f->capacity) {
            unsigned cap=f->capacity?f->capacity*2:512;
            if (cap<end) cap=end;
            if (cap>BUFFER_MAX) cap=BUFFER_MAX;
            void *next=realloc(f->data,cap);
            if (!next) return FS_KERNEL_MEMORY;
            f->data=next;
            f->capacity=cap;
        }
        if (pos>f->len) memset(f->data+f->len,0,pos-f->len);
        memcpy(f->data+pos,data,n);
    } else {
        int err=fs_write(f->v,f->id,pos,data,n);
        if (err<0) return err;
        f->revision=fs_entry(f->v,f->id)->revision;
    }
    if (end>f->len) f->len=end;
    return n;
}

static int read_at(Handle *f,unsigned pos,void *data,unsigned n) {
    if ((f->flags&O_ACCMODE)==O_WRONLY) return -9;
    if (pos>=f->len) return 0;
    if (n>f->len-pos) n=f->len-pos;
    if (!f->buffered) return fs_read(f->v,f->id,pos,data,n);
    memcpy(data,f->data+pos,n);
    return n;
}

static int info(d2_mailbox *mail,Volume *v,int id,unsigned bytes,unsigned *reply) {
    if (mail->msg.output<sizeof(struct stat)) return FS_INVALID;
    FsEntry *e=fs_entry(v,id);
    struct stat s;
    s.st_size=bytes;
    s.st_mode=(v->disk.caps&D2_DISK_WRITABLE) && (!e || !(e->flags&FS_SYSTEM))?0666:0444;
    s.st_mode|=(!e || e->type==FS_DIR)?0040000:0100000;
    memcpy(mail->data,&s,sizeof(s));
    *reply=sizeof(s);
    return 0;
}

static int send_data(d2_mailbox *m,unsigned *reply,const void *data,unsigned n) {
    if (n>m->msg.output) return FS_LONG;
    memcpy(m->data,data,n);
    *reply=n;
    return 0;
}

static int next_entry(d2_mailbox *mail,unsigned *reply,Volume *v,int parent,unsigned cursor) {
    if (cursor>=FS_SLOTS) return FS_INVALID;
    if (parent && fs_entry(v,parent)->type!=FS_DIR) return FS_NOT_DIR;
    for (int i=cursor+1;i<fs_slots(v);i++) {
        FsEntry *item=fs_entry(v,i);
        if (!item->type || item->parent!=(unsigned)parent) continue;
        d2_dirent entry={item->type,item->size,item->flags,{0}};
        strcpy(entry.name,item->name);
        int err=send_data(mail,reply,&entry,sizeof(entry));
        return err?err:i;
    }
    return 0;
}

static int read_image(Process *p,d2_mailbox *mail,unsigned *reply) {
    const d2_call *r=&mail->msg;
    if (!p->admin || boot_drive!=C ||
        (p->background && (!p->parent || !procs[p->parent-1].shell))) return FS_RO;
    if (r->flags==D2_IMAGE_SOURCES) return save_sources(r,mail->data);
    if (r->fd<3 || r->fd>=OPEN_MAX) return -9;
    Handle *f=&p->files[r->fd];
    if (!f->v || writable(f->flags) || (f->flags&O_ACCMODE)!=O_RDONLY) return FS_RO;
    int err=stale(f);
    if (err) return err;
    if (r->flags==D2_IMAGE_MOUNT) {
        if (r->input || !r->pos || r->pos>FS_LIMIT) return FS_INVALID;
        for (int i=3;i<OPEN_MAX;i++) if (p->files[i].image) return FS_BUSY;
        Volume *src=malloc(sizeof(*src));
        if (!src) return FS_KERNEL_MEMORY;
        err=fs_image(src,f->v,f->id,r->pos);
        if (!err) {
            unsigned revision=src->table.header.revision;
            err=send_data(mail,reply,&revision,sizeof(revision));
        }
        if (err) { free(src->packed); free(src); }
        else f->image=src;
        return err;
    }
    if (!f->image) return FS_INVALID;
    if (r->flags==D2_IMAGE_APP) {
        const AppInstall *app=(const AppInstall *)mail->data;
        if (r->input!=sizeof(*app) || app->name[FS_NAMES-1]) return FS_INVALID;
        char dir[LINE];
        int n=snprintf(dir,sizeof(dir),"C:/apps/%s/",app->name);
        for (int i=0;i<D2_TASKS;i++)
            if (procs[i].id && !strncasecmp(procs[i].path,dir,n)) return FS_BUSY;
        return import_app_image(f->image,r,app);
    }
    if (r->flags==D2_IMAGE_APPLY) {
        if (f->v!=volumes+C) return FS_RO;
        d2_call call=*r;
        call.fd=f->image->disk.generation;
        call.flags=D2_UPGRADE;
        return transfer(&call,mail->data,f->image);
    }
    const char *path=(const char *)mail->data;
    if (!r->input || r->input>LINE || path[r->input-1] || path[0]!='/') return FS_INVALID;
    int id=fs_find(f->image,0,path);
    if (id<0) return id;
    if (r->flags==D2_IMAGE_NEXT) return next_entry(mail,reply,f->image,id,r->pos);
    if (r->flags!=D2_IMAGE_READ || !id) return FS_INVALID;
    int n=fs_read(f->image,id,r->pos,mail->data,r->output);
    if (n>0) *reply=n;
    return n;
}

static int tty(d2_mailbox *m,unsigned *reply,int shell) {
    char *text=(char *)m->data;
    d2_call *r=&m->msg;
    switch (r->fd) {
    case D2_EDIT_LINE: {
        if (r->output<LINE || r->input<2 || r->input>2*LINE || text[r->input-1]) return FS_INVALID;
        unsigned n=strlen(text)+1;
        if (n>LINE || n>=r->input || strlen(text+n)>=LINE || r->pos>strlen(text+n)) return FS_INVALID;
        char prefix[LINE];
        strcpy(prefix,text);
        if (cells_in(prefix)>60) return FS_LONG;
        memmove(text,text+n,strlen(text+n)+1);
        int result=edit_line(prefix,text,r->pos,shell);
        *reply=strlen(text)+1;
        return result;
    }
    case D2_PROMPT: {
        if (r->output<LINE || !r->input || r->input>LINE || text[r->input-1]) return FS_INVALID;
        char prefix[LINE];
        strcpy(prefix,text);
        if (cells_in(prefix)>60) return FS_LONG;
        int n=prompt(prefix,text,1);
        *reply=n+1;
        return n;
    }
    case D2_CLEAR: clear(PAPER); return 0;
    case D2_TITLE:
        if (!r->input || text[r->input-1] || cells_in(text)>50) return FS_INVALID;
        clear(PAPER);
        if (*text) { banner(BLACK,text); output("\n\n\n",PAPER); }
        return 0;
    case D2_OUTPUT:
        if (!r->input || text[r->input-1]) return FS_INVALID;
        output(text,r->flags&255);
        return 0;
    case D2_MORE:
        present(-1,-1);
        return key();
    }
    return FS_INVALID;
}

static int channel(Process *p,d2_mailbox *mail,unsigned *reply) {
    d2_call *r=&mail->msg;
    int post=r->op==D2_POST;
    Process *child=p;
    if (r->fd) {
        if (r->fd>D2_TASKS) return FS_MISSING;
        child=&procs[r->fd-1];
        if (!post && !child->id && child->parent==p->id && child->fault) {
            int fault=child->fault;
            child->fault=0;
            return fault;
        }
        if (!child->id || !child->background || child->parent!=p->id) return FS_MISSING;
    } else {
        if (!p->background || !p->parent) return FS_MISSING;
        p->polls++;
    }
    Packet *q=(post==(p==child))?child->up:child->down;
    if (!q) return FS_MISSING;
    if (post) {
        if (!r->input || r->input>D2_CALL_MAX) return FS_INVALID;
        if (q->used) return FS_BUSY;
        if (r->input>D2_PACKET) {
            q->extra=malloc(r->input);
            if (!q->extra) return FS_KERNEL_MEMORY;
        }
        q->used=r->input;
        memcpy(q->extra?q->extra:q->data,mail->data,q->used);
        return 0;
    }
    if (q->used>r->output) return FS_LONG;
    if (!q->used) return 0;
    *reply=q->used;
    memcpy(mail->data,q->extra?q->extra:q->data,q->used);
    free(q->extra);
    q->extra=NULL;
    q->used=0;
    return *reply;
}

/* На время одного обмена выводом фокус принадлежит терминалу. Обе стороны
   ждут ответа на свой вызов, опрашивать очередь в цикле не требуется */
static void grant_io(int id,unsigned rights) {
    d2_task grant={.op=D2_GRANT,.id=id,.rights=rights};
    d2_control(&grant);
}

static int audio_owner;

static void release_audio(void) {
    if (!audio_owner) return;
    grant_io(audio_owner,0);
    d2_task reset={.op=D2_RESET_IO,.rights=D2_IO_SOUND};
    d2_control(&reset);
    audio_owner=0;
    if (focus) grant_io(focus,D2_IO_ALL);
}

static int audio_request(Process *p,const d2_call *r) {
    if (r->flags==D2_AUDIO_QUERY) return d2_sys(D2_AUDIO_CAPS,0);
    if (r->flags==D2_AUDIO_MASTER) {
        if (p->id!=focus) return FS_RO;
        return r->fd==~0u?d2_master_volume():d2_set_volume(r->fd);
    }
    if (!p->background || !p->parent || !p->up) return FS_RO;
    if (r->flags==D2_AUDIO_DROP) {
        if (p->id==audio_owner) release_audio();
        return 0;
    }
    if (r->flags!=D2_AUDIO_TAKE) return FS_INVALID;
    if (p->parent!=focus || procs[focus-1].delivery || (audio_owner && audio_owner!=p->id)) return FS_BUSY;
    int caps=d2_sys(D2_AUDIO_CAPS,0);
    if (caps<=0) return -19;
    if (!audio_owner) {
        grant_io(focus,D2_IO_ALL & ~D2_IO_SOUND);
        grant_io(p->id,D2_IO_SOUND);
        audio_owner=p->id;
    }
    return caps;
}

static int deliver(Process *child,d2_mailbox *mail,int event) {
    Process *parent=&procs[child->parent-1];
    d2_call *r=&mail->msg;
    child->pending=event;
    child->requested=r->output;
    parent->waiting=0;
    parent->delivery=child->id;
    grant_io(child->id,0);
    focus=parent->id;
    grant_io(focus,D2_IO_ALL);
    d2_task answer={.op=D2_REPLY,.id=focus,.value=event,
                    .address=D2_ADDR(mail->data),.bytes=r->input};
    if (d2_control(&answer)) finish(parent,D2_FAULT,0);
    return 0;
}

static int read_input(Process *p,d2_mailbox *mail,unsigned *reply) {
    unsigned n=mail->msg.output<p->input_len?mail->msg.output:p->input_len;
    memcpy(mail->data,p->input,n);
    p->input_len-=n;
    memmove(p->input,p->input+n,p->input_len);
    *reply=n;
    return n;
}

static int answer_stream(Process *p,d2_mailbox *mail) {
    d2_call *r=&mail->msg;
    if (!p->delivery || r->output!=D2_CALL_MAX || r->input>LINE) return FS_INVALID;
    Process *child=&procs[p->delivery-1];
    int event=child->pending;
    d2_task result={.op=D2_REPLY,.id=child->id,.value=event};
    if (event==D2_ASK_KEY) result.value=r->fd;
    else if (event==D2_ASK_LINE) {
        if (!r->input || mail->data[r->input-1] || r->input>child->requested) return FS_INVALID;
        result.address=D2_ADDR(mail->data);
        result.bytes=r->input;
        result.value=r->fd?(int)r->fd:(int)r->input-1;
    } else if (event==D2_STDIN) {
        memcpy(child->input,mail->data,r->input);
        child->input_len=r->input;
        r->output=child->requested;
        result.address=D2_ADDR(mail->data);
        result.value=read_input(child,mail,&result.bytes);
    } else if (r->fd) result.value=r->fd;
    p->delivery=0;
    p->waiting=child->id;
    grant_io(p->id,0);
    focus=child->id;
    grant_io(focus,D2_IO_ALL);
    if (d2_control(&result)) finish(child,D2_FAULT,0);
    return 0;
}

static int environment(Process *p,d2_mailbox *mail,unsigned *reply) {
    d2_call *r=&mail->msg;
    char *data=(char *)mail->data;
    if (r->flags==D2_ENV_LIST) {
        if (r->fd>=D2_ENV_MAX || !*p->env[r->fd]) return FS_MISSING;
        return send_data(mail,reply,p->env[r->fd],strlen(p->env[r->fd])+1);
    }
    if (r->flags>D2_ENV_SET || !r->input || r->input>LINE || data[r->input-1]) return FS_INVALID;
    char *eq=strchr(data,'=');
    if (!!eq!=!!r->flags) return FS_INVALID;
    unsigned n=eq?(unsigned)(eq-data):strlen(data);
    if (!n) return FS_INVALID;
    int empty=-1;
    for (int i=0;i<D2_ENV_MAX;i++) {
        char *s=p->env[i];
        if (!*s) { if (empty<0) empty=i; continue; }
        if (strncasecmp(data,s,n) || s[n]!='=') continue;
        if (!eq) return send_data(mail,reply,s+n+1,strlen(s+n+1)+1);
        if (eq[1]) strcpy(s,data);
        else *s=0;
        return 0;
    }
    if (!eq) return FS_MISSING;
    if (!eq[1]) return 0;
    if (empty<0) return FS_ENV_FULL;
    strcpy(p->env[empty],data);
    return 0;
}

static int dispatch(Process *p,d2_mailbox *mail,unsigned *reply) {
    d2_call *r=&mail->msg;
    unsigned op=r->op,fd=r->fd;
    char *buf=(char *)mail->data;
    *reply=0;
    if (op==D2_ENV) return environment(p,mail,reply);
    if (op==D2_AUDIO) return audio_request(p,r);
    if (op==D2_USB_IO) {
        int n=d2_usb_io(fd,r->pos,r->flags,buf,r->input,r->output);
        if (n>0) *reply=n;
        return n;
    }
    if (op==D2_NETWORK) {
        if (r->flags>=D2N_WIFI_SCAN) return wifi_command(mail,reply);
        unsigned delay=r->pos>>16;
        if (r->flags==D2N_WAIT && (!delay || delay>60000 || r->input || r->output)) return -22;
        int rc=d2_nic(r,p->id);
        if (rc>=0) *reply=r->output;
        if (r->flags==D2N_WAIT && !rc && delay) {
            if (p->tty_dirty) { present(-1,-1); p->tty_dirty=0; }
            p->net_fd=fd;
            p->net_events=r->pos&65535;
            p->net_until=(d2_millis()+delay)&0x7fffffffu;
        }
        return rc;
    }
    if (op==D2_CLIPBOARD) {
        if (p->background && !p->parent) return FS_RO;
        Process *owner=p->background?&procs[p->parent-1]:p;
        if (r->flags==1) {
            unsigned char *copy=r->input?malloc(r->input):NULL;
            if (r->input && !copy) return FS_KERNEL_MEMORY;
            if (r->input) memcpy(copy,buf,r->input);
            free(owner->clipboard);
            owner->clipboard=copy;
            owner->clip_len=r->input;
        } else {
            if (r->flags || r->input) return FS_INVALID;
            if (owner->clip_len>r->output) return FS_LONG;
            if (owner->clip_len) memcpy(buf,owner->clipboard,owner->clip_len);
            *reply=owner->clip_len;
        }
        return owner->clip_len;
    }
    if (op==D2_ANSWER) return answer_stream(p,mail);
    if (p->stream) {
        if (op==D2_WRITE && (fd==1 || fd==2) && r->input) return deliver(p,mail,r->input);
        if (op==D2_READ && fd==0 && r->output && !p->input_len) return deliver(p,mail,D2_STDIN);
        if (op==D2_TTY && fd==D2_MORE) return deliver(p,mail,D2_ASK_KEY);
        if (op==D2_TTY && fd==D2_PROMPT) {
            if (r->output<LINE || !r->input || r->input>LINE || buf[r->input-1]) return FS_INVALID;
            return deliver(p,mail,D2_ASK_LINE);
        }
    }
    if (op==D2_POST || op==D2_RECEIVE) return channel(p,mail,reply);
    if (op==D2_BOOT_DRIVE) return boot_drive;
    if (op==D2_OS_VERSION) return send_data(mail,reply,PEK_VERSION,sizeof(PEK_VERSION));
    if (op==D2_POWER) {
        if (p->background || p->id!=focus) return FS_RO;
        if (!p->shell && !(p->installer && (fd==D2_POWER_BUTTON || fd==D2_POWER_OFF || fd==D2_RESTART))) return FS_RO;
        if (fd==D2_POWER_BUTTON) return d2_sys(D2_MACHINE_POWER,D2_POWER_BUTTON);
        if (fd!=D2_POWER_OFF && fd!=D2_RESTART) return FS_INVALID;
        for (int i=0;i<D2_TASKS;i++) if (procs[i].id) {
            for (int j=3;j<OPEN_MAX;j++) {
                int err=commit(&procs[i].files[j]);
                if (err) return err;
            }
        }
        for (int i=A;i<=C;i++) {
            d2_device d;
            if (!discover(i,&d) && (d.caps&D2_DISK_WRITABLE) && d2_disk_flush(&d)<0) return FS_IO;
        }
        return d2_sys(D2_MACHINE_POWER,fd);
    }
    if (op==D2_MEMORY) {
        if (r->flags==D2_LAST_LAUNCH) return send_data(mail,reply,&p->shortage,sizeof(p->shortage));
        return r->flags?FS_INVALID:free_memory();
    }
    if (op==D2_TTY) {
        if (p->background) return FS_RO;
        return tty(mail,reply,p->shell && p->id==focus);
    }
    if (op==D2_GETCWD) {
        char path[LINE];
        int drive=p->wd.drive;
        path[0]=d2_drive_letter(drive);
        path[1]=':';
        Location here;
        int err=locate(&p->wd,".",&here);
        if (!err) err=fs_path(here.v,here.dir,path+2,sizeof(path)-2);
        if (err) return err;
        return send_data(mail,reply,path,strlen(path)+1);
    }
    if (op==D2_ENUM) {
        d2_device d;
        int err=d2_device_at(fd,&d);
        return err?err:send_data(mail,reply,&d,sizeof(d));
    }
    if (op==D2_DRIVE) {
        if (fd>=VOLUMES) return FS_INVALID;
        d2_device d;
        int err=discover(fd,&d);
        if (err) return err;
        if (r->flags==1) return d.generation;
        err=fd>=SHARED_S?share_sync(volumes+fd,&d,0):refresh(fd);
        if (fd>=SHARED_S && err) return err;
        d2_drive info={d.generation,fd>=SHARED_S?volumes[fd].disk.value:d.value,0,!err,
                       !!(d.caps&D2_DISK_WRITABLE),(int)d.handle==d2_boot_device(),0,0,
                       fd>=SHARED_S?d.value:0};
        if (info.mounted) {
            info.free_bytes=fs_free(&volumes[fd]);
            info.revision=volumes[fd].table.header.revision;
            info.free_entries=fs_free_entries(&volumes[fd]);
        }
        return send_data(mail,reply,&info,sizeof(info));
    }
    if (op==D2_IMAGE) return read_image(p,mail,reply);
    if (op==D2_WRITE_IMAGE) {
        if (!p->admin || p->background || boot_drive!=C) return FS_RO;
        if (fd<3 || fd>=OPEN_MAX || r->input || r->flags) return FS_INVALID;
        Handle *f=&p->files[fd];
        if (f->v!=volumes+C || writable(f->flags)) return FS_RO;
        int err=stale(f);
        return err?err:write_image(f->id,r->pos);
    }
    if (op==D2_FORMAT || op==D2_IMPORT) {
        if (p->background) return FS_RO;
        if (op==D2_FORMAT) {
            if (!p->admin || fd!=A || boot_drive==A) return FS_RO;
            return reformat(A,r->pos);
        }
        if (r->flags>=D2_COPY_BEGIN) return copy_batch(r,buf,p->id);
        if (r->flags && !p->admin) return FS_RO;
        return transfer(r,buf,NULL);
    }
    if (op==D2_PS || op==D2_STOP) {
        if (!fd || fd>D2_TASKS || !procs[fd-1].id) return FS_MISSING;
        Process *other=&procs[fd-1];
        if (op==D2_STOP) {
            if (p->background || !other->background) return FS_RO;
            if (r->pos && r->pos!=other->instance) return FS_CHANGED;
            if (r->flags==D2_LINK && other->parent!=p->id) return FS_MISSING;
            finish(other,D2_FAULT,0);
            return 0;
        }
        d2_job job={.pid=fd,.background=other->background,.waiting=other->waiting || other->net_fd,
            .instance=other->instance,.polls=other->polls};
        strcpy(job.name,other->name);
        d2_task stats={.op=D2_TASK_INFO,.id=fd,.address=D2_ADDR(&job.ram),.bytes=12};
        if (d2_control(&stats)) return FS_INVALID;
        return send_data(mail,reply,&job,sizeof(job));
    }
    if (op==D2_EXEC) {
        if (p->background || r->input<3 || r->input>2*LINE || !*buf || buf[r->input-1] ||
            p->delivery || r->flags>D2_COMMAND) return FS_INVALID;
        int stream=r->flags==D2_STREAM;
        if (stream?r->output!=D2_CALL_MAX:(r->output>D2_PACKET || (r->output && r->flags))) return FS_INVALID;
        unsigned n=strlen(buf)+1;
        if (n>LINE || n>=r->input || r->input-n>LINE) return FS_INVALID;
        Packet *capture=r->output && !stream?calloc(1,sizeof(Packet)):NULL;
        if (r->output && !capture && !stream) return FS_KERNEL_MEMORY;
        int code=launch(p,buf,buf+n,r->flags>D2_LINK?0:r->flags);
        if (!code && r->flags>D2_LINK) {
            Process *child=&procs[p->waiting-1];
            child->stream=stream;
            child->interruptible=1;
        }
        if (!code && capture) {
            Process *child=&procs[p->waiting-1];
            child->capture=r->output;
            child->up=capture;
        } else free(capture);
        return code;
    }
    if (op==D2_SAVE) {
        if (!p->doc_path[0]) return FS_INVALID;
        Volume *v=&volumes[p->doc_drive];
        if (refresh(p->doc_drive) || v->disk.generation!=p->doc_generation) return FS_CHANGED;
        if (fs_find(v,p->doc_dir,p->doc_path)!=p->doc_id ||
            (p->doc_id>0 && memcmp(&p->doc_entry,fs_entry(v,p->doc_id),sizeof(FsEntry))))
            return v->disk.kind==D2_DEV_SHARED?FS_CHANGED:FS_BUSY;
        if (p->doc_id>0 && in_use(v,p->doc_id,1)) return FS_BUSY;
        int id=fs_replace(v,p->doc_dir,p->doc_path,buf,r->input);
        if (id<0) return id;
        p->doc_id=id;
        p->doc_entry=*fs_entry(v,id);
        return 0;
    }
    if (op==D2_ARGS) {
        const char *s=r->flags==D2_ARGS_PATH?p->path:p->args;
        if (s==p->path && !*s) return FS_LONG;
        unsigned n=strlen(s)+1;
        if (r->output<n) return FS_LONG;
        memcpy(buf,s,n);
        *reply=n;
        return n-1;
    }
    if (op==D2_WRITE && (fd==1 || fd==2)) {
        if (p->capture) {
            Packet *out=p->up;
            unsigned room=p->capture-out->used-1,n=r->input<room?r->input:room;
            memcpy(out->data+out->used,buf,n);
            out->used+=n;
            out->data[out->used]=0;
        } else if (!p->background) {
            tty_write(buf,r->input);
            p->tty_dirty=1;
        }
        return r->input;
    }
    if (op==D2_READ && fd==0) {
        if (p->background || !r->output) return 0;
        if (!p->input_len) {
            reset_input();
            int len=prompt("",p->input,0);
            if (len<0) return 0;
            p->input[len]='\n';
            p->input_len=len+1;
        }
        return read_input(p,mail,reply);
    }
    if (op==D2_FLUSH && !fd) {
        for (int i=3;i<OPEN_MAX;i++) {
            int err=commit(&p->files[i]);
            if (err) return err;
        }
        return 0;
    }
    if (op==D2_CLOSE || op==D2_FLUSH || op==D2_READ || op==D2_WRITE || op==D2_FSTAT) {
        if (fd<3 || fd>=OPEN_MAX) return -9;
        Handle *f=&p->files[fd];
        if (op==D2_CLOSE) return f->v?release(f,1):-9;
        int err=stale(f);
        if (err) return err;
        if (op==D2_FLUSH) return commit(f);
        if (op==D2_FSTAT) return info(mail,f->v,f->id,f->len,reply);
        if (op==D2_WRITE) return write_at(f,r->pos,buf,r->input);
        int n=read_at(f,r->pos,buf,r->output);
        if (n>0) *reply=n;
        return n;
    }
    if (op==D2_DOCUMENT) p->doc_path[0]=0;
    if (!r->input || r->input>2*LINE || buf[r->input-1] || !buf[0]) return FS_INVALID;
    Location loc;
    int err=locate(&p->wd,buf,&loc);
    if (err) return err;
    if (loc.v->disk.kind==D2_DEV_SHARED && ((op==D2_DIRENT && !fd) || op==D2_DOCUMENT ||
        op==D2_OPEN || op==D2_COPY || op==D2_CHDIR || op==D2_RENAME)) {
        err=share_sync(loc.v,&loc.v->disk,1);
        if (err) return err;
    }
    if (op==D2_OPEN) {
        if (fd<3 || fd>=OPEN_MAX) return -9;
        return acquire(&p->files[fd],&loc,r->flags);
    }
    if (op==D2_MKDIR) {
        int n=fs_create(loc.v,loc.dir,loc.path,FS_DIR);
        return n<0?n:0;
    }
    int id=fs_find(loc.v,loc.dir,loc.path);
    if (op==D2_DOCUMENT) {
        if (id<0 && id!=FS_MISSING) return id;
        if (!id || (id>0 && fs_entry(loc.v,id)->type!=FS_FILE)) return FS_IS_DIR;
        if (strlen(loc.path)>=LINE) return FS_LONG;
        char path[LINE];
        strcpy(path,loc.path);
        if (id>0) {
            if (fs_entry(loc.v,id)->size>r->output) return FS_LONG;
            int n=fs_read(loc.v,id,0,buf,r->output);
            if (n<0) return n;
            /* При полном чтении флешка замечает замену файла той же длины */
            if (loc.v->disk.kind==D2_DEV_SHARED) {
                err=share_sync(loc.v,&loc.v->disk,0);
                if (err) return err;
                if (fs_find(loc.v,loc.dir,path)!=id) return FS_CHANGED;
            }
            *reply=n;
        }
        p->doc_id=id;
        if (id>0) p->doc_entry=*fs_entry(loc.v,id);
        p->doc_generation=loc.v->disk.generation;
        p->doc_drive=loc.v-volumes;
        p->doc_dir=loc.dir;
        strcpy(p->doc_path,path);
        return id<0?FS_MISSING:(int)*reply;
    }
    if (id<0) return id;
    FsEntry *e=fs_entry(loc.v,id);
    if (op==D2_DIRENT || op==D2_CHDIR) {
        if (e && e->type!=FS_DIR) return FS_NOT_DIR;
        if (op==D2_CHDIR) {
            int drive=loc.v-volumes;
            p->wd.drive=drive;
            p->wd.dirs[drive]=id;
            return 0;
        }
        return next_entry(mail,reply,loc.v,id,fd);
    }
    if (op==D2_STAT && r->flags==D2_STAT_ID) return 1+id+(loc.v-volumes)*FS_SLOTS;
    if ((op==D2_STAT && r->flags==D2_STAT_TREE) ||
        (op==D2_UNLINK && (r->flags==D2_UNLINK_TREE || r->flags==D2_UNLINK_CHILDREN))) {
        d2_tree tree;
        int rc=directory_tree(loc.v,id,r,&tree);
        return rc || op==D2_UNLINK?rc:send_data(mail,reply,&tree,sizeof(tree));
    }
    if (op==D2_STAT) return info(mail,loc.v,id,e?e->size:0,reply);
    if (op==D2_ACCESS) {
        if ((r->flags&W_OK) && (!(loc.v->disk.caps&D2_DISK_WRITABLE) || (e && (e->flags&FS_SYSTEM)))) return FS_RO;
        return 0;
    }
    if (!id || in_use(loc.v,id,op!=D2_COPY)) return FS_BUSY;
    if (op==D2_UNLINK) {
        if (r->flags && r->flags!=e->type) return e->type==FS_DIR?FS_IS_DIR:FS_NOT_DIR;
        return fs_remove(loc.v,id);
    }
    if (op==D2_RENAME || op==D2_COPY) {
        unsigned offset=strlen(buf)+1;
        if (offset>=r->input || !buf[offset]) return FS_INVALID;
        Location dest;
        err=locate(&p->wd,buf+offset,&dest);
        if (err) return err;
        int old=fs_find(dest.v,dest.dir,dest.path);
        if (op==D2_RENAME && r->flags==D2_RENAME_EXACT)
            return loc.v!=dest.v?FS_INVALID:fs_rename(loc.v,id,dest.dir,dest.path);
        if (op==D2_RENAME && r->flags==D2_RENAME_REPLACE) {
            if (loc.v!=dest.v || !old) return FS_INVALID;
            if (old<0) return old==FS_MISSING?fs_rename(loc.v,id,dest.dir,dest.path):old;
            if (in_use(dest.v,old,1)) return FS_BUSY;
            return fs_publish_file(loc.v,id,old);
        }
        if (!old || (old>0 && fs_entry(dest.v,old)->type==FS_DIR)) {
            dest.dir=old;
            dest.path=e->name;
            old=fs_find(dest.v,dest.dir,dest.path);
        }
        if (op==D2_COPY) {
            if (old>=0) return FS_EXISTS;
            int result=fs_copy(loc.v,id,dest.v,dest.dir,dest.path);
            return result<0?result:0;
        }
        if (loc.v!=dest.v) return FS_INVALID;
        return fs_rename(loc.v,id,dest.dir,dest.path);
    }
    return -38;
}

static void finish(Process *p,int state,int code) {
    int error=0;
    if (p->id==audio_owner) release_audio();
    cancel_copy(p->id);
    if (p->delivery) {
        Process *child=&procs[p->delivery-1];
        child->parent=0;
        finish(child,D2_FAULT,D2_FAULT_OTHER);
        p->delivery=0;
    }
    for (int i=3;i<OPEN_MAX;i++) {
        Handle *file=&p->files[i];
        if (file->v) {
            int err=release(file,state==D2_EXIT);
            if (err) error=err;
        }
    }
    if (!p->background) {
        for (int i=0;i<D2_TASKS;i++) {
            Process *child=&procs[i];
            if (child->id && child->background && child->parent==p->id)
                finish(child,D2_FAULT,0);
        }
    }
    d2_task stop={.op=D2_KILL,.id=p->id};
    d2_control(&stop);
    p->id=0;
    free(p->clipboard);
    if (p->background) {
        if (state==D2_FAULT && code>=D2_FAULT_TRAP && code<=D2_FAULT_OTHER) p->fault=code;
        if (p->up) free(p->up->extra);
        if (p->down) free(p->down->extra);
        free(p->up);
        free(p->down);
        return;
    }
    d2_task reset={.op=D2_RESET_IO,.rights=D2_IO_ALL};
    d2_control(&reset);
    reset_input();
    if (state!=D2_EXIT) {
        if (code!=-4 && (state!=D2_FAULT || code>D2_FAULT_OTHER || code<D2_FAULT_TRAP)) code=D2_FAULT_OTHER;
        if (!p->parent) status(code);
    } else if (!p->capture && !p->stream && code>0 && !p->admin) print("\nКод завершения   %d\n",code);
    status(error);
    focus=p->parent;
    if (focus) {
        Process *parent=&procs[focus-1];
        parent->waiting=0;
        grant_io(focus,D2_IO_ALL);
        d2_task answer={.op=D2_REPLY,.id=focus,.value=code};
        if (p->stream) {
            answer.value=D2_ENDED;
            answer.address=D2_ADDR(&code);
            answer.bytes=sizeof(code);
        } else if (p->capture) {
            answer.address=D2_ADDR(p->up->data);
            answer.bytes=p->up->used+1;
        }
        if (d2_control(&answer)) finish(parent,D2_FAULT,0);
    }
    free(p->up);
}

static int step(Process *p) {
    if (p->interruptible && d2_sys(D2_INPUT_MODE,-1)<=1 && d2_take_char(3)) {
        finish(p,D2_FAULT,-4);
        return 1;
    }
    if (p->net_fd) {
        unsigned left=(p->net_until-d2_millis())&0x7fffffffu;
        int waiting=left && left<=60000;
        d2_call poll={.version=1,.fd=p->net_fd,.pos=p->net_events,.flags=waiting?D2N_WAIT:D2N_POLL};
        int ready=d2_nic(&poll,p->id);
        if (!ready && waiting) {
            if (p->interruptible && left>32) left=32;
            if (left<idle_ms) idle_ms=left;
            return 0;
        }
        p->net_fd=0;
        d2_task answer={.op=D2_REPLY,.id=p->id,.value=ready};
        if (d2_control(&answer)) finish(p,D2_FAULT,0);
        return 1;
    }
    if (p->until) {
        unsigned left=(p->until-d2_millis())&0x7fffffffu;
        if (left && left<=60000) {
            if (p->interruptible && left>32) left=32;
            if (left<idle_ms) idle_ms=left;
            return 0;
        }
        p->until=0;
    }
    d2_mailbox *mail=&mailboxes[p->background];
    d2_task t={.op=D2_RUN,.id=p->id,.address=D2_ADDR(mail),.bytes=sizeof(*mail),
               .value=p->background?32768:262144};
    int state=d2_control(&t);
    if (state==D2_SLEEPING) {
        p->until=(d2_millis()+t.value)&0x7fffffffu;
        if (p->interruptible && t.value>32) t.value=32;
        if ((unsigned)t.value<idle_ms) idle_ms=t.value;
        return 0;
    }
    if (state==D2_REQUEST) {
        unsigned reply;
        int code=dispatch(p,mail,&reply);
        if (p->waiting || p->net_fd || (!p->background && focus!=p->id)) return 1;
        d2_task answer={.op=D2_REPLY,.id=p->id,.value=code,.address=D2_ADDR(mail->data),.bytes=reply};
        if (d2_control(&answer)) finish(p,D2_FAULT,0);
    } else if (state!=D2_QUANTUM) finish(p,state,t.value);
    return 1;
}

int scheduler(void) {
    static unsigned cursor;
    /* В ожидании ввода терминал тоже вызывает планировщик */
    unsigned wifi=wifi_poll();
    if (wifi<idle_ms) idle_ms=wifi;
    for (int i=0;i<D2_TASKS;i++) {
        Process *p=&procs[cursor++%D2_TASKS];
        if (p->id && p->background && step(p)) return 1;
    }
    return 0;
}

static int executable(WorkingDir *wd,const char *name, Location *loc) {
    int id=lookup_path(wd,name,loc);
    if (id>=0 || strlen(name)>LINE-14) return id;
    char path[LINE];
    snprintf(path,sizeof(path),"%s.D2",name);
    id=lookup_path(wd,path,loc);
    if (id>=0 || strchr(name,'\\') || strchr(name,'/') || strchr(name,':')) return id;
    snprintf(path,sizeof(path),"%c:/BIN/%s%s",boot_drive==C?'C':'A',name,strchr(name,'.')?"":".D2");
    return lookup_path(wd,path,loc);
}

static int launch(Process *parent,const char *name,const char *args,int background) {
    if (parent) parent->shortage=(d2_launch_memory){0};
    int slot=0;
    while (slot<D2_TASKS && procs[slot].id) slot++;
    if (slot==D2_TASKS) return FS_BUSY;
    WorkingDir wd=parent?parent->wd:initial;
    Location loc;
    int id=executable(&wd,name,&loc);
    if (id<0) return id;
    FsEntry *e=fs_entry(loc.v,id);
    if (!e || e->type!=FS_FILE) return -8;
    if (in_use(loc.v,id,0)) return FS_BUSY;
    /* Для скрипта путь, аргументы и рабочая папка остаются его собственными */
    Volume *image=loc.v;
    int program=id;
    if (d2_lua_path(e->name)) {
        image=volumes+boot_drive;
        program=fs_find(image,0,"bin/lua.d2");
        if (program<0) return program;
        if (in_use(image,program,0)) return FS_BUSY;
    }
    FsEntry *code=fs_entry(image,program);
    if (!code || code->type!=FS_FILE || code->size<17 || code->size>D2_BOOT_MAX) return -8;
    void *binary=malloc(code->size);
    if (!binary) return FS_KERNEL_MEMORY;
    int n=fs_read(image,program,0,binary,code->size);
    d2_task load={.op=D2_CREATE,.id=slot+1,.address=D2_ADDR(binary),.bytes=code->size,
                  .rights=background?0:D2_IO_ALL};
    int rc=n==(int)code->size?d2_control(&load):FS_IO;
    free(binary);
    if (n!=(int)code->size) return n<0?n:FS_IO;
    if (rc==D2_WORLD_MEMORY || rc==D2_NO_MEMORY) {
        if (parent) parent->shortage=(d2_launch_memory){load.value,load.bytes};
        return rc==D2_WORLD_MEMORY?FS_WORLD_MEMORY:FS_RAM;
    }
    if (rc) return -8;
    Process *p=&procs[slot];
    memset(p,0,sizeof(*p));
    p->id=slot+1;
    p->instance=++sequence;
    p->wd=wd;
    if (parent) memcpy(p->env,parent->env,sizeof(p->env));
    else {
        strcpy(p->env[0],boot_drive==C?"PATH=C:/APPS/DEV/BIN;C:/BIN;C:/APPS":"PATH=A:/BIN;A:/APPS");
        strcpy(p->env[1],boot_drive==C?"HOME=C:/HOME":"HOME=A:/");
        strcpy(p->env[2],"TEMP=C:/TEMP");
    }
    p->background=!!background;
    if (background==D2_LINK) {
        p->parent=parent->id;
        p->up=calloc(1,sizeof(Packet));
        p->down=calloc(1,sizeof(Packet));
        if (!p->up || !p->down) {
            finish(p,D2_FAULT,0);
            return FS_KERNEL_MEMORY;
        }
    }
    p->admin=code==e && (e->flags&FS_TOOL) && (int)loc.v->disk.handle==d2_boot_device();
    p->installer=p->admin && boot_drive==A && loc.v==volumes+A && id==fs_find(loc.v,0,"setup.d2");
    p->shell=!background && (e->flags&FS_MANAGED) &&
        (loc.v==volumes+C || (int)loc.v->disk.handle==d2_boot_device()) &&
        (id==fs_find(loc.v,0,"bin/shell.d2") || id==fs_find(loc.v,0,"bin/desk.d2"));
    if (!fs_path(loc.v,id,p->path+2,LINE-2)) {
        p->path[0]=d2_drive_letter(loc.v-volumes);
        p->path[1]=':';
    }
    strcpy(p->name,e->name);
    strcpy(p->args,args);
    if (background) return p->id;
    release_audio();
    if (parent) {
        p->parent=parent->id;
        parent->waiting=p->id;
        d2_task revoke={.op=D2_GRANT,.id=parent->id};
        d2_control(&revoke);
    }
    focus=p->id;
    return 0;
}

int run_init(void) {
    int rc=launch(NULL,"/SYS/INIT.D2","",0);
    if (rc<0) {
        output("SYS/INIT.D2   ",WHITE);
        status(rc);
        present(-1,-1);
        return 1;
    }
    while (focus) {
        // Если все процессы ждут, можно уснуть до ближайшего таймера
        idle_ms=60000;
        int ran=step(&procs[focus-1]);
        if (!scheduler() && !ran) d2_sleep_ms(idle_ms);
    }
    return 0;
}
