/* Аргументы и стандартный вывод через системные вызовы PekOS */
#include <d2_os.h>

int main(void) {
    enum { PREFIX=sizeof("Привет, ")-1 };
    char line[PREFIX+256+2]="Привет, ";
    int n=d2_arguments(line+PREFIX,256);
    if (n<0) return 1;
    if (!n) {
        char name[]="Peka";
        while (name[n]) { line[PREFIX+n]=name[n]; n++; }
    }
    n+=PREFIX;
    line[n++]='!';
    line[n++]='\n';
    return d2_request(D2_WRITE,1,0,0,line,n,0)==n?0:1;
}
