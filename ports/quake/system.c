/* Системный слой для локальной сборки. Те же файлы работают под PekOS и с ресурсом 0 */
#include "quakedef.h"
#include <sys/stat.h>
#include "d2.h"
#include <d2fs.h>
#include <d2_os.h>
#include <d2_net.h>

qboolean isDedicated;
cvar_t sys_nostdout={.name="sys_nostdout",.string="0"};
static int status, trace_clock, reset_clock;
int d2_render=1;
void D2_ReportVideo(void);

static void message(char *format,va_list args) {
    char text[1024];
    vsnprintf(text,sizeof(text),format,args);
    for (char *p=text;*p;p++) d2_putc(*p);
}
void Sys_Printf(char *format,...) {
    va_list ap;
    va_start(ap,format);
    message(format,ap);
    va_end(ap);
}
void Sys_Error(char *format,...) {
    va_list ap;
    va_start(ap,format);
    Sys_Printf("\nQuake: ");
    message(format,ap);
    va_end(ap);
    Sys_Printf("\n");
    exit(1);
}
void Sys_Quit(void) { Host_Shutdown(); exit(0); }
void Sys_DebugLog(char *file,char *format,...) { (void)file; (void)format; }
void Sys_LowFPPrecision(void) {}
void Sys_HighFPPrecision(void) {}
void Sys_MakeCodeWriteable(unsigned long addr,unsigned long len) { (void)addr; (void)len; }
int VCR_Init(void) { return -1; }
void Sys_mkdir(char *path) { mkdir(path,0755); }
char *Sys_ConsoleInput(void) { return NULL; }
void Sys_Sleep(void) { d2_sleep_ms(1); }
double Sys_FloatTime(void) {
    static unsigned last;
    static double elapsed;
    unsigned now=d2_millis();
    elapsed+=((now-last)&0x7fffffffu)*.001;
    last=now;
    return elapsed;
}

int Sys_FileOpenRead(char *name,int *handle) {
    FILE *f=fopen(name,"rb");
    *handle=-1;
    if (!f) return -1;
    if (fseek(f,0,SEEK_END)) { fclose(f); return -1; }
    int length=ftell(f);
    if (length<0 || fseek(f,0,SEEK_SET)) { fclose(f); return -1; }
    *handle=(int)f;
    return length;
}
int Sys_FileOpenWrite(char *name) {
    FILE *f=fopen(name,"wb");
    if (!f) Sys_Error("Can't write %s",name);
    return (int)f;
}
void Sys_FileClose(int h) { if (h>0) fclose((FILE *)h); }
int Sys_FileRead(int h,void *p,int n) { return n<0?0:(int)fread(p,1,n,(FILE *)h); }
int Sys_FileWrite(int h,void *p,int n) { return n<0?0:(int)fwrite(p,1,n,(FILE *)h); }
void Sys_FileSeek(int h,int pos) { if (fseek((FILE *)h,pos,SEEK_SET)) Sys_Error("Seek %d",pos); }
int Sys_FileTime(char *name) {
    struct stat s;
    return stat(name,&s)<0?-1:1;
}

static void checkpoint(const char *label) {
    reset_clock=1;
    if (!status || !sv.active || sv.num_edicts<2) return;
    float *pos=EDICT_NUM(1)->v.origin;
    Sys_Printf("[D2 %s %s %d %d %d %d]\n",label,sv.name,(int)(sv.time*1000+.5),
               (int)(pos[0]*8),(int)(pos[1]*8),(int)(pos[2]*8));
}

FILE *D2_OpenSave(const char *path) {
    static char buffer[BUFSIZ];
    FILE *f=fopen(path,"w");
    if (f) setbuf(f,buffer);
    return f;
}

int D2_CloseSave(FILE *f) {
    int error=ferror(f);
    if (fclose(f) || error) {
        Con_Printf("Save failed\n");
        return 0;
    }
    checkpoint("saved");
    return 1;
}

void D2_Loaded(void) { checkpoint("loaded"); }

static void args(void) {
    static char line[256];
    static char *argv[32]={"quake"};
    int n=1;
    if (d2_sys(D2_CALL,-1)==1) {
        if (d2_arguments(line,sizeof(line))<0) Sys_Error("Arguments");
    } else {
        d2_mount_resource("id1/pak0.pak",0);
        if (!d2_mount_resource("ARGS.TXT",1)) {
            FILE *f=fopen("ARGS.TXT","rb");
            if (f) { fread(line,1,sizeof(line)-1,f); fclose(f); }
        }
    }
    for (char *p=line;*p && n<31;) {
        while (*p==' ') p++;
        if (!*p) break;
        argv[n++]=p;
        while (*p && *p!=' ') p++;
        if (*p) *p++=0;
    }
    COM_InitArgv(n,argv);
    status=COM_CheckParm("-d2status");
    trace_clock=COM_CheckParm("-d2clock");
}

int main(void) {
    args();
    quakeparms_t p={.basedir=".",.cachedir="",.argc=com_argc,.argv=com_argv};
    /* В этом порте кэш моделей и звуков размещается отдельно через malloc */
    p.memsize=6*1024*1024;
    while (!(p.membase=malloc(p.memsize))) {
        p.memsize-=256*1024;
        if (p.memsize<MINIMUM_MEMORY) Sys_Error("Heap < %d",MINIMUM_MEMORY);
    }
    Sys_Printf("D2 heap %d\n",p.memsize);
    Host_Init(&p);
    Cvar_RegisterVariable(&sys_nostdout);
    Cbuf_AddText("bind a +moveleft\nbind d +moveright\nbind MOUSE1 +attack\nbind MOUSE2 +jump\n");
    double previous=Sys_FloatTime();
    int ready=0,last_menu=-1,last_players=0;
    char map[MAX_QPATH]={0};
    for (;;) {
        double now=Sys_FloatTime();
        if (now-previous<.001) { Sys_Sleep(); continue; }
        /* Длинный кадр делим на шаги физики до 100 мс. После паузы не
           пытаемся отыграть всё пропущенное время и рисуем только один раз */
        double delta=now-previous;
        if (delta>.25) delta=.25;
        int steps=1;
        if (sv.active && !sv.paused && !cls.demoplayback && cls.signon==SIGNONS && key_dest==key_game) {
            if (delta>.200001) steps=3;
            else if (delta>.100001) steps=2;
        }
        /* Когда игрок перешёл на другой ПК, оставляем серверу физику,
           ввод и сеть. Рисование его собственного вида задерживает пакеты */
        int serving=0;
        if (sv.active && svs.maxclients>1 && cls.signon==SIGNONS) {
            d2_net_info info;
            serving=!d2_net_config(&info) && (info.flags&D2_NET_SERVING);
        }
        double before=host_time;
        for (int i=1;i<=steps;i++) {
            d2_render=!serving && i==steps;
            Host_Frame((float)(delta/steps));
        }
        if (trace_clock && cls.signon==SIGNONS)
            Sys_Printf("[D2 tick %d %d]\n",steps,(int)((host_time-before)*1000+.5));
        previous=reset_clock ? Sys_FloatTime() : now;
        reset_clock=0;
        if (status || com_argc==1) {
            if (status && sv.active && svs.maxclients>1) {
                int players=0;
                for (int i=0;i<svs.maxclients;i++)
                    if (svs.clients[i].active && svs.clients[i].spawned) players++;
                if (players!=last_players) {
                    Sys_Printf("[D2 LAN %d]\n",players);
                    last_players=players;
                }
            }
            if (cls.signon==SIGNONS && cl.worldmodel && strcmp(map,cl.worldmodel->name)) {
                if (status) D2_ReportVideo();
                strcpy(map,cl.worldmodel->name);
                Sys_Printf("[D2 map %s]\n",cl.worldmodel->name);
                ready=1;
            }
            if (ready && last_menu!=(key_dest==key_menu)) {
                last_menu=key_dest==key_menu;
                Sys_Printf("[D2 menu %d]\n",last_menu);
            }
        }
    }
}
