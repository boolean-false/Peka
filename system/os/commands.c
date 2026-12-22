/* Синтаксис команд общий для текстовой оболочки и терминала PekOS */
#include "version.h"
#include "system.h"
#include "commands.h"
#include <stdarg.h>
#include <ctype.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

static FILE *sink;
static int io_error,last,depth,echo_on=1,leave;

int shell_redirected(void) { return sink!=NULL; }

void shell_stream_output(const char *text,unsigned n) {
    if (!sink) shell_tty(D2_OUTPUT,text,PAPER);
    else if (!io_error && fwrite(text,1,n,sink)!=n) io_error=errno?-errno:FS_IO;
}

void output(const char *text,int color) {
    if (sink) shell_stream_output(text,strlen(text));
    else shell_tty(D2_OUTPUT,text,color);
}

void print(const char *fmt,...) {
    char text[1024];
    va_list ap;
    va_start(ap,fmt);
    vsnprintf(text,sizeof(text),fmt,ap);
    va_end(ap);
    output(text,PAPER);
}

void status(int err) {
    if (err>=0) return;
    shell_tty(D2_OUTPUT,problem(err),PINK);
    shell_tty(D2_OUTPUT,"\n",PAPER);
}

static int equal(const char *s,const char *t) { return !strcasecmp(s,t); }

static const char *alias(const char *name) {
    static const char *const pairs[][2]={
        {"ls","dir"},{"mkdir","md"},{"cp","copy"},{"mv","ren"},{"move","ren"},
        {"cat","type"},{"rm","del"},{"rmdir","rd"},{"clear","cls"},{"?","help"},
        {"chdir","cd"},{"erase","del"},{"date","time"},{"free","mem"}
    };
    for (unsigned i=0;i<sizeof(pairs)/sizeof(*pairs);i++)
        if (equal(name,pairs[i][0])) return pairs[i][1];
    return name;
}

static const char *const topics[][2]={
    {"dir","dir [путь]   Содержимое папки. Пример   dir C:/bin/*.d2"},
    {"cd","cd [папка]   Перейти в каталог. cd ..   На уровень выше"},
    {"pwd","pwd   Показать текущий путь. Выбор диска   A: C: S: T:"},
    {"md","md имя   Создать папку"},{"rd","rd имя   Удалить пустую папку"},
    {"copy","copy откуда куда   Пример   copy *.txt A:/"},
    {"ren","ren откуда куда   Переименовать или перенести на том же диске"},
    {"type","type файл   Вывести содержимое текстового файла"},
    {"del","del файл   Удалить файл без корзины. Маска требует подтверждения"},
    {"cls","cls   Очистить экран"},{"ver","ver   Версия системы"},
    {"set","set [имя[=значение]]   set name=Анна   echo %name%"},
    {"path","path [папки]   Пример   path C:/bin;C:/tools"},
    {"echo","echo текст   Вывод. Знаки > и >> заменяют и дополняют файл"},
    {"start","start имя [аргументы]   Запустить программу в фоне"},
    {"run","run имя [аргументы]   Запуск программы. Можно просто ввести имя"},
    {"bat","Файл .bat содержит команды. %1..%9, %*, if exist, if errorlevel,\ncall, goto, rem, exit /B. При загрузке читается C:/autoexec.bat"},
    {"call","call файл.bat [аргументы]   Запустить сценарий"},
    {"exit","exit   Выйти из оболочки. exit /B [код] завершает сценарий"},
    {"shutdown","shutdown или shutdown /s   Выключить ПК. shutdown /r   Перезагрузить"},
    {"reboot","reboot   Перезагрузить компьютер"},
    {"help","help имя   Описание команды или путь к программе"}
};

static int help(const char *name) {
    if (!*name) {
        output("Команды PekOS\n\n",WHITE);
        print("  Файлы    dir  cd  copy  ren  del  md  rd  type\n"
              "  Среда    set  path  echo  cls  pwd  ver  exit\n"
              "  Запуск   имя [аргументы]   start  call\n"
              "  Питание  shutdown  reboot\n"
              "  Также    ls   cp   mv   rm   cat   clear\n\n"
              "  help имя   Справка       help bat   Сценарии\n");
        return 0;
    }
    name=alias(name);
    for (unsigned i=0;i<sizeof(topics)/sizeof(*topics);i++)
        if (equal(topics[i][0],name)) { print("%s\n",topics[i][1]); return 0; }
    char path[LINE];
    if (shell_lookup(path,name)<0) return FS_MISSING;
    print("%s   Внешняя программа\nСправка утилиты   %s /?\n",path,name);
    return 0;
}

static int separator(char c) { return c=='/' || c=='\\' || c==':'; }

static const char *base(const char *path) {
    const char *s=path;
    while (*path) { if (separator(*path)) s=path+1; path++; }
    return s;
}

static int candidate(char *dest,const char *dir,const char *name) {
    int len=strlen(dir);
    const char *sep=len && !separator(dir[len-1])?"/":"";
    const char *ext[]={"",".D2",".BAT",".LUA"};
    int count=strchr(base(name),'.')?1:4;
    for (int i=0;i<count;i++) {
        if (snprintf(dest,LINE,"%s%s%s%s",dir,sep,name,ext[i])>=LINE) return FS_LONG;
        struct stat info;
        if (!stat(dest,&info) && !(info.st_mode&0040000)) return 0;
    }
    return FS_MISSING;
}

static const char *command_path(void) {
    const char *path=getenv("PATH");
    /* Системный диск обновляется отдельно от пользовательского autoexec.bat */
    if (path && !strcasecmp(path,"C:/bin;C:/apps")) return "C:/apps/dev/bin;C:/bin;C:/apps";
    return path;
}

static const char *next_path(const char *path,char *dir) {
    int n=0;
    while (*path && *path!=';') dir[n++]=*path++;
    dir[n]=0;
    return *path?path+1:path;
}

int shell_lookup(char *path,const char *name) {
    int err=candidate(path,"",name);
    if (!err || base(name)!=name) return err;
    const char *search=command_path();
    while (search && *search) {
        char dir[LINE];
        search=next_path(search,dir);
        if (*dir && !candidate(path,dir,name)) return 0;
    }
    return FS_MISSING;
}

typedef struct {
    const char *prefix;
    char common[LINE];
    int count;
} Matches;

static void match(Matches *m,const char *name) {
    if (strncasecmp(name,m->prefix,strlen(m->prefix))) return;
    if (!m->count) strcpy(m->common,name);
    else {
        int n=0;
        while (m->common[n] && tolower((unsigned char)m->common[n])==tolower((unsigned char)name[n])) n++;
        while (n && (m->common[n]&192)==128) n--;
        m->common[n]=0;
    }
    m->count++;
}

static void complete_dir(Matches *m,const char *dir,int programs) {
    d2_dirent e;
    int i=0;
    while ((i=d2_next(dir,i,&e))>0) {
        const char *ext=strrchr(e.name,'.');
        if (programs && (!ext || (!equal(ext,".d2") && !equal(ext,".bat") && !equal(ext,".lua")))) continue;
        char value[LINE];
        strcpy(value,e.name);
        if (e.type==FS_DIR) strcat(value,"/");
        match(m,value);
    }
}

int shell_complete(char *line,int cursor) {
    char text[LINE],dir[LINE];
    memcpy(text,line,cursor);
    text[cursor]=0;
    char *part=text;
    int quoted=0;
    for (char *p=text;*p;p++) {
        if (*p=='"') { quoted=!quoted; part=p+1; }
        if (!quoted && (*p==' ' || *p=='\t' || *p=='>')) part=p+1;
    }
    const char *name=base(part);
    int len=name-part;
    memcpy(dir,part,len);
    dir[len]=0;
    Matches m={.prefix=name};
    complete_dir(&m,*dir?dir:".",0);
    if (part==text && !len) {
        for (unsigned i=0;i<sizeof(topics)/sizeof(*topics);i++) match(&m,topics[i][0]);
        const char *search=command_path();
        while (search && *search) {
            search=next_path(search,dir);
            if (*dir) complete_dir(&m,dir,1);
        }
    }
    if (!m.count) return cursor;
    int start=name-text,n=strlen(m.common);
    if (n<(int)strlen(name) || start+n+strlen(line+cursor)>=LINE) return cursor;
    memmove(line+start+n,line+cursor,strlen(line+cursor)+1);
    memcpy(line+start,m.common,n);
    return start+n;
}

int shell_mask(const char *pattern,const char *s) {
    const char *star=NULL,*next=NULL;
    if (equal(pattern,"*.*")) return 1;
    while (*s) {
        if (*pattern=='*') { star=++pattern; next=s; }
        else if (*pattern=='?') {
            pattern++;
            do s++; while ((*s&192)==128);
        } else if (tolower((unsigned char)*s)==tolower((unsigned char)*pattern)) {
            s++; pattern++;
        } else if (star) {
            pattern=star;
            do next++; while ((*next&192)==128);
            s=next;
        } else return 0;
    }
    while (*pattern=='*') pattern++;
    return !*pattern;
}

static int directory(const char *path) {
    char dir[LINE];
    const char *pattern="*";
    if (strchr(path,'*') || strchr(path,'?')) {
        pattern=base(path);
        memcpy(dir,path,pattern-path);
        dir[pattern-path]=0;
        path=*dir?dir:".";
    }
    d2_dirent e;
    int count=0,folders=0;
    for (int type=FS_DIR;type>=FS_FILE;type--) {
        int cursor=0;
        while ((cursor=d2_next(path,cursor,&e))>0) {
            if (e.type!=(unsigned)type || !shell_mask(pattern,e.name)) continue;
            if (!count) print("\n");
            output(e.name,type==FS_DIR?SKY:PAPER);
            char size[48];
            if (type==FS_DIR) { folders++; strcpy(size,"Папка"); }
            else if (e.size<1024) snprintf(size,sizeof(size),"%u Б",e.size);
            else if (e.size<1048576) snprintf(size,sizeof(size),"%u КиБ",(e.size+1023)/1024);
            else snprintf(size,sizeof(size),"%u МиБ",(e.size+1048575)/1048576);
            int pad=31-(int)cells_in(e.name)-(int)cells_in(size);
            const char *spaces="                                ";
            output(spaces+32-(pad<2?2:pad),PAPER);
            output(size,GRAY);
            print("\n");
            if (!(++count%19) && shell_interactive()) {
                output("Нажмите клавишу для продолжения, Esc для выхода",YELLOW);
                int stop=shell_tty(D2_MORE,NULL,0)==27;
                print("\n");
                if (stop) return 0;
            }
        }
        if (cursor<0) return cursor;
    }
    char cwd[LINE];
    if (path[0] && path[1]==':') cwd[0]=path[0];
    else if (d2_getcwd(cwd,sizeof(cwd))) return 0;
    d2_drive d;
    if (!d2_disk_info(d2_drive_index(cwd[0]),&d)) {
        int n=(count%100>=11 && count%100<=14)?0:count%10;
        int form=n==1?0:n>=2 && n<=4?1:2;
        static const char *names[]={"файл","файла","файлов","объект","объекта","объектов"};
        unsigned kib=d.free_bytes/1024;
        print("\n%d %s     %u %s свободно     Свободных записей  %u\n\n",count,names[(folders?3:0)+form],
              kib>=1024?kib/1024:kib,kib>=1024?"МиБ":"КиБ",d.free_entries);
    }
    return 0;
}

static int single_file(const char *cmd,const char *src,const char *dst) {
    if (equal(cmd,"type")) {
        FILE *f=fopen(src,"r");
        if (!f) return -errno;
        char buf[1024+4];
        int last_char=0;
        for (;;) {
            if (d2_take_char(3)) { fclose(f); return -4; }
            int n=fread(buf,1,1024,f);
            if (!n) break;
            // Последняя буква может продолжаться в следующей порции
            if (n==1024 && (buf[n-1]&128)) {
                int start=n-1;
                while (start && (buf[start]&192)==128) start--;
                unsigned ch=(unsigned char)buf[start];
                int need=start+(ch>=240?4:ch>=224?3:ch>=192?2:1)-n;
                if (need>0) n+=fread(buf+n,1,need,f);
            }
            if (memchr(buf,0,n)) { print("Двоичный файл\n"); break; }
            buf[n]=0;
            last_char=buf[n-1];
            output(buf,PAPER);
        }
        int err=ferror(f);
        fclose(f);
        if (last_char && last_char!='\n' && !sink) print("\n");
        return err?FS_IO:0;
    }
    unsigned op=equal(cmd,"cd")?D2_CHDIR:equal(cmd,"md")?D2_MKDIR:
        equal(cmd,"copy")?D2_COPY:equal(cmd,"ren")?D2_RENAME:D2_UNLINK;
    char data[2*LINE];
    unsigned n=strlen(src)+1;
    memcpy(data,src,n);
    if (op==D2_COPY || op==D2_RENAME) {
        if (!*dst) return FS_INVALID;
        memcpy(data+n,dst,strlen(dst)+1);
        n+=strlen(dst)+1;
    }
    return d2_request(op,0,0,op==D2_UNLINK?(equal(cmd,"rd")?FS_DIR:FS_FILE):0,data,n,0);
}

static int file_command(const char *cmd,const char *src,const char *dst) {
    if (equal(cmd,"dir")) return directory(*src?src:".");
    if (!*src) return FS_INVALID;
    if (!strchr(src,'?') && !strchr(src,'*')) return single_file(cmd,src,dst);
    if (equal(cmd,"del")) {
        if (sink) return FS_INVALID;
        print("Удалить все файлы по маске %s?   Y / Esc\n",src);
        int c=shell_read(D2_ASK_KEY,"",NULL);
        if (!d2_yes(c)) return 0;
    } else if (equal(cmd,"copy")) {
        struct stat st;
        if (stat(dst,&st) || !(st.st_mode&0040000)) return FS_NOT_DIR;
    } else if (!equal(cmd,"type")) return FS_INVALID;
    const char *pattern=base(src);
    unsigned n=pattern-src;
    char dir[LINE],full[LINE];
    memcpy(dir,src,n);
    dir[n]=0;
    d2_dirent e;
    int i=0,found=0;
    while ((i=d2_next(*dir?dir:".",i,&e))>0) {
        if (e.type!=FS_FILE || !shell_mask(pattern,e.name)) continue;
        if (n+strlen(e.name)>=LINE) return FS_LONG;
        strcpy(full,dir);
        strcat(full,e.name);
        int err=single_file(cmd,full,dst);
        if (err) return err;
        found++;
    }
    return i<0?i:found?0:FS_MISSING;
}

static int environment(const char *s) {
    char text[LINE];
    if (*s) {
        strcpy(text,s);
        if (strchr(s,'=')) return d2_environment(text,D2_ENV_SET,0);
        int err=d2_environment(text,0,0);
        if (!err) print("%s=%s\n",s,text);
        return err;
    }
    for (int i=0;i<D2_ENV_MAX;i++) if (!d2_environment(text,D2_ENV_LIST,i)) print("%s\n",text);
    return 0;
}

static int launch(const char *name,const char *args,int background) {
    char path[LINE];
    int rc=shell_lookup(path,name);
    if (rc) {
        if (rc==FS_MISSING) {
            print("Не найдено   %s\nВведите HELP для списка команд\n",name);
            return 1;
        }
        return rc;
    }
    const char *ext=strrchr(path,'.');
    if (ext && equal(ext,".bat")) return background?FS_INVALID:shell_file(path,args);
    int code=shell_launch(path,args,background);
    if (background && code>0) {
        d2_job j;
        print("[%d]  %s\n",code,d2_job_info(code,&j)?name:j.name);
        return 0;
    }
    return code;
}

static int run(char *line,const char *cwd) {
    char *p=line;
    const char *cmd=alias(shell_token(&p));
    if (!*cmd || equal(cmd,"rem")) return 0;
    if (equal(cmd,"exit")) {
        if (depth && !strncasecmp(p,"/b",2)) return atoi(p+2);
        leave=1;
    } else if (equal(cmd,"shutdown") || equal(cmd,"reboot")) {
        if (shell_redirected() || (*p && !equal(p,"/r") && !equal(p,"/s"))) return FS_INVALID;
        return shell_power(equal(cmd,"reboot") || equal(p,"/r")?D2_RESTART:D2_POWER_OFF);
    } else if (equal(cmd,"help")) return help(p);
    else if (equal(cmd,"ver")) print(D2_OS_NAME "   D2IR   D2FS\n");
    else if (equal(cmd,"cls")) shell_tty(D2_CLEAR,NULL,0);
    else if (equal(cmd,"echo")) {
        if (depth && (equal(p,"off") || equal(p,"on"))) echo_on=equal(p,"on");
        else print("%s\n",p);
    } else if (equal(cmd,"set")) return environment(p);
    else if (equal(cmd,"path")) {
        if (!*p) return environment("PATH");
        for (char *s=p;*s;s++) if (*s=='\\') *s='/';
        char text[LINE];
        if (snprintf(text,LINE,"PATH=%s",p)>=LINE) return FS_LONG;
        return environment(text);
    } else if (equal(cmd,"pwd") || (equal(cmd,"cd") && !*p)) print("%s\n",cwd);
    else if (cmd[0] && cmd[1]==':' && !cmd[2] && d2_drive_index(*cmd)>=0) return file_command("cd",cmd,"");
    else if (equal(cmd,"cd..")) return file_command("cd","..","");
    else if (equal(cmd,"cd\\") || equal(cmd,"cd/")) return file_command("cd","/","");
    else if (equal(cmd,"dir") || equal(cmd,"cd") || equal(cmd,"md") || equal(cmd,"type") ||
             equal(cmd,"copy") || equal(cmd,"del") || equal(cmd,"ren") || equal(cmd,"rd")) {
        char *src=shell_token(&p),*dst=shell_token(&p);
        if (*p || (*dst && !equal(cmd,"copy") && !equal(cmd,"ren"))) return FS_INVALID;
        return file_command(cmd,src,dst);
    } else if (equal(cmd,"start") || equal(cmd,"run") || equal(cmd,"call")) {
        char *name=shell_token(&p);
        return *name?launch(name,p,equal(cmd,"start")):FS_INVALID;
    } else return launch(cmd,p,0);
    return 0;
}

static int redirect(char *line,const char *cwd) {
    int quote=0;
    char *p=line;
    while (*p) {
        if (*p=='"') quote=!quote;
        if (!quote && *p=='>') break;
        p++;
    }
    if (quote) return FS_INVALID;
    if (!*p) return run(line,cwd);
    *p++=0;
    int append=*p=='>';
    if (append) p++;
    char *name=shell_token(&p);
    if (*p || !*name || !*shell_skip(line)) return FS_INVALID;
    int end=strlen(line);
    while (end && isspace((unsigned char)line[end-1])) line[--end]=0;
    FILE *old=sink;
    int previous=io_error;
    sink=fopen(name,append?"a":"w");
    if (!sink) { sink=old; return -errno; }
    io_error=0;
    int code=run(line,cwd);
    if (fclose(sink) && !io_error) io_error=errno?-errno:FS_IO;
    if (io_error) code=io_error;
    io_error=previous;
    sink=old;
    return code;
}

static int expand(char *dest,const char *line,const char *args,const char **params) {
    unsigned used=0;
    while (*line) {
        const char *value=NULL;
        char number[16];
        if (*line=='%') {
            if (line[1]=='%') line++;
            else if (params && isdigit((unsigned char)line[1])) {
                value=params[line[1]-'0'];
                line+=2;
            } else if (params && line[1]=='*') { value=args; line+=2; }
            else {
                const char *end=strchr(line+1,'%');
                if (end) {
                    char key[LINE];
                    unsigned n=end-line-1;
                    memcpy(key,line+1,n);
                    key[n]=0;
                    if (equal(key,"ERRORLEVEL")) {
                        snprintf(number,sizeof(number),"%d",last);
                        value=number;
                    } else value=getenv(key);
                    if (!value) value="";
                    line=end+1;
                }
            }
        }
        if (value) {
            unsigned n=strlen(value);
            if (n+used>=LINE) return FS_LONG;
            memcpy(dest+used,value,n);
            used+=n;
        } else {
            if (used+1>=LINE) return FS_LONG;
            dest[used++]=*line++;
        }
    }
    dest[used]=0;
    return 0;
}

static int starts(const char *s,const char *word) {
    int n=strlen(word);
    return !strncasecmp(s,word,n) && (!s[n] || s[n]==' ' || s[n]=='\t');
}

static int condition(char **rest) {
    char *p=*rest;
    int invert=starts(p,"not");
    if (invert) p=shell_skip(p+3);
    int yes;
    if (starts(p,"exist")) {
        p+=5;
        yes=!access(shell_token(&p),F_OK);
    } else if (starts(p,"errorlevel")) {
        p+=10;
        char *n=shell_token(&p);
        if (!isdigit((unsigned char)*n)) return FS_INVALID;
        yes=last>=atoi(n);
    } else {
        char *eq=strstr(p,"==");
        if (!eq) return FS_INVALID;
        *eq=0;
        char *lhs=shell_token(&p);
        p=eq+2;
        char *rhs=shell_token(&p);
        yes=!strcmp(lhs,rhs);
    }
    *rest=p;
    return *p?(yes!=invert):FS_INVALID;
}

static int read_command(FILE *f,char *text) {
    if (!fgets(text,LINE,f)) return ferror(f)?FS_IO:0;
    int n=strlen(text);
    if (n==LINE-1 && text[n-1]!='\n' && !feof(f)) return FS_LONG;
    while (n && (text[n-1]=='\r' || text[n-1]=='\n')) text[--n]=0;
    return 1;
}

int shell_file(const char *path,const char *args) {
    if (depth>=6) return -40;
    FILE *f=fopen(path,"r");
    if (!f) return -errno;
    char input[LINE],line[LINE],cwd[LINE],raw[LINE],cache[BUFSIZ];
    setbuf(f,cache);
    strcpy(raw,args);
    char *rest=raw;
    const char *params[10]={path};
    for (int i=1;i<=9;i++) params[i]=shell_token(&rest);
    int saved_echo=echo_on,code=0,limit=4096,number=0;
    depth++;
    while (!leave) {
        int ok=read_command(f,input);
        if (ok<=0) { if (ok<0) code=ok; break; }
        number++;
        if (!limit--) { code=-40; break; }
        if (d2_take_char(3)) { code=-4; break; }
        char *s=shell_skip(input);
        if (!*s || *s==':' || starts(s,"rem")) continue;
        int quiet=*s=='@';
        if (quiet) s=shell_skip(s+1);
        int err=expand(line,s,args,params);
        if (err) { code=err; break; }
        s=shell_skip(line);
        if (starts(s,"if")) {
            s=shell_skip(s+2);
            int match=condition(&s);
            if (match<0) { code=match; break; }
            if (!match) continue;
        }
        if (starts(s,"goto")) {
            char *label=shell_skip(s+4);
            if (equal(label,":eof")) break;
            rewind(f);
            number=0;
            int found=0;
            while ((ok=read_command(f,input))>0) {
                number++;
                char *t=shell_skip(input);
                if (*t==':' && equal(t+1,label)) { found=1; break; }
            }
            if (!found) { code=ok<0?ok:FS_MISSING; break; }
            continue;
        }
        if (starts(s,"exit") && starts(shell_skip(s+4),"/b")) {
            char *value=shell_skip(shell_skip(s+4)+2);
            code=*value?atoi(value):last;
            break;
        }
        if (d2_getcwd(cwd,LINE)) strcpy(cwd,"?");
        if (!quiet && echo_on) print("%s>%s\n",cwd,s);
        code=redirect(s,cwd);
        last=code<0?1:code;
        if (code<0) {
            if (code==-4 || code==-40) break;
            print("%s  строка %d   %s\n",path,number,problem(code));
            code=1;
        }
    }
    depth--;
    echo_on=saved_echo;
    fclose(f);
    return code;
}

int shell_command(char *line,const char *cwd) {
    char text[LINE];
    leave=0;
    int rc=expand(text,line,"",NULL);
    if (!rc) rc=redirect(text,cwd);
    status(rc);
    last=rc<0?1:rc;
    return !leave;
}
