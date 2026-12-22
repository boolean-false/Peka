/* Соберите в консоли и впишите C:/ex/menu.d2 в последнюю строку autoexec.bat */
#include <pek_app.h>

int main(void) {
    for (;;) {
        puts("\n  1  Гайд     2  Демо     3  Рабочий стол     0  В консоль");
        char input[256]="  Выбор";
        int n=d2_request(D2_TTY,D2_PROMPT,0,0,input,strlen(input)+1,sizeof(input));
        if (n<0 || !strcmp(input,"0")) return 0;
        if (n!=1 || *input<'1' || *input>'3') continue;
        int code;
        if (*input=='3') code=d2_exec("C:/bin/desk.d2","",0);
        else code=pek_window_session(*input=='1'?"C:/apps/guide/guide.d2":"C:/apps/demo/demo.d2","");
        if (code<0) printf("Не удалось открыть программу   %d\n",code);
    }
}
