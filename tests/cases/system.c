/* Проверка ABI на живом томе D2FS, включая переход через границу почтового ящика */
#include <d2_os.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(test) do { if (!(test)) return __LINE__; } while (0)
static unsigned char data[33777],readback[33777];

int main(void) {
    char arg[80];
    CHECK(d2_arguments(arg,sizeof(arg))>0);
    if (!strcmp(arg,"ansi")) {
        /* Прогноз как у wttr.in. Границы записей режут и цвет, и UTF-8 */
        static const char *parts[]={
            "Погода   Лондон\n\n  \033[38;5;22","6m _`/\"\"\033[38;5;250m.-.    \033[0m Небольшой дождь\n",
            "  \033[38;5;226m  ,\\_\033[38;5;250m(   ).  \033[0m \033[38;5;047m+7\033[0m(\033[38;5;048m4\033[0m) °C\n",
            "  \033[38;5;226m   /\033[38;5;250m(___(__) \033[0m \033[1m\xe2","\x86","\x98\033[0m \033[38;5;220m17\033[0m км/ч\n",
            "  \033[38;5;111m     ‘ ‘ ‘ ‘ \033[0m 10 км\n  \033[38;5;111m    ‘ ‘ ‘ ‘  \033[0m 0.0 мм\n\n",
            "┌───────────────┐\n│\033[38;2;130;215;193m東京\033[0m\t🙂 е\xcc\x81 ☀  │\n└───────────────┘\n",
            "0%\r\033[48;2;27;60;70m100%\033[0m\033]0;hidden\007\n"
        };
        for (unsigned i=0;i<sizeof(parts)/sizeof(*parts);i++) {
            int n=strlen(parts[i]);
            CHECK(write(1,parts[i],n)==n);
        }
        return 0;
    }
    if (!strcmp(arg,"trap")) __builtin_trap();
    if (!strcmp(arg,"rewrite")) {
        for (int i=0;i<2;i++) {
            FILE *out=fopen("edit.txt","w");
            CHECK(out && fwrite(i?"ccc":"bbb",1,3,out)==3 && !fclose(out));
        }
        return 0;
    }
    if (!strcmp(arg,"fault")) {
        FILE *f=fopen("save.txt","w");
        CHECK(f && fwrite("unfinished",1,10,f)==10);
        __builtin_trap();
    }
    if (!strcmp(arg,"hold")) {
        FILE *f=fopen("A:/lock.txt","w");
        CHECK(f && fwrite("lock",1,4,f)==4);
        d2_sleep_ms(20000);
        return fclose(f);
    }
    if (!strcmp(arg,"reply")) {
        int n;
        while (!(n=d2_receive(0,data,sizeof(data)))) d2_sleep_ms(10);
        CHECK(n==4 && !memcmp(data,"ping",4));
        CHECK(!d2_post(0,"pong",4));
        d2_sleep_ms(20000);
        return 0;
    }
    if (!strcmp(arg,"wide")) {
        memset(data,'x',sizeof(data));
        for (unsigned i=63;i<sizeof(data);i+=64) data[i]='\n';
        CHECK(fwrite(data,1,sizeof(data),stdout)==sizeof(data));
        puts("\nEND-OF-STREAM");
        return 0;
    }
    if (!strcmp(arg,"stdout")) { puts("captured"); return 0; }
    CHECK(!strcmp(arg,"-a -bc"));
    CHECK(d2_post(0,".",1)==-2);
    int linked=d2_start_linked("probe","reply");
    CHECK(linked>0);
    CHECK(d2_post(linked,data,D2_CALL_MAX+1)==-22);
    CHECK(!d2_post(linked,"ping",4));
    int n;
    for (int i=0;i<100 && !(n=d2_receive(linked,data,1));i++) d2_sleep_ms(2);
    CHECK(n==-36 && d2_receive(linked,data,4)==4 && !memcmp(data,"pong",4));
    CHECK(!d2_request(D2_STOP,linked,0,0,NULL,0,0));
    CHECK(d2_receive(linked,data,4)==-2);
    CHECK(!d2_run("probe","stdout",0,arg,sizeof(arg)) && !strcmp(arg,"captured\n"));
    CHECK(!d2_run("probe","stdout",0,arg,4) && !strcmp(arg,"cap"));
    CHECK(d2_run("absent","",0,arg,4)==-2 && !arg[0]);
    CHECK(d2_run("probe","trap",0,arg,sizeof(arg))==D2_FAULT_TRAP && !arg[0]);
    CHECK(d2_sys(D2_DEVICE_REQUEST,0)==-1 && d2_sys(D2_BOOT,0)==-1);
    CHECK(d2_request(D2_FORMAT,0,0,0,NULL,0,0)==-13);
    CHECK(d2_request(D2_IMPORT,0,0,2,NULL,0,0)==-13);
    CHECK(d2_request(D2_WRITE,0,0,0,data,D2_CALL_MAX+1,0)==-22);
    CHECK(d2_request(D2_READ,99,0,0,data,0,100)==-9);
    d2_drive before,after;
    CHECK(!d2_disk_info(1,&before) && before.free_entries>511);
    strcpy(arg,"edit.txt");
    CHECK(d2_request(D2_DOCUMENT,0,0,0,arg,9,sizeof(arg))==-2);
    CHECK(!d2_request(D2_SAVE,0,0,0,"aaa",3,0));
    CHECK(!d2_run("probe","rewrite",0,NULL,0));
    CHECK(d2_request(D2_SAVE,0,0,0,"bad",3,0)==-16);
    strcpy(arg,"edit.txt");
    CHECK(d2_request(D2_DOCUMENT,0,0,0,arg,9,sizeof(arg))==3 && !memcmp(arg,"ccc",3));
    CHECK(!mkdir("test",0777) && !access("TEST",F_OK));
    CHECK(!d2_disk_info(1,&after) && before.free_entries==after.free_entries+2);
    CHECK(!d2_request(D2_SAVE,0,0,0,"ddd",3,0) && !remove("edit.txt"));
    for (unsigned i=0;i<sizeof(data);i++) data[i]=(i*73+2)%251;
    FILE *f=fopen("test/run.bin","w+b");
    CHECK(f);
    char cache[BUFSIZ];
    setbuf(f,cache);
    CHECK(fwrite(data,1,sizeof(data),f)==sizeof(data));
    CHECK(!fseek(f,0,SEEK_SET) && fread(readback,1,sizeof(data),f)==sizeof(data));
    CHECK(!memcmp(data,readback,sizeof(data)) && !fflush(f));
    CHECK(!fseek(f,-5,SEEK_END) && fwrite("XYZ",1,3,f)==3);
    CHECK(!fclose(f));
    struct stat s;
    CHECK(!stat("test/run.bin",&s) && s.st_size==sizeof(data));
    f=fopen("test/run.bin","rb");
    CHECK(f);
    setbuf(f,cache);
    CHECK(fgetc(f)==data[0] && ftell(f)==1 && !fseek(f,BUFSIZ+9,SEEK_SET));
    CHECK(fgetc(f)==data[BUFSIZ+9] && !fseek(f,-1,SEEK_CUR) && fgetc(f)==data[BUFSIZ+9]);
    CHECK(fread(readback,1,7,f)==7 && !memcmp(readback,data+BUFSIZ+10,7) && !fclose(f));
    CHECK(!rename("test/run.bin","test/out.bin") && access("test/run.bin",F_OK)==-1);
    int fd=open("test/out.bin",O_RDWR|O_APPEND);
    CHECK(fd>=3 && write(fd,"+",1)==1 && !fstat(fd,&s) && s.st_size==sizeof(data)+1);
    CHECK(lseek(fd,-6,SEEK_END)==sizeof(data)-5 && read(fd,readback,10)==6);
    CHECK(!memcmp(readback,"XYZ",3) && readback[5]=='+');
    CHECK(unlink("test/out.bin")==-1 && errno==EBUSY);
    CHECK(!close(fd) && !remove("test/out.bin") && !remove("test"));
    CHECK(open("C:/sys/kernel.d2",O_WRONLY)==-1 && errno==EACCES);
    CHECK(open("A:/probe.d2",O_RDWR)==-1 && errno==EACCES);
    f=fopen("scan.txt","w+");
    CHECK(f && fprintf(f,"alpha 31\nbeta 44\n")>0 && !fseek(f,0,SEEK_SET));
    int value=0;
    CHECK(fscanf(f,"%79s %d",arg,&value)==2 && value==31);
    CHECK(fscanf(f,"%79s %d",arg,&value)==2 && !strcmp(arg,"beta") && value==44);
    CHECK(fgetc(f)=='\n' && fgetc(f)==EOF && feof(f));
    rewind(f);
    CHECK(fread(arg,1,5,f)==5 && !memcmp(arg,"alpha",5));
    CHECK(!fclose(f) && !remove("scan.txt"));
    f=fopen("save.txt","w");
    CHECK(f && fwrite("original",1,8,f)==8 && !fclose(f));
    puts("D2FS ABI OK");
    return 0;
}
