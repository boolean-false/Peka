/* История и память принадлежат конкретному окну */
#include <desk.h>
#include <stdlib.h>
#include <stdio.h>

enum { MC=256, MR, PLUS, MINUS, CE, SIGN, CLEAR, RECALL, LIMIT=32 };
typedef struct { char expr[48],result[24]; } Record;
static Record history[LIMIT];
static int count,top;
static char value[48]="0",expression[48];
static double total,memory;
static int op,replace=1,failed;

static void reset(void) {
    strcpy(value,"0");
    expression[0]=0;
    total=0;
    replace=1;
    op=failed=0;
}

static int range(double x) { return x>=-1e99 && x<=1e99; }

static void paste(void) {
    char text[64],*end;
    int n=d2_clip_get(text,sizeof(text)-1);
    if (n<=0 || memchr(text,0,n)) return;
    text[n]=0;
    for (int i=0;i<n;i++) if (text[i]==',') text[i]='.';
    double x=strtod(text,&end);
    if (end==text || !range(x)) return;
    while (*end==' ' || *end=='\n' || *end=='\r' || *end=='\t') end++;
    if (*end) return;
    if (failed) reset();
    snprintf(value,sizeof(value),"%.12g",x);
    if (!op) expression[0]=0;
    replace=0;
}

static void record(void) {
    if (count==LIMIT) {
        count--;
        memmove(history,history+1,count*sizeof(Record));
    }
    strcpy(history[count].expr,expression);
    strcpy(history[count].result,value);
    count++;
    top=count>3?count-3:0;
}

static void press(int key) {
    if (key==3) { if (!failed) d2_clip_set(value,strlen(value)); return; }
    if (key==22) { paste(); return; }
    if (key==CLEAR) { count=top=0; return; }
    if (key==MC) { memory=0; return; }
    if (d2_command_key(key)=='c' || key==D2_DELETE) { reset(); return; }
    if (failed) reset();
    if (key==MR || (key>=RECALL && key<RECALL+count)) {
        if (key==MR) snprintf(value,sizeof(value),"%.12g",memory);
        else strcpy(value,history[key-RECALL].result);
        replace=0;
        if (!op) expression[0]=0;
        return;
    }
    if (key==PLUS || key==MINUS) {
        double n=memory+atof(value)*(key==PLUS?1:-1);
        if (!range(n)) { failed=1; strcpy(value,"Предел памяти"); return; }
        memory=n;
        replace=1;
        return;
    }
    if (key==CE) { strcpy(value,"0"); replace=0; if (!op) expression[0]=0; return; }
    if (key==SIGN) {
        if (replace && op) strcpy(value,"0");
        if (*value=='-') memmove(value,value+1,strlen(value));
        else { memmove(value+1,value,strlen(value)+1); value[0]='-'; }
        replace=0;
        return;
    }
    if (key==',' || key=='.' || (key>='0' && key<='9')) {
        if (replace || strchr(value,'e')) { strcpy(value,"0"); replace=0; if (!op) expression[0]=0; }
        if (key==',') key='.';
        if (key=='.' && strchr(value,'.')) return;
        int n=strlen(value);
        if (n>=16) return;
        if (key!='.' && !strcmp(value+(*value=='-'),"0")) n--;
        value[n]=key;
        value[n+1]=0;
    } else if (key==8) {
        if (!replace && !strchr(value,'e') && strlen(value)>1+(*value=='-')) value[strlen(value)-1]=0;
        else strcpy(value,"0");
        if (!op) expression[0]=0;
        replace=0;
    } else if (key=='+' || key=='-' || key=='*' || key=='/' || key=='=' || key==13) {
        if (!replace || !op) {
            double x=atof(value);
            if (op) snprintf(expression,sizeof(expression),"%.12g %c %.12g",total,op,x);
            if (op=='+') total+=x;
            else if (op=='-') total-=x;
            else if (op=='*') total*=x;
            else if (op=='/') {
                if (x==0) { strcpy(value,"Деление на ноль"); failed=1; return; }
                total/=x;
            } else total=x;
            if (!range(total)) { strcpy(value,"Переполнение"); failed=1; return; }
            snprintf(value,sizeof(value),"%.12g",total);
            if (op) record();
        }
        op=(key=='=' || key==13)?0:key;
        if (op) snprintf(expression,sizeof(expression),"%.12g %c",total,op);
        replace=1;
    }
}

static int show(void) {
    static const char *names[]={"MC","MR","M+","M-","C","CE","<-","/","7","8","9","x","4","5","6","-","1","2","3","+","+/-","0",".","="};
    static const int keys[]={MC,MR,PLUS,MINUS,'C',CE,8,'/','7','8','9','*','4','5','6','-','1','2','3','+',SIGN,'0','.','='};
    desk_view v;
    desk_begin(&v,"Калькулятор",406,290);
    desk_rect(&v,5,7,396,47,DESK_PAPER);
    if (memory) desk_label(&v,17,13,"M",DESK_TEAL);
    desk_label(&v,389-8*strlen(expression),11,expression,DESK_SLATE);
    desk_label(&v,389-8*(failed?16:strlen(value)),31,value,failed?DESK_RED:DESK_INK);
    for (int i=0;i<24;i++) desk_control(&v,DESK_BUTTON,keys[i],6+i%4*54,69+i/4*36,49,names[i],i==23);
    desk_rect(&v,231,65,1,218,DESK_EDGE);
    desk_label(&v,243,68,"История",DESK_INK);
    for (int i=0;i<3 && top+i<count;i++) {
        Record *record=history+top+i;
        int y=99+i*48;
        desk_add(&v,DESK_LABEL,RECALL+top+i,243,y,155,16,record->expr,DESK_SLATE);
        desk_add(&v,DESK_MONO,RECALL+top+i,244,y+19,154,16,record->result,DESK_INK);
    }
    if (count>3) desk_rect(&v,401,96+119*top/(count-3),3,18,DESK_SLATE);
    desk_button(&v,CLEAR,244,253,144,"Очистить");
    return desk_show(&v);
}

int main(void) {
    for (;;) {
        if (show()<0) return 1;
        desk_event e;
        int n;
        while (!(n=desk_poll(&e))) d2_sleep_ms(20);
        if (n<0) return 1;
        do {
            if (e.kind==DESK_WHEEL) {
                top-=e.value;
                if (top>count-3) top=count-3;
                if (top<0) top=0;
            } else if (e.kind==DESK_KEY) {
                if (e.value==27) return 0;
                if (e.value<128 || e.value==D2_DELETE) press(e.value);
                else if (d2_command_key(e.value)=='c') press('c');
            } else if (e.kind==DESK_CLICK) press(e.value);
        } while (desk_poll(&e)>0);
    }
}
