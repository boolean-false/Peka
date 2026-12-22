/* Сценарий работает на D2IR и обращается только к шине ПК */
#include "../../system/os/fs.h"
#include <string.h>

static Volume disk, copy, draft;
static unsigned char pattern[40000], data[40000];
#define CHECK(test) do { if (!(test)) return __LINE__; } while (0)

int main(void) {
    d2_device hdd={0}, fdd={0}, d;
    for (int i=0;!d2_device_at(i,&d);i++) {
        if (d.kind==D2_DEV_HDD) hdd=d;
        if (d.kind==D2_DEV_FDD) fdd=d;
    }
    CHECK(fs_mount(&disk,&hdd)==FS_INVALID);
    CHECK(fs_format(&disk,&hdd)==0 && !fs_mount(&disk,&hdd));
    CHECK(fs_format(&copy,&fdd)==0);
    int dir=fs_create(&disk,0,"Data",FS_DIR);
    int child=fs_create(&disk,dir,"SUB",FS_DIR);
    CHECK(dir>0 && child>0 && fs_find(&disk,child,"..")==dir);
    CHECK(fs_create(&disk,dir,"sub",FS_DIR)==FS_EXISTS);
    CHECK(fs_remove(&disk,dir)==FS_NOT_EMPTY);
    CHECK(fs_rename(&disk,dir,child,"loop")==FS_INVALID);
    CHECK(fs_create(&disk,0,"../.",FS_FILE)==FS_INVALID);
    CHECK(!fs_rename(&disk,child,0,"data/b"));
    char path[8];
    CHECK(fs_path(&disk,child,path,7)==FS_LONG);
    CHECK(!fs_path(&disk,child,path,8) && !strcmp(path,"/Data/b"));
    CHECK(fs_find(&disk,0,"/DATA//b/./..")==dir);
    for (int i=0;i<40000;i++) pattern[i]=(i*73+1)%251;
    int id=fs_replace(&disk,child,"Файл.bin",pattern,40000);
    CHECK(id>0 && fs_find(&disk,0,"Data/B/Файл.BIN")==id);
    CHECK(fs_read(&disk,id,503,data,20145)==20145 && !memcmp(data,pattern+503,20145));
    CHECK(fs_write(&disk,id,511,"ABCD",4)==4);
    memcpy(pattern+511,"ABCD",4);
    for (int i=0;i<16;i++) {
        CHECK(fs_write(&disk,id,i*1024,"Q",1)==1);
        pattern[i*1024]='Q';
    }
    CHECK(fs_write(&disk,id,40100,"END",3)==3 && !fs_mount(&disk,&hdd));
    CHECK(fs_read(&disk,id,0,data,40000)==40000 && !memcmp(data,pattern,40000));
    CHECK(fs_read(&disk,id,40000,data,40000)==103 && !memcmp(data+100,"END",3));
    for (int i=0;i<100;i++) CHECK(!data[i]);
    CHECK(fs_write(&disk,id,0xffffffff,"x",1)==FS_FULL);
    int second=fs_copy(&disk,id,&copy,0,"backup");
    CHECK(second>0 && !fs_mount(&copy,&fdd));
    CHECK(fs_read(&copy,second,0,data,40000)==40000 && !memcmp(data,pattern,40000));
    CHECK(fs_copy(&disk,id,&disk,dir,"new")>0);
    CHECK(!fs_remove(&disk,id) && !fs_remove(&disk,child));
    CHECK(fs_free(&disk)==(hdd.value-96-79)*512);
    CHECK(fs_replace(&disk,0,"version","old",3)>0);
    for (int i=0;i<2;i++) {
        d2_putc('A'+i);
        CHECK(fs_replace(&disk,0,"version",pattern,40000)==FS_IO);
        d2_putc('.');
        CHECK(!fs_mount(&disk,&hdd));
        int ver=fs_find(&disk,0,"version");
        CHECK(ver>0 && fs_read(&disk,ver,0,data,10)==3 && !memcmp(data,"old",3));
    }
    CHECK(fs_replace(&disk,0,"version","next",4)>0);
    d2_putc('C');
    CHECK(!fs_mount(&disk,&hdd));
    int ver=fs_find(&disk,0,"version");
    CHECK(fs_read(&disk,ver,0,data,10)==3 && !memcmp(data,"old",3));
    d2_putc('D');
    CHECK(fs_read(&copy,second,0,data,1)==FS_CHANGED && !copy.online);
    /* Рост каталога до второй страницы, два коммита и отказ перед публикацией */
    fs_begin(&draft,&disk);
    char file[]="extra-000";
    for (unsigned i=0;i<140;i++) {
        file[6]='0'+i/100;
        file[7]='0'+(i/10)%10;
        file[8]='0'+i%10;
        CHECK(fs_create(&draft,0,file,FS_FILE)>0);
    }
    CHECK(!fs_commit(&disk,&draft,0) && !fs_mount(&disk,&hdd));
    CHECK(fs_find(&disk,0,file)>127 && fs_slots(&disk)==256);
    int last=fs_replace(&disk,0,file,"old",3);
    CHECK(last>127);
    d2_putc('E');
    CHECK(fs_replace(&disk,0,file,"bad",3)==FS_IO);
    d2_putc('.');
    CHECK(!fs_mount(&disk,&hdd) && fs_read(&disk,last,0,data,3)==3 && !memcmp(data,"old",3));
    CHECK(fs_replace(&disk,0,file,"new",3)==last);
    d2_putc('F');
    CHECK(!fs_mount(&disk,&hdd) && fs_read(&disk,last,0,data,3)==3 && !memcmp(data,"old",3));
    /* Временный файл и цель на разных страницах. Потеря записи корня
       должна оставить оба файла доступными под прежними именами */
    d2_putc('.');
    CHECK(ver>0 && ver<128 && fs_replace(&disk,0,file,"done",4)==last);
    CHECK(fs_publish_file(&disk,last,last)==FS_INVALID);
    CHECK(fs_publish_file(&disk,last,dir)==FS_INVALID);
    d2_putc('E');
    CHECK(fs_publish_file(&disk,last,ver)==FS_IO);
    d2_putc('.');
    CHECK(fs_find(&disk,0,file)==last && fs_find(&disk,0,"version")==ver);
    CHECK(!fs_mount(&disk,&hdd) && fs_read(&disk,last,0,data,4)==4 && !memcmp(data,"done",4));
    CHECK(fs_read(&disk,ver,0,data,4)==3 && !memcmp(data,"old",3));
    CHECK(!fs_publish_file(&disk,last,ver) && !fs_mount(&disk,&hdd));
    CHECK(fs_find(&disk,0,file)==FS_MISSING && fs_find(&disk,0,"version")==ver);
    CHECK(fs_read(&disk,ver,0,data,4)==4 && !memcmp(data,"done",4));
    /* В конце таблицы свободные байты ещё есть, свободных имён уже нет */
    fs_begin(&draft,&disk);
    unsigned n=fs_free_entries(&draft);
    CHECK(n>800 && n<1000);
    for (unsigned i=0;i<n;i++) {
        char name[]="000";
        name[0]+=i%10;
        name[1]+=(i/10)%10;
        name[2]+=i/100;
        CHECK(fs_create(&draft,0,name,FS_FILE)>0);
    }
    CHECK(!fs_commit(&disk,&draft,0) && !fs_mount(&disk,&hdd));
    CHECK(fs_slots(&disk)==1024 && !fs_free_entries(&disk) && fs_free(&disk)>0);
    CHECK(fs_create(&disk,0,"full",FS_FILE)==FS_CATALOG);
    CHECK(!fs_remove(&disk,1023) && fs_free_entries(&disk)==1);
    CHECK(fs_create(&disk,0,"last",FS_FILE)==1023);
    return 0;
}
