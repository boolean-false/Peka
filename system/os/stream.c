/* Оболочка принимает вывод порциями и отвечает на запросы ввода до завершения процесса */
#include "system.h"
#include "commands.h"

int shell_stream(const char *name,const char *args) {
    char *buf=malloc(D2_CALL_MAX+1);
    if (!buf) return -12;
    int event=d2_run(name,args,D2_STREAM,buf,D2_CALL_MAX);
    for (;;) {
        int result=0;
        unsigned n=0;
        if (event==D2_ENDED) {
            memcpy(&event,buf,sizeof(event));
            break;
        }
        if (event>0) {
            buf[event]=0;
            shell_stream_output(buf,event);
        } else if (event==D2_ASK_KEY || event==D2_ASK_LINE || event==D2_STDIN) {
            char line[LINE+1]={0};
            int k=shell_read(event,event==D2_ASK_LINE?buf:"",line);
            if (event==D2_ASK_KEY) result=k;
            else if (event==D2_STDIN) {
                if (k>=0) { n=strlen(line); line[n++]='\n'; }
            } else {
                if (k<0) result=k;
                n=strlen(line)+1;
            }
            memcpy(buf,line,n);
        } else break;
        event=d2_request(D2_ANSWER,result,0,0,buf,n,D2_CALL_MAX);
    }
    free(buf);
    return event;
}
