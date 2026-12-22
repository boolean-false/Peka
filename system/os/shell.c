/* Текстовый терминал и оболочка разделены границей системного вызова */
#include "system.h"
#include "commands.h"
#include "version.h"
#include <d2_app.h>
#include <pek_app.h>

int shell_tty(unsigned op,const char *s,int color) {
    return d2_request(D2_TTY,op,0,color,s,s?strlen(s)+1:0,0);
}

int shell_interactive(void) { return !shell_redirected(); }

int shell_power(int action) {
    return d2_request(D2_POWER,action,0,0,NULL,0,0);
}

int shell_launch(const char *name,const char *args,int background) {
    d2_app info;
    if (d2_app_info(name,&info) && info.kind==D2_WINDOW) {
        if (background || shell_redirected()) return FS_INVALID;
        return pek_window_session(name,args);
    }
    if (background) return d2_exec(name,args,1);
    if (shell_redirected()) return shell_stream(name,args);
    return d2_run(name,args,D2_COMMAND,NULL,0);
}

int shell_read(int event,const char *prefix,char *line) {
    if (event==D2_ASK_KEY) return shell_tty(D2_MORE,NULL,0);
    strcpy(line,prefix);
    return d2_request(D2_TTY,D2_PROMPT,0,0,line,strlen(line)+1,LINE);
}

static int read_line(char *line,const char *cwd) {
    char data[2*LINE];
    int cursor=0;
    *line=0;
    for (;;) {
        int n=snprintf(data,LINE,"%s>",strlen(cwd)>54?"...":cwd)+1;
        strcpy(data+n,line);
        int result=d2_request(D2_TTY,D2_EDIT_LINE,cursor,0,data,n+strlen(line)+1,LINE);
        if (result<0) return result;
        strcpy(line,data);
        if (result<D2_COMPLETE || result==D2_POWER_PRESSED) return result;
        cursor=shell_complete(line,result-D2_COMPLETE);
    }
}

int main(void) {
    shell_tty(D2_TITLE,"",0);
    output("PekOS",PAPER);
    output("  " PEK_VERSION "\n\n",GRAY);
    char args[LINE];
    if (d2_arguments(args,sizeof(args))>0 && !strcasecmp(args,"/AUTO")) {
        if (d2_key_down(D2_SCAN_LEFT_SHIFT) || d2_key_down(D2_SCAN_RIGHT_SHIFT)) output("  Shift   AUTOEXEC.BAT пропущен\n",GRAY);
        else {
            int rc=shell_file("C:/AUTOEXEC.BAT","");
            if (rc!=FS_MISSING) status(rc);
        }
    }
    for (;;) {
        char line[LINE],cwd[LINE];
        if (d2_getcwd(cwd,LINE)) strcpy(cwd,"?");
        int n=read_line(line,cwd);
        if (n==D2_POWER_PRESSED) { status(shell_power(D2_POWER_OFF)); continue; }
        if (n<0) return 1;
        if (n && !shell_command(line,cwd)) return 0;
    }
}
