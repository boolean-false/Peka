/* Тот же код тома, что у ядра. Имена файлов хоста обрабатывает переносимый драйвер */
#include "../system/os/fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "packed.h"

static unsigned char *image;
static unsigned size;
static Volume disk;

int fs_io(Volume *v, int op, unsigned sector, unsigned count, void *data) {
    if (sector>v->disk.value || count>v->disk.value-sector) return FS_IO;
    if (op==D2_DISK_READ) memcpy(data,image+sector*512,count*512);
    else {
        memcpy(image+sector*512,data,count*512);
        if ((sector+count)*512>size) size=(sector+count)*512;
    }
    return 0;
}

static int file_size(FILE *fp, unsigned limit) {
    if (!fp || fseek(fp,0,SEEK_END)) return FS_IO;
    long n=ftell(fp);
    if (n<0 || (unsigned long)n>limit || fseek(fp,0,SEEK_SET)) return FS_FULL;
    return (int)n;
}

static int put(char *name, const char *path) {
    for (char *p=name;*p;p++) {
        if (p==name || *p!='/') continue;
        *p=0;
        int dir=fs_find(&disk,0,name);
        if (dir==FS_MISSING) dir=fs_create(&disk,0,name,FS_DIR);
        *p='/';
        if (dir<0) return dir;
    }
    FILE *f=fopen(path,"rb");
    int n=file_size(f,disk.disk.value*512);
    if (n<0) return n;
    void *data=malloc(n+1);
    if (!data || fread(data,1,n,f)!=(unsigned)n || fclose(f)) return FS_IO;
    int id=fs_replace(&disk,0,name,data,n);
    free(data);
    return id;
}

static int process(int argc, char **argv) {
    if (argc<2) return FS_INVALID;
    int create=atoi(argv[1]);
    if (!strcmp(argv[1],"package")) {
        unsigned data=0;
        for (int i=2;i<argc;i+=3) {
            if (i+2>=argc || strcmp(argv[i],"put")) return FS_INVALID;
            FILE *src=fopen(argv[i+2],"rb");
            if (!src) return FS_IO;
            int n=file_size(src,PK_MAX);
            fclose(src);
            if (n<0) return n;
            data+=(n+511)/512;
            if (data>FS_LIMIT) return FS_FULL;
        }
        create=package_sectors(data);
    }
    FILE *f=create?NULL:fopen("disk.img","rb");
    unsigned sectors=create;
    if (!create) {
        int n=file_size(f,FS_LIMIT*512);
        if (n<512 || n%512) return FS_INVALID;
        size=n;
        int packed=expand_image(f,&size);
        if (packed<0) return packed;
        if (argc==4 && !strcmp(argv[2],"expand")) {
            fclose(f);
            return 0;
        }
        if (packed) {
            fclose(f);
            if (argc!=4 || (strcmp(argv[2],"ls") && strcmp(argv[2],"get") && strcmp(argv[2],"capacity"))) return FS_RO;
            f=fopen("out.bin","rb");
            if (!f) return FS_IO;
        }
        if (size<FS_CHUNK*3) return FS_INVALID;
        for (int i=1;i<=2;i++) {
            FsIndex table;
            if (fseek(f,i*FS_CHUNK,SEEK_SET) || fread(&table,FS_CHUNK,1,f)!=1) return FS_IO;
            sectors=fs_capacity(&table);
            if (sectors) break;
        }
        if (fseek(f,0,SEEK_SET)) return FS_IO;
    }
    if (sectors<=FS_FIRST || sectors>FS_LIMIT || size>sectors*512) return FS_INVALID;
    image=calloc(sectors,512);
    if (!image || (f && (fread(image,1,size,f)!=size || fclose(f)))) return FS_IO;
    d2_device d={0};
    d.value=sectors;
    d.caps=D2_DISK_WRITABLE|D2_DISK_READABLE;
    int err=create?fs_format(&disk,&d):fs_mount(&disk,&d);
    if (err) return err;
    for (int i=2;i+1<argc;i+=2) {
        char *op=argv[i], *path=argv[i+1];
        int id=fs_find(&disk,0,path);
        if (!strcmp(op,"compress")) return compress_image(image,size);
        if (!strcmp(op,"put") && i+2<argc) {
            err=put(path,argv[i+2]);
            i++;
        } else if (!strcmp(op,"mkdir")) err=fs_create(&disk,0,path,FS_DIR);
        else if (!strcmp(op,"capacity")) {
            printf("%u\n",sectors);
            return 0;
        } else if (!strcmp(op,"space")) {
            printf("%u %u %u\n",fs_free(&disk),fs_free_entries(&disk),FS_SLOTS-1);
            return 0;
        } else if (!strcmp(op,"ls")) {
            for (int j=1;j<FS_SLOTS;j++) {
                FsEntry *e=fs_entry(&disk,j);
                if (!e->type) continue;
                char full[FS_NAMES*FS_SLOTS];
                if (fs_path(&disk,j,full,sizeof(full))) return FS_INVALID;
                printf("%9u %c %s%s\n",e->size,e->flags?'*':' ',full,e->type==FS_DIR?"\\":"");
            }
            return 0;
        } else if (id<=0) return FS_MISSING;
        else if (!strcmp(op,"managed")) err=fs_protect(&disk,id,FS_MANAGED);
        else if (!strcmp(op,"tool")) err=fs_protect(&disk,id,FS_TOOL);
        else if (!strcmp(op,"boot")) err=fs_boot(&disk,id);
        else if (!strcmp(op,"rm")) err=fs_remove(&disk,id);
        else if (!strcmp(op,"get")) {
            unsigned bytes=fs_entry(&disk,id)->size;
            void *data=malloc(bytes+1);
            if (!data || fs_read(&disk,id,0,data,bytes)!=(int)bytes) return FS_IO;
            f=fopen("out.bin","wb");
            if (!f || fwrite(data,1,bytes,f)!=bytes || fclose(f)) return FS_IO;
            free(data);
            return 0;
        } else return FS_INVALID;
        if (err<0) return err;
    }
    if ((err=fs_mount(&disk,&d))) return err;
    f=fopen("disk.img","wb");
    return !f || fwrite(image,1,size,f)!=size || fclose(f)?FS_IO:0;
}

int main(int argc, char **argv) {
    int code=process(argc,argv);
    free(image);
    return code<0?-code:0;
}
