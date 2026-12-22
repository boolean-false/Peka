/* Образ собирается во временном файле без доступа к блочным устройствам */
#include "args.h"
#include "../os/fs.h"
#include "../os/pack.h"
#include "../os/bundle.h"
#include <unistd.h>

static int image;
static unsigned sectors=2880;
static Volume disk,draft;

int fs_io(Volume *v,int op,unsigned sector,unsigned count,void *data) {
    (void)v;
    if (sector>sectors || count>sectors-sector || lseek(image,sector*512,SEEK_SET)<0) return FS_IO;
    int bytes=count*512;
    if (op==D2_DISK_READ) return read(image,data,bytes)==bytes?0:FS_IO;
    if (op==D2_DISK_WRITE) return write(image,data,bytes)==bytes?0:FS_IO;
    return FS_INVALID;
}

static int entry(char *target,const char *path,int flags) {
    for (char *p=target;*p;p++) {
        if (p==target || *p!='/') continue;
        *p=0;
        int id=fs_find(&draft,0,target);
        if (id==FS_MISSING) id=fs_create(&draft,0,target,FS_DIR);
        *p='/';
        if (id<0) return id;
    }
    if (!path) return fs_create(&draft,0,target,FS_DIR);
    if (fs_find(&draft,0,target)!=FS_MISSING) return FS_EXISTS;
    FILE *f=fopen(path,"rb");
    if (!f || fseek(f,0,SEEK_END)) fail("Нет файла %s",path);
    long size=ftell(f);
    if (size<0 || (unsigned)size>sectors*512 || fseek(f,0,SEEK_SET)) fail("Проверьте размер %s",path);
    int id=fs_create(&draft,0,target,FS_FILE);
    static Byte block[FS_CHUNK];
    for (unsigned pos=0;id>0 && pos<(unsigned)size;pos+=sizeof(block)) {
        unsigned n=size-pos;
        if (n>sizeof(block)) n=sizeof(block);
        if (fread(block,1,n,f)!=n) fail("Не прочитать %s",path);
        int result=fs_write(&draft,id,pos,block,n);
        if (result<0) id=result;
    }
    if (fclose(f)) fail("Не прочитать %s",path);
    if (id<=0 || !flags) return id;
    int err=fs_protect(&draft,id,flags);
    return err?err:id;
}

static unsigned data_sectors;

static void collect(const char *folder,const char *prefix,const char *out,Buffer *files,int depth) {
    if (depth>16) fail("Слишком много вложенных папок в %s",folder);
    d2_dirent e;
    int next=0;
    while ((next=d2_next(folder,next,&e))>0) {
        char path[256],target[256];
        if (snprintf(path,sizeof(path),"%s/%s",folder,e.name)>=256 ||
            snprintf(target,sizeof(target),"%s%s%s",prefix,e.name,e.type==FS_DIR?"/":"")>=256)
            fail("Длинный путь в %s",folder);
        if (e.type==FS_DIR) collect(path,target,out,files,depth+1);
        else {
            if (same_file(out,path)) fail("Выход совпадает с исходным файлом");
            data_sectors+=(e.size+511)/512;
            if (data_sectors>FS_LIMIT) fail("Пакет больше 128 МиБ");
            put(files,target,strlen(target)+1);
            put(files,path,strlen(path)+1);
        }
    }
    if (next<0) fail("Не прочитать каталог %s",folder);
}

static void compress_package(const char *out) {
    static PackedIndex index;
    static Byte data[PK_BLOCK],block[2*PK_BLOCK];
    int bytes=lseek(image,0,SEEK_END);
    if (bytes<FS_FIRST*512 || bytes>PK_MAX || lseek(image,0,SEEK_SET)) fail("Неверный размер пакета");
    index.magic=PK_MAGIC;
    index.bytes=bytes;
    int target=repack_output(out);
    unsigned header=packed_start(&index,0),pos=header;
    if (write(target,&index,header)!=(int)header) fail("Нет места для оглавления");
    for (unsigned i=0;i<packed_count(index.bytes);i++) {
        unsigned n=index.bytes-i*PK_BLOCK;
        if (n>PK_BLOCK) n=PK_BLOCK;
        if (read(image,data,n)!=(int)n) fail("Не прочитать образ");
        unsigned len=packed_encode(data,n,block);
        if (len>=n) len=n;
        if (write(target,len==n?data:block,len)!=(int)len) fail("Не записать блок");
        pos+=len;
        index.entry[i].end=pos;
        index.entry[i].check=packed_sum(data,n);
    }
    int pad=(512-pos%512)%512;
    memset(block,0,pad);
    if (pos+pad>PK_MAX || (pad && write(target,block,pad)!=pad) ||
        lseek(target,0,SEEK_SET) || write(target,&index,header)!=(int)header)
        fail("Не завершить пакет");
}

static void package(const char *folder,const char *out) {
    Bundle app;
    if (bundle_read(&app,folder)) fail("Проверьте package.app в %s",folder);
    Buffer files={0};
    collect(folder,"",out,&files,0);
    image=begin_output("C:/temp/package.pek");
    sectors=package_sectors(data_sectors);
    d2_device d={.value=sectors,.caps=D2_DISK_WRITABLE|D2_DISK_READABLE};
    if (fs_format(&disk,&d)) fail("Не создать D2FS");
    fs_begin(&draft,&disk);
    for (unsigned pos=0;pos<files.n;) {
        char *name=(char *)files.p+pos;
        char *src=name+strlen(name)+1;
        if (entry(name,src,0)<=0) fail("Не упаковать %s",name);
        pos+=strlen(name)+strlen(src)+2;
    }
    char magic[64];
    int id=fs_find(&draft,0,app.entry);
    if (id<1 || !bundle_program(app.entry,magic,fs_read(&draft,id,0,magic,sizeof(magic))))
        fail("Проверьте программу %s",app.entry);
    if (app.icon[0] && fs_find(&draft,0,app.icon)<1) fail("Нет значка %s",app.icon);
    if (fs_commit(&disk,&draft,0) || fs_mount(&disk,&d)) fail("Не проверить пакет");
    compress_package(out);
    finish_output(out);
    printf("Собран %s   %s %s\n",out,app.title,app.version);
}

int main(void) {
    char args[256],*argv[5];
    int argc=command_line(args,argv,5);
    if (argc==4 && !strcmp(argv[0],"--app") && !strcmp(argv[2],"-o")) {
        package(argv[1],argv[3]);
        return 0;
    }
    if ((argc!=3 && (argc!=5 || strcmp(argv[3],"-s") || strcmp(argv[4],"16"))) ||
        strcmp(argv[1],"-o") || same_file(argv[2],argv[0])) {
        puts("mkdisk список -o диск.img [-s 16]");
        puts("mkdisk --app папка -o приложение.pek");
        return 1;
    }
    if (argc==5) sectors=32768;
    FILE *f=fopen(argv[0],"r");
    if (!f) fail("Не открыть %s",argv[0]);
    image=begin_output(argv[2]);
    d2_device d={.value=sectors,.caps=D2_DISK_WRITABLE|D2_DISK_READABLE};
    if (fs_format(&disk,&d)) fail("Не создать D2FS");
    fs_begin(&draft,&disk);
    char line[768],*parts[3],buf[BUFSIZ];
    setbuf(f,buf);
    int boot=0,files=0;
    for (int i=1;fgets(line,sizeof(line),f);i++) {
        if (strlen(line)>=sizeof(line)-1) fail("%s(%d): длинная строка",argv[0],i);
        if (*line=='#') continue;
        int n=arguments(line,parts,3,1);
        if (!n) continue;
        int flags=0,kernel=!strcmp(parts[0],"boot"),dir=!strcmp(parts[0],"dir");
        if (!strcmp(parts[0],"managed")) flags=FS_MANAGED;
        else if (!strcmp(parts[0],"tool")) flags=FS_TOOL;
        else if (!kernel && !dir && strcmp(parts[0],"file")) fail("%s(%d): неверный тип",argv[0],i);
        if (n!=(dir?2:3) || (kernel && boot)) fail("%s(%d): проверьте список",argv[0],i);
        if (!dir && same_file(argv[2],parts[2])) fail("Выход совпадает с исходным файлом");
        int id=entry(parts[1],dir?NULL:parts[2],flags);
        if (id<=0) fail("%s(%d): %s   D2FS %d",argv[0],i,parts[1],id);
        if (kernel) boot=id;
        if (!dir) files++;
    }
    if (ferror(f) || fclose(f) || !files) fail("Не прочитать список %s",argv[0]);
    if (fs_commit(&disk,&draft,boot) || fs_mount(&disk,&d)) fail("Не проверить образ D2FS");
    finish_output(argv[2]);
    printf("D2FS   %s   файлов %d   свободно %u КиБ\n",argv[2],files,fs_free(&disk)/1024);
    return 0;
}
