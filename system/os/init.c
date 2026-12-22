/* Системная дискета открывает установщик. На HDD запуском программ ведает SHELL */
#include <d2_os.h>
#include <stdio.h>

int main(void) {
    int boot=d2_request(D2_BOOT_DRIVE,0,0,0,NULL,0,0);
    int installed=!boot && d2_exec("A:/SETUP.D2","",0)==1;
    if (installed) {
        d2_request(D2_CHDIR,0,0,0,"C:/",4,0);
        char path[]="PATH=C:/APPS/DEV/BIN;C:/BIN;C:/APPS";
        char home[]="HOME=C:/HOME";
        d2_environment(path,D2_ENV_SET,0);
        d2_environment(home,D2_ENV_SET,0);
    }
    const char *shell=boot||installed?"C:/BIN/SHELL.D2":"A:/BIN/SHELL.D2";
    if (d2_exec(shell,boot?"/AUTO":"",0)<0) {
        puts("SYS/INIT   SHELL.D2");
        d2_request(D2_TTY,D2_MORE,0,0,NULL,0,0);
        return 1;
    }
    return 0;
}
