#include "object.h"
#ifdef D2_GUEST
#include "args.h"
#endif
#ifndef LINK_ONLY
void compile(Input *in,const char *path,int argc,char **argv,int preprocess_only);
#endif

static const char *suffix(const char *s) {
    const char *at=strrchr(s,'.'),*part=strrchr(s,'/');
    return at && (!part || at>part)?at:"";
}

static unsigned size_arg(char *s) {
    char *end;
    unsigned long n=strtoul(s,&end,10);
    if (!n || n>67108864 || *end) fail("Неверное число %s",s);
    return n;
}

static int choice(const char *name,const char **labels) {
    for (int i=0;labels[i];i++) if (!strcmp(labels[i],name)) return i;
    fail("Нет такого варианта %s",name);
    return 0;
}

int driver(int argc,char **argv) {
    Options opts={0};
    const char *out=NULL,*lib=NULL;
    char fallback[272];
    int count=0,mode=0,has_c=0,nostd=0,kind=0;
    Input *files=zero((argc+1)*sizeof(Input));
    static const char *kinds[]={"console","window","fullscreen","tool",NULL};
    static const char *icons[]={"program","calc","clock","edit","paint","image","sound","term","joy","help","settings",NULL};
    if (argc<2 || !strcmp(argv[1],"/?") || !strcmp(argv[1],"--help")) {
#ifndef LINK_ONLY
        puts("CC имя.c [-c] [-Iпуть] [-Dимя] [-o имя.d2] [-E]");
#endif
        puts("LD файл.o ... [-o имя.d2] [--ram байт] [--stack байт] [--map файл]");
        puts("   [--kind window --title Название --icon program] [-nostdlib]");
        puts("LD -r файл.o ... -o библиотека.a");
        return 0;
    }
    for (int i=1;i<argc;i++) {
        char *a=argv[i];
        if (!strcmp(a,"-c")) mode=1;
        else if (!strcmp(a,"-r")) mode=2;
        else if (!strcmp(a,"-E")) mode=3;
        else if (!strcmp(a,"-nostdlib")) nostd=1;
        else if (*a!='-') files[count++].path=a;
        else if (a[1]=='I'||a[1]=='D'||a[1]=='U') {
            if (!a[2] && ++i==argc) fail("Нет аргумента %s",a);
        } else {
            if (++i==argc) fail("Нет аргумента %s",a);
            char *arg=argv[i];
            if (!strcmp(a,"-o")) out=arg;
            else if (!strcmp(a,"--ram")) opts.ram=size_arg(arg);
            else if (!strcmp(a,"--stack")) opts.stack=size_arg(arg);
            else if (!strcmp(a,"--kind")) { kind=1; opts.kind=choice(arg,kinds); }
            else if (!strcmp(a,"--title")) opts.title=arg;
            else if (!strcmp(a,"--icon")) opts.icon=choice(arg,icons);
            else if (!strcmp(a,"--map")) opts.map=arg;
            else if (!strcmp(a,"--lib")) lib=arg;
            else fail("Неизвестный параметр %s",a);
        }
    }
    if (!count || ((mode==1||mode==3) && count!=1)) fail("Проверьте число входных файлов");
    if (!out) {
        const char *p=files[0].path;
        int n=strlen(p)-strlen(suffix(p));
        if (n>255) fail("Длинное имя %s",p);
        memcpy(fallback,p,n);
        strcpy(fallback+n,mode==1?".o":mode==2?".a":mode==3?".i":".d2");
        out=fallback;
    }
    if (!kind && !mode && count==1 && !strcasecmp(suffix(files->path),".c"))
        opts.kind=source_kind(files->path);
    if (opts.kind && !opts.title) {
        const char *leaf=strrchr(out,'/');
        opts.title=leaf?leaf+1:out;
    }
#ifdef D2_GUEST
    if (!lib) lib="C:/APPS/DEV/LIB/LIBC.A";
#endif
    if (lib && !nostd && !mode) files[count++].path=lib;
    for (int i=0;i<count;i++) {
        const char *path=files[i].path;
        if (same_file(out,path) || (opts.map && (same_file(opts.map,path)||same_file(opts.map,out))))
            fail("Выход совпадает с исходным файлом %s",path);
        if (!strcasecmp(suffix(path),".c")) {
#ifdef LINK_ONLY
            fail("Сначала соберите %s через CC",path);
#else
            if (has_c++) fail("Используйте CC -c для отдельных модулей, затем LD");
            compile(files+i,path,argc,argv,mode==3);
#endif
        } else {
            read_input(files+i,path);
            if (files[i].len<5 || memcmp(files[i].p,"D2O1",4)) fail("Неверный объект %s",path);
        }
    }
    if (!mode) link_program(files,count,out,&opts);
    else if (mode==2) {
        Buffer b={0};
        for (int i=0;i<count;i++) put(&b,files[i].p,files[i].len);
        publish(out,b.p,b.n);
    } else {
        if (!has_c) fail("Нужен исходный файл .c");
        publish(out,files->p,files->len);
    }
    return 0;
}

#ifdef D2_GUEST
int main(void) {
    char line[256],*argv[260]={"cc"};
    int n=d2_arguments(line,sizeof(line)),argc=1;
    if (n<0) fail("Слишком длинная команда");
    char *p=line;
    if (*p=='@') {
        Input args;
        read_input(&args,p+1);
        if (args.len>=32768) fail("Длинный файл параметров");
        p=zero(args.len+1);
        memcpy(p,args.p,args.len);
        for (char *q=p;*q;q++) if (*q=='\r' || *q=='\n') *q=' ';
    }
    argc+=arguments(p,argv+1,259,1);
    return driver(argc,argv);
}
#else
int main(int argc,char **argv) { return driver(argc,argv); }
#endif
