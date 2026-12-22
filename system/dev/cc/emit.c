/* Один буфер на функцию. Временные регистры возвращаются сразу после использования */
#include "gen.h"

Generator g;
Instruction code[MAX_INS+1];

int wide(const Type *t) { return is_fixnum(t) && t->fixnum.kind==FX_LLONG; }
int record(const Type *t) { return t->kind==TY_STRUCT; }
int indirect_result(const Type *t) { return wide(t) || record(t); }
int float32(const Type *t) { return is_flonum(t) && t->flonum.kind==FL_FLOAT; }
int regtype(const Type *t) { return is_flonum(t)?'d':'i'; }

void report(const Token *tok,const char *reason) {
    if (tok && tok->line) fail("%s(%d): %s",tok->line->filename,tok->line->lineno,reason);
    fail("%s: %s",g.name,reason);
}

int window(const char *types,int n) {
    if (!n) return 1;
    for (int i=1;i+n<=REGS+1;i++) {
        int j=0;
        while (j<n && !g.used[i+j] && (!g.types[i+j] || g.types[i+j]==types[j])) j++;
        if (j!=n) continue;
        for (j=0;j<n;j++) {
            g.types[i+j]=types[j];
            g.used[i+j]=1;
            g.pair[i+j]=0;
        }
        if (i+n-1>g.regs) g.regs=i+n-1;
        return i;
    }
    fail("%s: не хватает регистров для выражения",g.name);
    return 0;
}

int integer(void) { return window("i",1); }
int temp(const Type *t) {
    if (wide(t)) {
        int r=window("ii",2);
        g.pair[r]=1;
        return r;
    }
    return is_flonum(t)?window("d",1):integer();
}
void release(int r) {
    if (!r) return;
    if (g.used[r]!=1) fail("Повторное освобождение регистра в %s",g.name);
    g.used[r]=0;
    if (g.pair[r]) g.used[r+1]=0;
}

int emit(int op,int a,int b,int c) {
    if (g.pc==MAX_INS) fail("%s: более 4096 команд",g.name);
    Instruction *i=&code[++g.pc];
    i->op=op;
    i->arg[0]=a;
    i->arg[1]=b;
    i->arg[2]=c;
    i->arg[3]=0;
    i->ref=NULL;
    return g.pc;
}
void copy(int r,int src) {
    if (r==src) return;
    emit(OP_MOV,r,src,0);
    if (g.pair[src]) emit(OP_MOV,r+1,src+1,0);
}
int icon(int n) {
    int r=integer();
    emit(OP_ICONST,r,n,0);
    return r;
}
int real(double n) {
    int r=temp(&tyDouble);
    code[emit(OP_DCONST,r,0,0)].real=n;
    return r;
}
int symbol_address(const char *name) {
    int r=icon(0);
    code[g.pc].ref=name;
    return r;
}
int slot(unsigned bytes) {
    if (bytes>67108864u-g.frame) fail("Большой кадр стека %s",g.name);
    int off=g.frame;
    g.frame+=(bytes+3)&~3u;
    return off;
}
int local(int off) {
    int p=integer();
    emit(OP_ADDI,p,g.base,off);
    return p;
}

void mark(int pos) {
    Instruction *i=code+pos;
    i->arg[i->op==OP_JMP?0:2]=g.pc+1;
}
void jump(int *chain) { *chain=emit(OP_JMP,*chain,0,0); }
void resolve(int chain) {
    while (chain) {
        int next=code[chain].arg[0];
        mark(chain);
        chain=next;
    }
}

int fetch(int p,int offset,Type *t) {
    if (record(t) || t->kind==TY_ARRAY || t->kind==TY_FUNC) {
        int result=integer();
        emit(OP_ADDI,result,p,offset);
        return result;
    }
    int r=temp(t);
    if (wide(t)) {
        emit(OP_LOAD32,r,p,offset);
        emit(OP_LOAD32,r+1,p,offset+4);
    } else if (float32(t)) {
        int bits=integer();
        emit(OP_LOAD32,bits,p,offset);
        emit(OP_FVALUE,r,bits,0);
        release(bits);
    } else {
        int size=type_size(t);
        int op=size==1?(is_unsigned(t)||is_bool(t)?OP_LOAD8:OP_LOAD8S):
            size==2?(is_unsigned(t)?OP_LOAD16:OP_LOAD16S):size==8?OP_LOADF64:OP_LOAD32;
        emit(op,r,p,offset);
    }
    return r;
}
void save(int p,int off,int r,Type *t) {
    if (record(t) || t->kind==TY_ARRAY) {
        int addr=p;
        if (off) {
            addr=integer();
            emit(OP_ADDI,addr,p,off);
        }
        int n=icon(type_size(t));
        emit(OP_MOVE,addr,r,n);
        release(n);
        if (off) release(addr);
    } else if (wide(t)) {
        emit(OP_STORE32,r,p,off);
        emit(OP_STORE32,r+1,p,off+4);
    } else if (float32(t)) {
        int bits=integer();
        emit(OP_FBITS,bits,r,0);
        emit(OP_STORE32,bits,p,off);
        release(bits);
    } else {
        int n=type_size(t);
        emit(n==1?OP_STORE8:n==2?OP_STORE16:n==8?OP_STOREF64:OP_STORE32,r,p,off);
    }
}
void clear(int p,int bytes) {
    int n=icon(bytes);
    emit(OP_FILL,p,g.z,n);
    release(n);
}
