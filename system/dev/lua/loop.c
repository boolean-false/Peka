/* Специализация числового for. Никаких вызовов, выделения памяти или
   метаметодов в теле. До первой записи проверяем типы всех живых входов */
#include "lua.h"
#include "lobject.h"
#include "lopcodes.h"
#include "object.h"
#define D2_LUA_ENCODER
#define D2_ENCODER
#include "ops.h"

enum { BASE=1, K, TAG, TMP, OK, ARRAY, SIZE, INDEX, ZERO, NEXT, NEG, LIMIT, CHECK, FIRST, MAX_BODY=128 };
typedef struct {
    int op,a,b,c;
} Inst;
typedef struct {
    Inst code[2048];
    unsigned char reg[512],read[512],write[512];
    int pc,n,table,neg;
} Loop;

static int emit(Loop *l,int op,int a,int b,int c) {
    if ((unsigned)l->pc+1>=sizeof(l->code)/sizeof(l->code[0])) fail("Слишком длинный цикл Lua");
    Inst *q=&l->code[++l->pc];
    q->op=op; q->a=a; q->b=b; q->c=c;
    return l->pc;
}

static int input(Loop *l,Proto *p,int r) {
    if (l->table==r+1) return 0;
    if (ISK(r) && (INDEXK(r)>=p->sizek || !ttisnumber(&p->k[INDEXK(r)]))) return 0;
    if (!l->write[r]) l->read[r]=1;
    return 1;
}
static int scan(Loop *l,Proto *p,int a,int start,int end) {
    l->read[a]=l->read[a+1]=l->read[a+2]=1;
    l->write[a]=l->write[a+3]=1;
    for (int j=start;j<end;j++) {
        Instruction ins=p->code[j];
        int dst=GETARG_A(ins),x=GETARG_B(ins),y=GETARG_C(ins);
        int op=GET_OPCODE(ins);
        if (op==OP_LT || op==OP_LE || op==OP_EQ) {
            /* Пропускается ровно одна запись в уже существующую переменную */
            if (j+2>=end || GET_OPCODE(p->code[j+1])!=OP_JMP || GETARG_sBx(p->code[j+1])!=1 ||
                !input(l,p,x) || !input(l,p,y)) return 0;
            Instruction next=p->code[j+2];
            int target=GETARG_A(next);
            if (target>=a || GET_OPCODE(next)==OP_LT || GET_OPCODE(next)==OP_LE ||
                GET_OPCODE(next)==OP_EQ || !input(l,p,target)) return 0;
            j++;
            continue;
        }
        if ((dst>=a && dst<a+3) || l->table==dst+1) return 0;
        switch (GET_OPCODE(ins)) {
        case OP_LOADK:
            if (GETARG_Bx(ins)>MAXINDEXRK || !input(l,p,RKASK(GETARG_Bx(ins)))) return 0;
            break;
        case OP_GETTABLE:
            if (x>=a || x==dst || l->read[x] || l->write[x] || (l->table && l->table!=x+1) ||
                ISK(y) || !input(l,p,y)) return 0;
            l->table=x+1;
            break;
        case OP_UNM:
            l->neg=1;
            if (!input(l,p,x)) return 0;
            break;
        case OP_MOVE:
            if (!input(l,p,x)) return 0;
            break;
        case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV:
            if (!input(l,p,x) || !input(l,p,y)) return 0;
            break;
        default: return 0;
        }
        l->write[dst]=1;
    }
    l->n=FIRST-1;
    for (int i=0;i<512;i++) if (l->read[i] || l->write[i]) l->reg[i]=++l->n;
    return l->n<=64;
}

static void serialize(Loop *l,Buffer *body) {
    byte(body,l->n); byte(body,2); byte(body,'i'); word(body,l->pc);
    for (int i=1;i<=l->n;i++) byte(body,i<ZERO?'i':'d');
    for (int i=1;i<=l->pc;i++) {
        Inst *q=&l->code[i];
        byte(body,q->op);
        const char *f=forms[q->op];
        int args[]={q->a,q->b,q->c};
        for (int j=0;f[j];j++) {
            if (f[j]=='k') number(body,args[j]);
            else if (f[j]=='p') word(body,args[j]);
            else byte(body,args[j]);
        }
    }
}

int lower_loop(Proto *p,int pos,Buffer *body) {
    Instruction ins=p->code[pos];
    int a=GETARG_A(ins),start=pos+1,end=start+GETARG_sBx(ins);
    if (end<start || end>=p->sizecode || end-start>MAX_BODY) return 0;
    ins=p->code[end];
    if (GET_OPCODE(ins)!=OP_FORLOOP || GETARG_A(ins)!=a || end+1+GETARG_sBx(ins)!=start) return 0;
    Loop l={0};
    if (!scan(&l,p,a,start,end)) return 0;
    unsigned char *r=l.reg;
    emit(&l,IR_ICONST,OK,0,0);
    emit(&l,IR_ITOD,ZERO,OK,0);
    if (l.neg) {
        emit(&l,IR_ICONST,TMP,-1,0);
        emit(&l,IR_ITOD,NEG,TMP,0);
    }
    if (l.table) {
        int off=(l.table-1)*sizeof(TValue);
        emit(&l,IR_ICONST,TAG,LUA_TTABLE,0);
        emit(&l,IR_LOAD32,TMP,BASE,off+offsetof(TValue,tt));
        emit(&l,IR_BNE,TMP,TAG,0);
        emit(&l,IR_LOAD32,TMP,BASE,off+offsetof(TValue,value));
        emit(&l,IR_LOAD32,ARRAY,TMP,offsetof(Table,array));
        emit(&l,IR_LOAD32,SIZE,TMP,offsetof(Table,sizearray));
        emit(&l,IR_ITOD,LIMIT,SIZE,0);
    }
    emit(&l,IR_ICONST,TAG,LUA_TNUMBER,0);
    for (int i=0;i<512;i++) if (l.read[i]) {
        int off=INDEXK(i)*sizeof(TValue);
        if (!ISK(i) && (i<a || i>=a+3)) {
            emit(&l,IR_LOAD32,TMP,BASE,off+offsetof(TValue,tt));
            emit(&l,IR_BNE,TMP,TAG,0);
        }
        emit(&l,IR_LOADF64,r[i],ISK(i)?K:BASE,off+offsetof(TValue,value));
    }
    int loop=emit(&l,IR_DADD,NEXT,r[a],r[a+2]);
    int positive=emit(&l,IR_BLT,ZERO,r[a+2],0);
    int negative=emit(&l,IR_BGE,NEXT,r[a+1],0);
    int stop=emit(&l,IR_JMP,0,0,0);
    l.code[positive].c=l.pc+1;
    int go=emit(&l,IR_BGE,r[a+1],NEXT,0);
    int done=emit(&l,IR_JMP,0,0,0);
    l.code[negative].c=l.code[go].c=l.pc+1;
    emit(&l,IR_ICONST,OK,1,0);
    emit(&l,IR_MOV,r[a],NEXT,0);
    emit(&l,IR_MOV,r[a+3],NEXT,0);
    int skip=0;
    for (int i=start;i<end;i++) {
        ins=p->code[i];
        int dest=r[GETARG_A(ins)],op=GET_OPCODE(ins);
        if (op==OP_LOADK) emit(&l,IR_MOV,dest,r[RKASK(GETARG_Bx(ins))],0);
        else if (op==OP_MOVE) emit(&l,IR_MOV,dest,r[GETARG_B(ins)],0);
        else if (op==OP_UNM) emit(&l,IR_DMUL,dest,r[GETARG_B(ins)],NEG);
        else if (op==OP_GETTABLE) {
            /* До выхода из цикла стек Lua не меняется. На дырке или метаметоде
               можно повторить цикл с первой итерации */
            int index=r[GETARG_C(ins)];
            emit(&l,IR_BGE,index,ZERO,l.pc+3);
            emit(&l,IR_JMP,0,0,0);
            emit(&l,IR_BGE,LIMIT,index,l.pc+3);
            emit(&l,IR_JMP,0,0,0);
            emit(&l,IR_DTOI,INDEX,index,0);
            emit(&l,IR_ITOD,CHECK,INDEX,0);
            emit(&l,IR_BNE,index,CHECK,0);
            emit(&l,IR_ADDI,INDEX,INDEX,-1);
            emit(&l,IR_BGEU,INDEX,SIZE,0);
            emit(&l,IR_MULI,INDEX,INDEX,sizeof(TValue));
            emit(&l,IR_ADD,INDEX,ARRAY,INDEX);
            emit(&l,IR_LOAD32,TMP,INDEX,offsetof(TValue,tt));
            emit(&l,IR_BNE,TMP,TAG,0);
            emit(&l,IR_LOADF64,dest,INDEX,offsetof(TValue,value));
        } else if (op==OP_LT || op==OP_LE || op==OP_EQ) {
            int x=r[GETARG_B(ins)],y=r[GETARG_C(ins)];
            int test=emit(&l,op==OP_LT?IR_BLT:op==OP_LE?IR_BGE:IR_BEQ,
                          op==OP_LE?y:x,op==OP_LE?x:y,0);
            if (GETARG_A(ins)) skip=test;
            else {
                skip=emit(&l,IR_JMP,0,0,0);
                l.code[test].c=l.pc+1;
            }
            i++;
            continue;
        } else emit(&l,IR_DADD+op-OP_ADD,dest,r[GETARG_B(ins)],r[GETARG_C(ins)]);
        if (skip) {
            if (l.code[skip].op==IR_JMP) l.code[skip].a=l.pc+1;
            else l.code[skip].c=l.pc+1;
            skip=0;
        }
    }
    emit(&l,IR_JMP,loop,0,0);
    l.code[stop].a=l.code[done].a=l.pc+1;
    emit(&l,IR_ICONST,TMP,0,0);
    int empty=emit(&l,IR_BEQ,TMP,OK,0);
    for (int i=0;i<256;i++) if (l.write[i]) {
        emit(&l,IR_STOREF64,r[i],BASE,i*sizeof(TValue)+offsetof(TValue,value));
        emit(&l,IR_STORE32,TAG,BASE,i*sizeof(TValue)+offsetof(TValue,tt));
    }
    l.code[empty].c=emit(&l,IR_RET,OK,0,0);
    int fallback=emit(&l,IR_ICONST,OK,0,0);
    emit(&l,IR_RET,OK,0,0);
    for (int i=1;i<fallback;i++) {
        Inst *q=&l.code[i];
        if (q->op==IR_JMP && !q->a) q->a=fallback;
        if ((q->op==IR_BNE || q->op==IR_BGEU) && !q->c) q->c=fallback;
    }
    serialize(&l,body);
    return 1;
}
