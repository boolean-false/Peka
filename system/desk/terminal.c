/* Строка ввода своя, разбор и исполнение команд общие с BIN/SHELL.D2 */
#include "ui.h"
#include "../os/commands.h"
#include "../os/tty.h"
#include <d2_build.h>

enum { SAVED=96, MARKS=SAVED+1, HISTORY=12, CAPACITY=5120, VISIBLE=256 };
static Terminal tty;
static d2_cell current[MAX_W/8],archive[CAPACITY];
static int start[MARKS],tail;
static struct Span { int pos,len; } lines[VISIBLE];
static int columns,count;
static char history[HISTORY][LINE],cwd[LINE];
static int first,row,skip,total,recall;
static Field command;
static int reading,running;
static unsigned displayed;

static int rows(Window *v) { return (v->h-52)/16; }

/* Метка только на настоящем переводе строки. Ширина окна не меняет объём истории */
static d2_cell *advance(int soft) {
    int n=tty.end,offset=tail%CAPACITY;
    int part=min(n,CAPACITY-offset);
    memcpy(archive+offset,current,part*sizeof(*current));
    if (n>part) memcpy(archive,current+part,(n-part)*sizeof(*current));
    tail+=n;
    if (!soft) {
        if (row-first==SAVED) first++;
        start[++row%MARKS]=tail;
    }
    if (tail-start[first%MARKS]>CAPACITY) {
        while (first<row && tail-start[(first+1)%MARKS]>=CAPACITY) first++;
        int pos=tail-CAPACITY;
        if (archive[pos%CAPACITY].symbol&D2_TRAIL) pos++;
        start[first%MARKS]=pos;
    }
    if (tail>=2*CAPACITY) {
        tail-=CAPACITY;
        for (int i=first;i<=row;i++) start[i%MARKS]-=CAPACITY;
    }
    columns=0;
    memset(current,0,sizeof(current));
    return current;
}

/* Обновляем только границы строк, без повторного разбора UTF-8 и потери цвета */
static void reflow(int width) {
    if (columns==width) return;
    columns=width;
    count=0;
    for (int i=first;i<=row;i++) {
        int begin=start[i%MARKS],pos=begin%CAPACITY;
        int len=(i==row?tail:start[(i+1)%MARKS])-begin;
        if (i==row && !len) break;
        do {
            int n=min(len,width);
            if (n>1 && n<len && (archive[(pos+n)%CAPACITY].symbol&D2_TRAIL)) n--;
            lines[count%VISIBLE]=(struct Span){pos,n};
            count++;
            pos=(pos+n)%CAPACITY;
            len-=n;
        } while (len);
    }
}

static void newline(void) { term_next(&tty); }

static void clear_buffer(int width) {
    row=first=skip=tail=start[0]=columns=count=0;
    memset(current,0,sizeof(current));
    term_begin(&tty,width,current,advance);
}

static void append(const char *s,int color) {
    term_write(&tty,s,strlen(s),color,NIGHT);
}

int shell_tty(unsigned op,const char *s,int color) {
    if (op==D2_CLEAR) {
        clear_buffer(tty.width);
    } else if (op==D2_OUTPUT) {
        int opened=running==1;
        if (opened) {
            if (!open_window(TERM)) return FS_BUSY;
            skip=0;
            running=2;
        }
        append(s,color==PINK?24:color==SKY?44:color==GRAY?TERM_SOFT:color==YELLOW?19:TERM_INK);
        if (running && (opened || ((d2_millis()-displayed)&0x7fffffffu)>=70)) {
            displayed=d2_millis();
            refresh_desktop();
        }
    }
    return 0;
}

int shell_interactive(void) { return 0; }

int execute(const char *name,const char *args,int background,int term) {
    const char *file=leaf(name);
    if (!strcasecmp(file,"DESK") || !strcasecmp(file,"DESK.D2")) {
        if (term) append("Рабочий стол уже открыт\n",19);
        else message("Рабочий стол уже открыт");
        return 0;
    }
    d2_app info;
    if (d2_app_info(name,&info) && info.kind==D2_WINDOW) {
        int rc=start_app(name,args,app_icon(info.icon));
        if (rc<0 && !term) error_box(rc);
        return rc;
    }
    if (background) return d2_exec(name,args,1);
    d2_input_mode(D2_INPUT_ESCAPE);
    running=1;
    displayed=d2_millis();
    int rc=shell_stream(name,args);
    term_reset(&tty);
    running=0;
    desktop_input();
    folder_changed();
    if (rc<0) {
        if (!term) error_box(rc);
        return rc;
    }
    if (tty.end) newline();
    if (rc>0 && !shell_redirected()) {
        if (!term) open_window(TERM);
        print("Код завершения   %d\n",rc);
    }
    return rc;
}

/* Клавиша или строка для приложения, ожидающего ответа в терминале */
int shell_read(int event,const char *prefix,char *line) {
    Window *v=open_window(TERM);
    if (!v) return event==D2_ASK_KEY?27:-1;
    if (tty.end) newline();
    if (*prefix) { append(prefix,TERM_INK); newline(); }
    reading=event;
    skip=0;
    Field saved=command;
    input_set(&command,"");
    int key=0;
    for (;;) {
        refresh_desktop();
        while ((key=d2_getkey())<=0) d2_sleep_ms(16);
        if (event==D2_ASK_KEY || key==27 || key==3 || key==13) break;
        input_key(&command,key);
    }
    if (event!=D2_ASK_KEY) {
        if (key==13) { strcpy(line,command.value); append(line,TERM_INK); newline(); key=strlen(line); }
        else key=-1;
    }
    command=saved;
    reading=0;
    return key;
}

int shell_launch(const char *name,const char *args,int background) {
    return execute(name,args,background,1);
}

static const char *prompt_name(void) {
    if (d2_getcwd(cwd,LINE)) strcpy(cwd,"?");
    return (int)cells_in(cwd)>tty.width-10?"...":cwd;
}

int terminal_prefill(const char *text) {
    if (strlen(text)>=LINE || reading || running) return 0;
    for (const unsigned char *p=(const unsigned char *)text;*p;p++) if (*p<32 || *p==127) return 0;
    if (!open_window(TERM)) return 0;
    if (command.value[0] && strcmp(command.value,text)) {
        message("В терминале осталась незаконченная команда");
        return 0;
    }
    input_set(&command,text);
    command.selected=skip=recall=0;
    dirty=1;
    return 1;
}

static void submit(Window *v) {
    char text[LINE];
    strcpy(text,command.value);
    skip=0;
    append(prompt_name(),ACCENT);
    append("> ",ACCENT);
    append(text,TERM_INK);
    newline();
    if (*text && (!total || strcmp(text,history[(total-1)%HISTORY]))) {
        strcpy(history[total%HISTORY],text);
        total++;
    }
    input_set(&command,"");
    recall=0;
    if (!shell_command(text,cwd)) close_window(v);
    else if (tty.end) newline();
    term_reset(&tty);
    folder_changed();
}

static void draw_terminal(Window *v,int active) {
    int x=v->x+12,y=v->y+34,width=v->w-24,height=rows(v);
    tty.width=max(2,width/8);
    rect(v->x+2,v->y+25,v->w-4,v->h-27,NIGHT);
    terminal_palette();
    reflow(tty.width);
    skip=min(skip,max(0,min(count,VISIBLE)-height));
    int from=max(0,count-height-skip);
    int i=0;
    for (;i<height && from+i<count;i++) {
        struct Span span=lines[(from+i)%VISIBLE];
        int part=min(span.len,CAPACITY-span.pos);
        draw_cells(x,y+i*16,archive+span.pos,part);
        if (part<span.len) draw_cells(x+part*8,y+i*16,archive,span.len-part);
    }
    y+=i*16;
    if (skip) {
        char remaining[24];
        snprintf(remaining,sizeof(remaining),"↓ %d",skip);
        mono(x,y,remaining,TERM_SOFT,width,0);
    } else if (running || reading) {
        if (reading && reading!=D2_ASK_KEY) input_draw(&command,x,y,width,TERM_INK,NIGHT);
        else if (tty.end) draw_cells(x,y,current,min(tty.end,tty.width));
    } else {
        const char *name=prompt_name();
        int n=cells_in(name)*8;
        mono(x,y,name,ACCENT,width,0);
        mono(x+n,y,">",ACCENT,8,0);
        if (active) input_draw(&command,x+n+16,y,width-n-16,TERM_INK,NIGHT);
        else mono(x+n+16,y,command.value,TERM_INK,width-n-16,0);
    }
}

void terminal(Window *v,int op,int a,int b) {
    (void)b;
    if (op==OPEN) {
        clear_buffer((v->w-24)/8);
        total=recall=0;
        input_set(&command,"");
    } else if (op==DRAW) draw_terminal(v,a);
    else if (op==WHEEL || (op==KEY && (a==D2_PAGE_UP || a==D2_PAGE_DOWN))) {
        int delta=op==WHEEL?a*3:a==D2_PAGE_UP?rows(v):-rows(v);
        skip=clamp(skip+delta,0,max(0,min(count,VISIBLE)-rows(v)));
    } else if (op==KEY) {
        skip=0;
        if (a==13) submit(v);
        else if (a==9) {
            command.at=shell_complete(command.value,command.at);
            command.selected=0;
        } else if (a==27 || a==3) { input_set(&command,""); recall=0; }
        else if (a==D2_UP_ARROW || a==D2_DOWN_ARROW) {
            recall=clamp(recall+(a==D2_UP_ARROW?1:-1),0,min(HISTORY,total));
            input_set(&command,recall?history[(total-recall)%HISTORY]:"");
            command.selected=0;
        } else input_key(&command,a);
    }
}

static void build_output(const char *s) {
    append(s,TERM_INK);
    if (((d2_millis()-displayed)&0x7fffffffu)>=70) {
        displayed=d2_millis();
        refresh_desktop();
    }
}

void build_document(Window *editor,const char *path,int run) {
    d2_build report={0};
    char answer[LINE],dir[LINE],saved[LINE];
    int len=leaf(path)-path;
    if (!d2_source(path) || len<3 || len>=LINE || path[1]!=':' || d2_getcwd(saved,LINE)<0) {
        client_answer(editor,NULL);
        return;
    }
    memcpy(dir,path,len);
    dir[len]=0;
    int rc=change_dir(dir);
    if (!rc) {
        if (!open_window(TERM)) rc=FS_BUSY;
        else {
            if (tty.end) newline();
            skip=0;
            append("Сборка    Ctrl+C  Прервать\n",ACCENT);
            refresh_desktop();
            d2_input_mode(D2_INPUT_ESCAPE);
            rc=build_file(leaf(path),&report,build_output);
            desktop_input();
            folder_changed();
            if (!rc) {
                append(report.message,ACCENT);
                newline();
                if (run) rc=execute(report.output,"",0,1);
            }
        }
        if (change_dir(saved)) change_dir("C:/");
    }
    if (rc && (!*report.message || !strncmp(report.message,"Собрано",sizeof("Собрано")-1)))
        snprintf(report.message,sizeof(report.message),"%s",rc<0?problem(rc):"Программа завершилась с ошибкой");
    if (rc || !run) activate(editor);
    snprintf(answer,sizeof(answer),"%d %s",report.line,report.message);
    client_answer(editor,answer);
}
