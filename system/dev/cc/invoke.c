#include "gen.h"

static int builtin(const char *name,Expr *e) {
    Vector *args=e->funcall.args;
    if (!strcmp(name,"__d2_args")) {
        if (!g.va) report(e->token,"va_start вне функции с переменным числом аргументов");
        int r=integer();
        copy(r,g.va);
        return r;
    }
    if (!strcmp(name,"__d2_heap_base")) return symbol_address("@heap");
    if (!strcmp(name,"__d2_heap_size")) return symbol_address("@space");
    if (!strcmp(name,"d2_sys")) {
        if (args->len!=2) report(e->token,"d2_sys ожидает два аргумента");
        Expr *port=args->data[0];
        if (port->kind!=EX_FIXNUM || (uint64_t)port->fixnum>65535)
            report(e->token,"Требуется постоянный номер порта");
        if (port->fixnum==2) g.flags|=OBJ_SCREEN;
        int r=expr(args->data[1]);
        emit(OP_SYS,r,port->fixnum,r);
        return r;
    }
    static const char *names[]={
        "d2_move","d2_fill","__builtin_memcpy","__builtin_memmove","__builtin_memset",
        "__d2_exit","__builtin_trap","__d2_capture","__d2_unwind","__builtin_sqrt","__builtin_fabs",
        "__d2_math_sin","__d2_math_cos","__d2_math_tan","__d2_math_atan","__d2_math_ceil",
        "__d2_math_floor","__d2_math_atan2","__d2_math_pow",NULL
    };
    static const unsigned char ops[]={OP_MOVE,OP_FILL,OP_MOVE,OP_MOVE,OP_FILL,OP_HALT,OP_TRAP,OP_CAPTURE,
        OP_UNWIND,OP_SQRT,0,OP_SIN,OP_COS,OP_TAN,OP_ATAN,OP_CEIL,OP_FLOOR,OP_ATAN2,OP_POW};
    if (name[0]!='_' && name[0]!='d') return 0;
    int i=0;
    while (names[i] && strcmp(names[i],name)) i++;
    if (!names[i]) return 0;
    int op=ops[i];
    int count=op==OP_TRAP?0:op==OP_MOVE||op==OP_FILL?3:
              op==OP_UNWIND||op==OP_POW||op==OP_ATAN2?2:1;
    if (args->len!=count) report(e->token,"Неверное объявление встроенной функции");
    int a=count?expr(args->data[0]):icon(0);
    int b=count>1?expr(args->data[1]):0;
    int c=count>2?expr(args->data[2]):0;
    if (op==OP_HALT || op==OP_UNWIND || op==OP_MOVE || op==OP_FILL) emit(op,a,b,c);
    else if (op==OP_TRAP) emit(OP_TRAP,0,0,0);
    else if (op==OP_CAPTURE) {
        int r=integer(),saved=integer();
        /* longjmp восстанавливает регистры. Возвращаем и стек C */
        emit(OP_LOAD32,saved,g.z,4);
        emit(op,r,a,0);
        emit(OP_STORE32,saved,g.z,4);
        release(saved);
        release(a); a=r;
    } else if (op) emit(op,a,a,b);
    else {
        int z=real(0);
        int done=emit(OP_BGE,a,z,0);
        emit(OP_DSUB,a,z,a);
        mark(done);
        /* Привести -0 к +0 */
        emit(OP_DADD,a,a,z);
        release(z);
    }
    release(b); release(c);
    return a;
}

/* Числа long long идут парой слов, результат возвращается через первый указатель */
int helper(const char *name,int a,int b) {
    int off=slot(8);
    int w=window("iiiii",5);
    emit(OP_ADDI,w,g.base,off);
    copy(w+1,a); copy(w+3,b);
    code[emit(OP_CALL,w,0,w)].ref=name;
    for (int i=0;i<5;i++) release(w+i);
    int r=window("ii",2);
    g.pair[r]=1;
    emit(OP_LOAD32,r,g.base,off);
    emit(OP_LOAD32,r+1,g.base,off+4);
    return r;
}

static void variadic(Vector *args,int first,int target) {
    int start=g.frame;
    for (int j=first;j<args->len;j++) {
        Expr *arg=args->data[j];
        slot(type_size(arg->type));
    }
    int off=start;
    for (int j=first;j<args->len;j++) {
        Expr *arg=args->data[j];
        int r=expr(arg);
        save(g.base,off,r,arg->type);
        release(r);
        off+=(type_size(arg->type)+3)&~3u;
    }
    emit(OP_ADDI,target,g.base,start);
}

int invoke(Expr *e) {
    Expr *f=e->funcall.func;
    Type *type=get_callee_type(f->type);
    Vector *args=e->funcall.args;
    const char *name=NULL;
    if (f->kind==EX_VAR && f->type->kind==TY_FUNC) {
        name=symbol(variable(f));
        int r=builtin(name,e);
        if (r) return r;
    }
    char types[REGS];
    int count=signature(types,type);
    int fixed=type->func.params?type->func.params->len:0;
    if (args->len<fixed || (args->len!=fixed && !type->func.vaargs))
        report(e->token,"Для вызова нужен прототип с аргументами");
    int first=window(types,count),k=first,ret=0;
    Type *t=e->type;
    if (indirect_result(t)) {
        ret=slot(type_size(t));
        emit(OP_ADDI,k++,g.base,ret);
    }
    for (int j=0;j<fixed;j++) {
        Expr *arg=args->data[j];
        int r=expr(arg);
        Type *expected=type->func.params->data[j];
        if (g.pair[r]!=wide(expected) || g.types[r]!=regtype(expected))
            report(e->token,"Тип аргумента не совпадает с прототипом");
        copy(k,r);
        k+=1+wide(expected);
        release(r);
    }
    if (type->func.vaargs) variadic(args,fixed,k);
    int result=temp(indirect_result(t)?&tyInt:t);
    if (name) code[emit(OP_CALL,result,0,first)].ref=name;
    else {
        int fn=expr(f);
        const char *ref=prototype(types,count,regtype(t));
        code[emit(OP_CALLI,result,fn,first)].ref=ref;
        release(fn);
    }
    for (int j=0;j<count;j++) release(first+j);
    if (indirect_result(t)) {
        release(result);
        return record(t)?local(ret):fetch(g.base,ret,t);
    }
    return result;
}
