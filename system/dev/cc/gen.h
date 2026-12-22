#ifndef D2_GEN_H
#define D2_GEN_H
#include "cc.h"
#include "ops.h"

enum { REGS=64, MAX_INS=4096, LEAVE=255 };
typedef struct {
    int op, arg[4];
    const char *ref;
    double real;
} Instruction;

typedef struct {
    const char *name;
    Type *result;
    char types[REGS+2],used[REGS+2],pair[REGS+2];
    int flags,regs,params,pc,z,base,va,frame;
    int breaks,continues;
    Table labels;
} Generator;
extern Generator g;
extern Instruction code[MAX_INS+1];

int wide(const Type *t);
int record(const Type *t);
int indirect_result(const Type *t);
int float32(const Type *t);
int regtype(const Type *t);
int window(const char *types,int n);
int temp(const Type *t);
int integer(void);
void release(int r);
int slot(unsigned size);
int local(int offset);
void copy(int r,int src);
int emit(int op,int a,int b,int c);
int icon(int n);
int real(double n);
int symbol_address(const char *name);
void mark(int pos);
void jump(int *chain);
void resolve(int chain);
int fetch(int p,int offset,Type *t);
void save(int p,int offset,int r,Type *t);
void clear(int p,int bytes);
void report(const Token *tok,const char *reason);
VarInfo *variable(Expr *e);
const char *symbol(VarInfo *v);
const char *literal_string(Expr *e);
int signature(char *buf,Type *type);
const char *prototype(const char *types,int n,int result);
void function(Function *fn);
void statement(Stmt *s);
int expr(Expr *e);
int address(Expr *e);
int branch(Expr *e,int yes);
int invoke(Expr *e);
int operation(int kind,int a,int b,Type *type);
int convert(int src,Type *from,Type *to);
int compare(int kind,int a,int b,Type *type,int yes);
int helper(const char *name,int a,int b);
#endif
