/* Содержание и действия лежат рядом с программой в book.txt */
#include <desk.h>
#include <pek_app.h>
#include <d2_document.h>
unsigned cells_in(const char *text);

enum { WIDTH=572, HEIGHT=258, SIDE=164, FIRST=100 };
static desk_view view;

enum { MAX_TOPICS=64, LINES=9, LIST=9, SEARCH=1, CLEAR, UP, DOWN, BACK, NEXT, ACTION };
typedef struct {
    char *id,*name,*title,*label,*action,*line[LINES];
    int lines;
} Topic;
static char book[28672],query[80];
static Topic topics[MAX_TOPICS];
static int total,order[MAX_TOPICS],matches,top,current,typing;

static char *take(char **source,char delimiter) {
    char *p=*source;
    if (!p) return NULL;
    *source=strchr(p,delimiter);
    if (*source) { **source=0; (*source)++; }
    return p;
}

static int read_book(void) {
    char path[256];
    if (pek_resource(path,"book.txt")) return 0;
    FILE *f=fopen(path,"rb");
    if (!f) return 0;
    int n=fread(book,1,sizeof(book),f);
    fclose(f);
    if (n<1 || n>=(int)sizeof(book)) return 0;
    char *p=book,*s;
    Topic *t=NULL;
    while ((s=take(&p,'\n'))) {
        int len=strlen(s);
        if (len && s[len-1]=='\r') s[len-1]=0;
        if (*s=='#') {
            if (total==MAX_TOPICS) break;
            s++;
            t=&topics[total];
            t->id=take(&s,'|');
            t->name=take(&s,'|');
            t->title=s;
            if (!s || !*t->name || !*t->title || strlen(t->title)>=120 || strlen(t->name)>=120) return 0;
            total++;
        } else if (t && *s=='@') {
            s++;
            t->label=take(&s,'|');
            t->action=s;
        } else if (t && t->lines<LINES && (*s || p)) {
            t->line[t->lines++]=s;
        }
    }
    return total;
}

static int lower(int ch) {
    if ((ch>='A' && ch<='Z') || (ch>=1040 && ch<=1071)) ch+=32;
    return ch==1025 || ch==1105?1077:ch;
}

static int contains(const char *text) {
    while (*text) {
        const char *a=text,*b=query;
        while (*a && *b) {
            int m=utf8_get(&b),n=utf8_get(&a);
            if (lower(m)!=lower(n)) goto skip;
        }
        if (!*b) return 1;
skip:
        utf8_get(&text);
    }
    return 0;
}

static void filter(const char *id) {
    matches=top=current=0;
    for (int i=0;i<total;i++) {
        Topic *t=topics+i;
        int found=!*query || contains(t->title) || contains(t->name);
        for (int j=0;j<t->lines && !found;j++) found=contains(t->line[j]);
        if (found) {
            if (id && !strcasecmp(t->id,id)) current=matches;
            order[matches++]=i;
        }
    }
    if (current>=LIST) top=current-LIST+1;
}

static void select_topic(int i) {
    if (!matches) return;
    if (i<0) i=0;
    if (i>=matches) i=matches-1;
    current=i;
    if (current<top) top=current;
    if (current>=top+LIST) top=current-LIST+1;
}

static int show(void) {
    desk_view *v=&view;
    desk_begin(v,"Гайд",WIDTH,HEIGHT);
    desk_add(v,DESK_BACKDROP,0,SIDE,0,WIDTH-SIDE,HEIGHT,"",DESK_PAPER);
    desk_rect(v,SIDE-1,0,1,HEIGHT,DESK_EDGE);
    desk_control(v,DESK_FIELD,SEARCH,6,6,SIDE-14,*query || typing?query:"Поиск",typing?(int)cells_in(query)+1:0);
    if (*query) desk_add(v,DESK_LABEL,CLEAR,SIDE-26,8,14,16,"×",DESK_SLATE);
    for (int i=0;i<LIST && top+i<matches;i++)
        desk_control(v,DESK_MENU,FIRST+i,5,32+i*22,SIDE-11,topics[order[top+i]].name,top+i==current);
    char count[28];
    snprintf(count,sizeof(count),"%d / %d",matches?current+1:0,matches);
    desk_label(v,11,HEIGHT-25,count,DESK_SLATE);
    if (top) desk_button(v,UP,98,HEIGHT-28,25,"↑");
    if (top+LIST<matches) desk_button(v,DOWN,128,HEIGHT-28,25,"↓");
    Topic *t=matches?topics+order[current]:NULL;
    desk_add(v,DESK_CAPTION,0,SIDE+14,10,378,16,t?t->title:total?"Совпадений нет":"Не удалось открыть книгу",DESK_INK);
    if (t) {
        for (int i=0;i<t->lines;i++) {
            char *line=t->line[i];
            int code=*line=='>';
            if (*line) desk_add(v,code?DESK_MONO:DESK_LABEL,0,SIDE+14,38+i*18,380,16,
                                line+code,code?DESK_NAVY:DESK_INK);
        }
        if (t->action) desk_button(v,ACTION,SIDE+14,HEIGHT-35,201,t->label);
        if (current) desk_button(v,BACK,WIDTH-172,HEIGHT-35,76,"Назад");
        if (current+1<matches) desk_button(v,NEXT,WIDTH-89,HEIGHT-35,76,"Дальше");
        desk_rect(v,SIDE+14,HEIGHT-46,380,1,DESK_FAINT);
    } else {
        desk_label(v,SIDE+14,38,total?"Попробуйте другое слово.":"Рядом с программой нужен файл book.txt.",DESK_SLATE);
        if (total) desk_button(v,CLEAR,SIDE+14,72,153,"К оглавлению");
    }
    return desk_show(v);
}

static void run(void) {
    if (!matches) return;
    char *s=topics[order[current]].action;
    if (!s) return;
    if (!strncmp(s,"term ",5)) desk_terminal(s+5);
    else if (!strncmp(s,"open ",5)) desk_open(s+5);
    else if (!strncmp(s,"edit ",5)) desk_ask(DESK_OPEN_EDITOR,"Изменить",s+5,NULL);
    else if (!strncmp(s,"page ",5)) { query[0]=0; filter(s+5); }
}

static int input(desk_event *e) {
    int k=e->value;
    if (e->kind==DESK_CLICK) {
        typing=k==SEARCH;
        if (k==CLEAR) { *query=0; filter(NULL); }
        if (k==UP || k==DOWN) select_topic(current+(k==UP?-LIST:LIST));
        if (k>=FIRST) select_topic(top+k-FIRST);
        if (k==ACTION) run();
        if (k==NEXT || k==BACK) select_topic(current+(k==NEXT?1:-1));
    } else if (e->kind==DESK_WHEEL) {
        select_topic(current-k);
    } else if (e->kind==DESK_KEY) {
        if (k==27) {
            if (!*query && !typing) return 0;
            typing=0; *query=0; filter(NULL);
        } else if (k==6 || (k=='/' && !typing)) typing=1;
        else if (k==D2_UP_ARROW || k==D2_LEFT_ARROW) select_topic(current-1);
        else if (k==D2_DOWN_ARROW || k==D2_RIGHT_ARROW) select_topic(current+1);
        else if (k==D2_HOME) select_topic(0);
        else if (k==D2_END) select_topic(matches-1);
        else if (k==D2_PAGE_UP || k==D2_PAGE_DOWN) select_topic(current+(k==D2_PAGE_UP?-LIST:LIST));
        else if (k==13) {
            if (typing) typing=0;
            else run();
        } else if (k==8 || (k>=32 && k<0x110000)) {
            typing=1;
            int n=strlen(query);
            if (k==8 && n) {
                while (--n && ((unsigned char)query[n]&192)==128) {}
                query[n]=0;
            } else if (k!=8 && n+4<(int)sizeof(query) && cells_in(query)<15) {
                n+=utf8_put(query+n,k);
                query[n]=0;
            }
            filter(NULL);
        }
    }
    return 1;
}

int main(void) {
    char arg[256]={0};
    read_book();
    pek_argument(arg);
    filter(arg);
    while (show()>=0) {
        desk_event e;
        int rc;
        while ((rc=desk_poll(&e))==0) d2_sleep_ms(22);
        do {
            if (rc<0 || !input(&e)) return 0;
        } while ((rc=desk_poll(&e))>0);
    }
    return 0;
}
