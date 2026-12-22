/* Каждый документ живёт в собственном процессе. В окно уходит только видимый текст */
#include <desk_file.h>
#include <d2_document.h>
#include <d2_build.h>
#include <d2_app.h>
#include <stdio.h>
#include <stdlib.h>

enum { LINE=256, LONG_NAME=-36 };
static Document doc;
static desk_canvas canvas;
static char file[LINE],needle[LINE],substitute[LINE],original[D2_CALL_MAX+1],buffer[D2_CALL_MAX+1];
static int length,anchor,menu,tracking,hide_status,bom,crlf;
#ifdef PEK_CODE
#define TITLE "Код"
#define SUGGEST "main.c"
enum { CODE=1 };
static unsigned char colors[D2_CALL_MAX+1],visible[DESK_PIXELS/2];
static int retokenize=1;
void highlight(const char *text,unsigned char *colors,int lua);
#else
#define TITLE "Блокнот"
#define SUGGEST "note.txt"
enum { CODE=0 };
#endif
static int width=CODE?505:476,height=248;
/* История хранит только изменённые фрагменты. Замена всего документа тоже помещается */
typedef struct { int offset,at,removed,inserted,caret,mark; } Change;
enum { HISTORY=128 };
static Change changes[HISTORY];
static char history[2*D2_CALL_MAX];
static int cursor,count;
static unsigned generation;
static const char *status="UTF-8";
#ifdef PEK_CODE
static char diagnostic[LINE];
#endif
static int error_line;

static int min(int a,int b) { return a<b?a:b; }
static int max(int a,int b) { return a>b?a:b; }
static int gutter(void) { return CODE?(doc.lines>9999?48:38):0; }
static int columns(void) { return (width-22-gutter())/8; }
static int rows(void) { return (height-(hide_status?42:64))/17; }
static int start(void) { return min(anchor,doc.caret); }
static int end(void) { return max(anchor,doc.caret); }
static void scroll(void) { doc_scroll(&doc,columns(),rows()); }
static void alert(const char *text) { desk_ask(DESK_ALERT,text,"",NULL); }
static void save(int ask);
static int discard(void) {
    if (!doc.dirty) return 1;
    int action=desk_changes("Сохранить изменения в документе?");
    if (action<=0) return !action;
    save(0);
    return !doc.dirty;
}

static int load(const char *name) {
    int n=0;
    unsigned serial=0;
    char path[LINE]={0};
    if (*name) {
        n=pek_path(path,name);
        if (!n) n=pek_read(path,&serial,buffer);
        if (n<0) { alert(n==LONG_NAME?"Размер документа превышает 32 КиБ":problem(n)); return 0; }
        if (memchr(buffer,0,n)) { alert("Файл содержит двоичные данные"); return 0; }
    }
    strcpy(file,path);
    generation=serial;
    length=n;
    memcpy(original,buffer,n);
    bom=n>=3 && !memcmp(buffer,"\xef\xbb\xbf",3)?3:0;
    crlf=0;
    for (int i=bom;i<n;i++) if (buffer[i]=='\r') {
        if (i+1<n && buffer[i+1]=='\n') crlf=1;
        else buffer[i]='\n';
    }
    doc_init(&doc,buffer+bom,n-bom);
    anchor=0;
    count=cursor=error_line=0;
#ifdef PEK_CODE
    retokenize=1;
#endif
    status="UTF-8";
    return 1;
}

static int encoded_length(void) {
    return bom+doc.len+(crlf?doc.lines-1:0);
}

/* Для сверки при сохранении original хранит исходные байты, включая BOM и CRLF */
static int unchanged(void) {
    if (encoded_length()!=length) return 0;
    if (!crlf) return !memcmp(doc.text,original+bom,doc.len);
    int j=bom;
    for (int i=0;i<doc.len;i++) {
        if (doc.text[i]=='\n' && original[j++]!='\r') return 0;
        if (doc.text[i]!=original[j++]) return 0;
    }
    return 1;
}

static void save(int ask) {
    if (encoded_length()>D2_CALL_MAX) { alert("Размер документа превышает 32 КиБ"); return; }
    char target[LINE];
    unsigned serial=generation;
    int ok=desk_save_target(target,file,SUGGEST,ask,&serial,original,length,buffer);
    if (ok<=0) { if (ok<0) alert(problem(ok)); return; }
    int n=bom;
    memcpy(buffer,original,bom);
    for (int i=0;i<doc.len;i++) {
        if (crlf && doc.text[i]=='\n') buffer[n++]='\r';
        buffer[n++]=doc.text[i];
    }
    int err=d2_request(D2_SAVE,0,0,0,buffer,n,0);
    if (err<0) { alert(problem(err)); return; }
    generation=serial;
#ifdef PEK_CODE
    retokenize=1;
#endif
    strcpy(file,target);
    length=n;
    memcpy(original,buffer,n);
    doc.dirty=0;
    status="Записано";
}

static void apply(int at,int old,const char *src,int bytes,int caret,int mark) {
    int n=doc.len-old+bytes,top=doc.top,left=doc.left;
    memmove(doc.text+at+bytes,doc.text+at+old,doc.len-at-old);
    if (bytes) memcpy(doc.text+at,src,bytes);
    doc_init(&doc,doc.text,n);
    doc.top=min(top,max(0,doc.lines-rows()));
    doc.left=left;
    doc.dirty=!unchanged();
    doc.caret=caret;
    anchor=mark;
#ifdef PEK_CODE
    retokenize=1;
#endif
    scroll();
}

static int change(int a,int b,const char *src,int bytes) {
    int n=doc.len-(b-a)+bytes;
    if (n>D2_CALL_MAX) { status="Предел 32 КиБ"; return 0; }
    if (a==b && !bytes) return 1;
    count=cursor;
    int pos=0,space=b-a+bytes;
    if (count) {
        Change *last=changes+count-1;
        pos=last->offset+last->removed+last->inserted;
    }
    if (count==HISTORY || pos+space>(int)sizeof(history)) {
        int i=0;
        while (i<count && (count-i==HISTORY || pos+space-changes[i].offset>(int)sizeof(history))) i++;
        int drop=i<count?changes[i].offset:pos;
        pos-=drop;
        memmove(history,history+drop,pos);
        count-=i;
        memmove(changes,changes+i,count*sizeof(Change));
        for (i=0;i<count;i++) changes[i].offset-=drop;
    }
    changes[count++]=(Change){pos,a,b-a,bytes,doc.caret,anchor};
    cursor=count;
    memcpy(history+pos,doc.text+a,b-a);
    if (bytes) memcpy(history+pos+(b-a),src,bytes);
    apply(a,b-a,src,bytes,a+bytes,a+bytes);
    return 1;
}

static void replace(const char *src,int bytes) { change(start(),end(),src,bytes); }

static void restore(int redo) {
    if (redo && cursor<count) {
        Change *h=changes+cursor++;
        int after=h->at+h->inserted;
        apply(h->at,h->removed,history+h->offset+h->removed,h->inserted,after,after);
    } else if (!redo && cursor>0) {
        Change *h=changes+--cursor;
        apply(h->at,h->inserted,history+h->offset,h->removed,h->caret,h->mark);
    }
}

static void selected_text(void) {
    int a=start(),n=end()-a;
    if (!n || n>=LINE || memchr(doc.text+a,'\n',n)) return;
    memcpy(needle,doc.text+a,n);
    needle[n]=0;
}

static void find(int again) {
    if (!again || !needle[0]) {
        char text[LINE];
        if (!again) selected_text();
        if (desk_ask(DESK_PROMPT,"Найти в документе",needle,text)!=1 || !text[0]) return;
        strcpy(needle,text);
    }
    char *match=strstr(doc.text+end(),needle);
    if (!match) match=strstr(doc.text,needle);
    if (!match) { status="Текст не найден"; return; }
    anchor=match-doc.text;
    doc.caret=anchor+strlen(needle);
    scroll();
}

static int show(void);
static void substitute_text(void) {
    char text[LINE];
    selected_text();
    for (;;) {
        int mode=desk_form(DESK_REPLACE,"Найти и заменить",needle,text,substitute);
        if (mode<1 || !text[0]) return;
        strcpy(needle,text);
        int n=strlen(needle),m=strlen(substitute);
        if (mode==3) {
            const char *from=doc.text,*pos;
            int at=0,total=0;
            while ((pos=strstr(from,needle))) {
                int size=pos-from;
                if (at+size+m>D2_CALL_MAX) { status="Предел 32 КиБ"; return; }
                memcpy(buffer+at,from,size);
                memcpy(buffer+at+size,substitute,m);
                at+=size+m;
                from=pos+n;
                total++;
            }
            if (!total) { status="Текст не найден"; return; }
            int tail=doc.text+doc.len-from;
            if (at+tail>D2_CALL_MAX) { status="Предел 32 КиБ"; return; }
            memcpy(buffer+at,from,tail);
            change(0,doc.len,buffer,at+tail);
            static char label[48];
            snprintf(label,sizeof(label),"Заменено %d",total);
            status=label;
            return;
        }
        if (mode==2 && end()-start()==n && !memcmp(doc.text+start(),needle,n))
            if (!change(start(),end(),substitute,m)) return;
        status="UTF-8";
        find(1);
        if (strcmp(status,"UTF-8") || show()<0) return;
    }
}

static void go_line(void) {
    char value[LINE],*tail;
    snprintf(value,sizeof(value),"%d",doc.number+1);
    if (desk_ask(DESK_PROMPT,"Перейти к строке",value,value)!=1) return;
    int line=strtol(value,&tail,10);
    if (*tail || line<1 || line>doc.lines) { status="Нет такой строки"; return; }
    doc.caret=anchor=doc.first[line-1];
    scroll();
}

static int word_at(int pos) {
    unsigned c=(unsigned char)doc.text[pos];
    return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_' || c>=128;
}

static int move_cursor(int k,int ctrl,int shift) {
    if (k<D2_LEFT_ARROW || k>D2_PAGE_DOWN || k==D2_DELETE) return 0;
    int pos=doc.caret;
    if (ctrl && k==D2_HOME) doc.caret=0;
    else if (ctrl && k==D2_END) doc.caret=doc.len;
    else if (ctrl && k==D2_LEFT_ARROW) {
        while (pos && !word_at(pos-1)) pos--;
        while (pos && word_at(pos-1)) pos--;
        doc.caret=pos;
    } else if (ctrl && k==D2_RIGHT_ARROW) {
        while (pos<doc.len && word_at(pos)) pos++;
        while (pos<doc.len && !word_at(pos)) pos++;
        doc.caret=pos;
    } else if (!shift && anchor!=pos && (k==D2_LEFT_ARROW || k==D2_RIGHT_ARROW)) {
        doc.caret=k==D2_LEFT_ARROW?start():end();
    } else doc_key(&doc,k,rows());
    if (!shift) anchor=doc.caret;
    error_line=0;
    status="UTF-8";
    scroll();
    return 1;
}

#ifdef PEK_CODE
static void duplicate(void) {
    int a=start(),b=end();
    if (a!=b) {
        memcpy(buffer,doc.text+a,b-a);
        if (change(b,b,buffer,b-a)) anchor=b;
    } else {
        int begin=doc.first[doc.number],last=doc.first[doc.number+1]-1;
        buffer[0]='\n';
        memcpy(buffer+1,doc.text+begin,last-begin);
        if (change(last,last,buffer,last-begin+1)) {
            anchor=doc.caret=a+last-begin+1;
            scroll();
        }
    }
}

static int indent(int i) {
    while (doc.text[i]==' ' || doc.text[i]=='\t') i++;
    return i;
}

static void comment(void) {
    int a=start(),b=end(),selected=a!=b;
    while (a && doc.text[a-1]!='\n') a--;
    if (selected && doc.text[b-1]=='\n') b--;
    while (b<doc.len && doc.text[b]!='\n') b++;
    const char *prefix=d2_lua_path(file)?"-- ":"// ";
    if (!selected && indent(a)==b) {
        change(b,b,prefix,3);
        return;
    }
    int remove=1;
    for (int i=a;i<b;) {
        i=indent(i);
        if (i<b && doc.text[i]!='\n' && strncmp(doc.text+i,prefix,2)) { remove=0; break; }
        while (i<b && doc.text[i]!='\n') i++;
        i++;
    }
    int out=0;
    for (int i=a;i<b;) {
        int first=indent(i),last=first;
        while (last<b && doc.text[last]!='\n') last++;
        int skip=0,add=0;
        if (first<last) {
            if (remove) skip=2+(doc.text[first+2]==' ');
            else add=3;
        }
        if (last<b) last++;
        if (out+last-i+add-skip>D2_CALL_MAX) { status="Предел 32 КиБ"; return; }
        memcpy(buffer+out,doc.text+i,first-i);
        out+=first-i;
        memcpy(buffer+out,prefix,add);
        out+=add;
        memcpy(buffer+out,doc.text+first+skip,last-first-skip);
        out+=last-first-skip;
        i=last;
    }
    if (change(a,b,buffer,out) && selected) anchor=a;
}

static void build(int run) {
    if (doc.dirty) save(0);
    if (doc.dirty) return;
    char answer[LINE];
    if (desk_ask(run?DESK_RUN:DESK_BUILD,"Код",file,answer)!=1) {
        status="Сборка отменена";
        return;
    }
    char *text;
    int line=strtol(answer,&text,10);
    if (*text==' ') text++;
    if (line>0 && line<=doc.lines) {
        error_line=line;
        doc.caret=anchor=doc.first[line-1];
        scroll();
    }
    snprintf(diagnostic,sizeof(diagnostic),"%s",text);
    status=diagnostic;
    hide_status=0;
}

#endif

static int action(int k) {
    error_line=0;
#ifdef PEK_CODE
    if (k==11 || k==4) {
        status="UTF-8";
        if (k==11) comment(); else duplicate();
        return 0;
    }
    if (k==D2_F5 || k==D2_F7) {
        if (!*file) { save(1); if (!*file) return 0; }
        if (d2_source(file)) build(k==D2_F5);
        else status="Нужен файл .c или .lua";
        return 0;
    }
#endif
    status="UTF-8";
    if (k==27 || k==23) return discard();
    if (k==19 || k==D2_F2 || k==D2_F4) save(k==D2_F4);
    else if (k==14) { if (discard()) load(""); }
    else if (k==15) {
        char name[LINE];
        if (discard() && desk_ask(DESK_OPEN,"Открыть файл",file,name)==1 && name[0]) load(name);
    } else if (k==6 || k==D2_F3) find(k==D2_F3);
    else if (k==18) substitute_text();
    else if (k==7) go_line();
    else if (k==D2_F8) { hide_status=!hide_status; scroll(); }
    else if (k==1) { anchor=0; doc.caret=doc.len; scroll(); }
    else if (k==3 || k==24) {
        if (start()!=end()) {
            int rc=d2_clip_set(doc.text+start(),end()-start());
            if (rc<0) { alert(problem(rc)); return 0; }
            if (k==24) replace("",0);
        }
    } else if (k==22) {
        int n=d2_clip_get(buffer,D2_CALL_MAX);
        if (n<0) alert(problem(n));
        else if (n && !memchr(buffer,0,n)) {
            int m=0;
            for (int i=0;i<n;i++) if (buffer[i]!='\r') buffer[m++]=buffer[i];
            replace(buffer,m);
        }
    } else if (k==26 || k==25) restore(k==25);
    else if (k==8 || k==D2_DELETE) {
        int a=start(),b=end();
        if (a==b) {
            if (k==8 && a>0) { do a--; while (a && (doc.text[a]&192)==128); }
            if (k==D2_DELETE && b<doc.len) { do b++; while (b<doc.len && (doc.text[b]&192)==128); }
        }
        change(a,b,"",0);
    } else if (k==9 || k==13 || (k>=32 && k<=0x10ffff)) {
        char bytes[257]={' ',' ',' ',' '};
        int n=k==9?4:utf8_put(bytes,k==13?'\n':k);
        if (CODE && k==13) {
            int at=start(),line=at;
            while (line>0 && doc.text[line-1]!='\n') line--;
            while (line<at && n<253 && (doc.text[line]==' ' || doc.text[line]=='\t')) bytes[n++]=doc.text[line++];
            if (at>0 && doc.text[at-1]=='{') { memset(bytes+n,' ',4); n+=4; }
        }
        replace(bytes,n);
    } else {
        doc_key(&doc,k,rows());
        anchor=doc.caret;
        scroll();
    }
    return 0;
}

/* Команды меню используют те же обработчики, что и сочетания клавиш */
static const struct { const char *label; int x,w; } tabs[]={
    {"Файл",0,47},{"Правка",48,61},{"Поиск",110,54},{"Вид",165,41},{"Код",207,42}
};
static const struct { const char *label; int action; } options[][7]={
    {{"Новый       Ctrl+N",14},{"Открыть     Ctrl+O",15},{"Сохранить   Ctrl+S",19},
     {"Сохранить как   F4",D2_F4},{"Закрыть     Ctrl+W",23}},
    {{"Отменить    Ctrl+Z",26},{"Повторить   Ctrl+Y",25},{"Вырезать    Ctrl+X",24},{"Копировать  Ctrl+C",3},
     {"Вставить    Ctrl+V",22},{"Выделить всё Ctrl+A",1}},
    {{"Найти       Ctrl+F",6},{"Найти далее     F3",D2_F3},{"Заменить    Ctrl+R",18},{"К строке    Ctrl+G",7}},
    {{"Строка состояния",D2_F8}},
#ifdef PEK_CODE
    {{"Запустить              F5",D2_F5},{"Собрать                F7",D2_F7},
     {"Комментарий       Ctrl+K",11},{"Дублировать       Ctrl+D",4}}
#endif
};

static int show(void) {
    desk_view *v=&canvas.view;
    char title[80],pos[48];
    const char *leaf=file;
    for (const char *s=file;*s;s++) if (*s=='/' || *s=='\\') leaf=s+1;
    snprintf(title,sizeof(title),"%s%s  -  " TITLE,doc.dirty?"* ":"",*file?leaf:"Без имени");
    desk_begin(v,title,width,height);
    desk_resize(v,288,154);
    v->features|=DESK_ON_CLOSE|DESK_ON_FOCUS|DESK_TRACK|(doc.dirty?DESK_DIRTY:0);
    v->content=CODE?DESK_CODE:DESK_TEXT;
#ifdef PEK_CODE
    const char *ext=strrchr(file,'.');
    int lua=ext && !strcasecmp(ext,".lua");
    if (retokenize) { highlight(doc.text,colors,lua); retokenize=0; }
    if (width>=435) {
        desk_control(v,DESK_MENU,21,width-185,0,88,"F5 Запуск",0);
        desk_control(v,DESK_MENU,22,width-93,0,88,"F7 Сборка",0);
    }
#endif
    canvas.x=0; canvas.y=22;
    canvas.w=width; canvas.h=height-(hide_status?22:42);
    canvas.cols=columns(); canvas.rows=rows();
    canvas.caret_x=doc.column-doc.left; canvas.caret_y=doc.number-doc.top;
    canvas.total=doc.lines; canvas.scroll=doc.top;
    int length=0,from=start(),to=end();
    if (error_line) {
        from=doc.first[error_line-1];
        to=doc.first[error_line]-1;
    }
    canvas.first=canvas.last=0;
    for (int i=0;i<rows() && doc.top+i<doc.lines;i++) {
        int begin=doc_position(&doc,doc.top+i,doc.left);
        int finish=doc_position(&doc,doc.top+i,doc.left+columns());
        if (finish-begin+length+2>DESK_PIXELS/(CODE?2:1)) break;
        if (from<finish && to>begin && from!=to) {
            if (!canvas.last) canvas.first=length+max(0,from-begin);
            canvas.last=length+min(to,finish)-begin;
        }
#ifdef PEK_CODE
        memcpy(visible+length,colors+begin,finish-begin);
        visible[length+finish-begin]=DESK_INK;
#endif
        memcpy(canvas.data+length,doc.text+begin,finish-begin);
        length+=finish-begin;
        canvas.data[length++]='\n';
    }
    canvas.data[length++]=0;
    canvas.bytes=length;
#ifdef PEK_CODE
    visible[length-1]=0;
    memcpy(canvas.data+length,visible,length);
    canvas.bytes+=length;
#endif
    for (int i=0;i<(CODE?5:4);i++) desk_control(v,DESK_MENU,i+1,tabs[i].x,0,tabs[i].w,tabs[i].label,menu==i+1);
    if (!hide_status) {
        snprintf(pos,sizeof(pos),"%d, %d     UTF-8",doc.number+1,doc.column+1);
        char note[48];
        const char *description=status;
        if (!strcmp(status,"UTF-8")) {
            const char *ext=strrchr(file,'.');
            description=CODE?(ext && !strcasecmp(ext,".lua")?"Lua":"C"):"Текст";
        }
        int n=strlen(description);
        if (n>47) {
            n=47;
            while ((description[n]&192)==128) n--;
        }
        memcpy(note,description,n);
        note[n]=0;
        int right=width-83-7*max(0,(int)strlen(pos)-14);
        desk_add(v,DESK_LABEL,0,5,height-16,right-10,16,note,error_line?DESK_RED:DESK_SLATE);
        desk_label(v,right,height-16,pos,DESK_SLATE);
    }
    if (menu) {
        int mw=menu==5?202:177;
        int x=min(width-mw,tabs[menu-1].x),n=0;
        while (options[menu-1][n].label) n++;
        desk_rect(v,x,21,mw,n*21+2,DESK_NAVY);
        desk_rect(v,x+1,22,mw-2,n*21,DESK_PAPER);
        for (int i=0;i<n;i++) desk_control(v,menu==4?DESK_CHECK:DESK_MENU,
            11+i,x+3,22+i*21,mw-6,options[menu-1][i].label,menu==4 && !hide_status);
    }
    return desk_present(&canvas);
}

static int handle(desk_event *e) {
    int k=e->value;
    if (e->kind==DESK_CLOSE) return discard();
    if (e->kind==DESK_SIZE) { width=e->x; height=e->y; scroll(); }
    if (e->kind==DESK_FOCUS && !k) menu=tracking=0;
    if (e->kind==DESK_KEY) {
        if (menu && k==27) { menu=0; return 0; }
        menu=0;
        if (move_cursor(k,e->x,e->y)) return 0;
        return action(k);
    }
    if (e->kind==DESK_WHEEL) doc.top=max(0,min(doc.lines-rows(),doc.top-3*k));
    if (e->kind==DESK_RELEASE) tracking=0;
    if (e->kind==DESK_CLICK || e->kind==DESK_DOUBLE) {
        tracking=0;
        if (error_line) { error_line=0; status="UTF-8"; }
        if (CODE && (k==21 || k==22)) { menu=0; return action(k==21?D2_F5:D2_F7); }
        if (k>=1 && k<=(CODE?5:4)) { menu=menu==k?0:k; return 0; }
        if (menu) {
            int which=menu-1;
            menu=0;
            if (k>=11 && k<=16 && options[which][k-11].label)
                return action(options[which][k-11].action);
            return 0;
        }
        if (e->y>=22 && e->y<22+canvas.h) tracking=1;
    }
    if (tracking && (e->kind==DESK_CLICK || e->kind==DESK_DOUBLE || e->kind==DESK_DRAG)) {
        int row=doc.top+max(0,(e->y-34)/17),col=doc.left+max(0,(e->x-3-gutter())/8);
        doc.caret=doc_position(&doc,row,col);
        if (e->kind!=DESK_DRAG) anchor=doc.caret;
        if (e->kind==DESK_DOUBLE) {
            if (word_at(anchor)) {
                while (anchor>0 && word_at(anchor-1)) anchor--;
                while (doc.caret<doc.len && word_at(doc.caret)) doc.caret++;
            } else if (doc.caret<doc.len) doc.caret++;
        }
        scroll();
    }
    return 0;
}

int main(void) {
    char arg[LINE];
    int n=d2_arguments(arg,LINE);
    if (n<0) return 1;
    if (n>1 && arg[0]=='"' && arg[n-1]=='"') {
        arg[n-1]=0;
        memmove(arg,arg+1,n-1);
    }
    if (!load(arg)) return 1;
    for (;;) {
        if (show()<0) return 1;
        desk_event e;
        int got=0;
        while (!got) {
            int rc=desk_poll(&e);
            if (rc<0) return 1;
            if (!rc) { d2_sleep_ms(12); continue; }
            do {
                if (handle(&e)) return 0;
                got++;
            } while (got<64 && desk_poll(&e)>0);
        }
    }
}
