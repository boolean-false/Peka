#include "gen.h"

/* Если старшие слова различны, знак учитываем только для них */
int compare(int kind,int a,int b,Type *t,int yes) {
    if (kind==EX_GT || kind==EX_LE) {
        int swap=a; a=b; b=swap;
        kind=kind==EX_GT?EX_LT:EX_GE;
    }
    int eq=kind==EX_EQ || kind==EX_NE;
    if (is_flonum(t) && !eq) {
        int direct=kind==EX_LT?OP_BLT:OP_BGE;
        if (yes) return emit(direct,a,b,0);
        emit(direct,a,b,g.pc+3);
        return emit(OP_JMP,0,0,0);
    }
    if (kind==EX_NE || kind==EX_GE) yes=!yes;
    int op=eq?OP_BEQ:is_unsigned(t)?OP_BLTU:OP_BLT;
    if (!wide(t)) return emit(yes?op:op+1,a,b,0);
    int r=icon(1);
    if (eq) {
        int diff=emit(OP_BNE,a+1,b+1,0);
        int same=emit(OP_BEQ,a,b,0);
        mark(diff);
        emit(OP_ICONST,r,0,0);
        mark(same);
    } else {
        int lt=emit(op,a+1,b+1,0);
        int gt=emit(OP_BNE,a+1,b+1,0);
        int ult=emit(OP_BLTU,a,b,0);
        mark(gt);
        emit(OP_ICONST,r,0,0);
        mark(lt); mark(ult);
    }
    release(r);
    return emit(yes?OP_BNE:OP_BEQ,r,g.z,0);
}

static void to_double(int d,int i,int uns) {
    emit(OP_ITOD,d,i,0);
    if (uns) {
        int done=emit(OP_BGE,i,g.z,0);
        int add=real(4294967296.0);
        emit(OP_DADD,d,d,add);
        release(add);
        mark(done);
    }
}
static void to_int(int i,int d,int uns) {
    if (!uns) { emit(OP_DTOI,i,d,0); return; }
    int half=real(2147483648.0);
    int low=emit(OP_BLT,d,half,0);
    emit(OP_DSUB,half,d,half);
    emit(OP_DTOI,i,half,0);
    emit(OP_ADDI,i,i,0x80000000u);
    int done=emit(OP_JMP,0,0,0);
    mark(low);
    emit(OP_DTOI,i,d,0);
    mark(done);
    release(half);
}

static void split(int r,int src,int uns) {
    int hi=temp(&tyDouble),lo=temp(&tyDouble),unit=real(4294967296.0);
    if (!uns) {
        int zero_d=real(0);
        int positive=emit(OP_BGE,src,zero_d,0);
        emit(OP_CEIL,src,src,0);
        mark(positive);
        release(zero_d);
    }
    emit(OP_DDIV,hi,src,unit);
    emit(OP_FLOOR,hi,hi,0);
    to_int(r+1,hi,uns);
    emit(OP_DMUL,hi,hi,unit);
    emit(OP_DSUB,lo,src,hi);
    to_int(r,lo,1);
    release(hi); release(lo); release(unit);
}

int convert(int src,Type *from,Type *to) {
    if (to->kind==TY_VOID) { release(src); return icon(0); }
    if (is_bool(to) && !is_bool(from)) {
        int r=icon(1),z=temp(from);
        if (is_flonum(from)) code[emit(OP_DCONST,z,0,0)].real=0;
        else {
            emit(OP_ICONST,z,0,0);
            if (wide(from)) emit(OP_ICONST,z+1,0,0);
        }
        int yes=compare(EX_NE,src,z,from,1);
        emit(OP_ICONST,r,0,0);
        mark(yes);
        release(src); release(z);
        return r;
    }
    int r=src;
    if (is_flonum(to)) {
        if (!is_flonum(from)) {
            r=temp(to);
            to_double(r,wide(from)?src+1:src,is_unsigned(from));
            if (wide(from)) {
                int unit=real(4294967296.0);
                emit(OP_DMUL,r,r,unit);
                to_double(unit,src,1);
                emit(OP_DADD,r,r,unit);
                release(unit);
            }
            release(src);
        }
        if (float32(to)) emit(OP_FROUND,r,r,0);
        return r;
    }
    if (is_flonum(from)) {
        r=temp(to);
        if (wide(to)) split(r,src,is_unsigned(to));
        else to_int(r,src,is_unsigned(to));
        release(src);
    } else if (wide(to) && !wide(from)) {
        r=temp(to);
        emit(OP_MOV,r,src,0);
        if (is_unsigned(from)) emit(OP_ICONST,r+1,0,0);
        else emit(OP_SARI,r+1,src,31);
        release(src);
    } else if (!wide(to) && wide(from)) {
        g.pair[src]=0;
        release(src+1);
    }
    if (is_fixnum(to) && type_size(to)<4 && !is_bool(to)) {
        int bits=8*type_size(to);
        if (is_unsigned(to)) emit(OP_ANDI,r,r,(1<<bits)-1);
        else {
            emit(OP_SHLI,r,r,32-bits);
            emit(OP_SARI,r,r,32-bits);
        }
    }
    return r;
}

static void shift(int op,int r,int a,int b) {
    /* У двух половин сдвига на 32 разный смысл. Отдельно обходим случай n=0 */
    int boundary=icon(32),x=integer();
    int big=emit(OP_BGEU,b,boundary,0);
    int left=op==OP_SHL;
    int low=left?0:1,high=1-low;
    emit(op,r+low,a+low,b);
    emit(left?OP_SHL:OP_SHR,r+high,a+high,b);
    int done=emit(OP_BEQ,b,g.z,0);
    emit(OP_SUB,x,boundary,b);
    emit(left?OP_SHR:OP_SHL,x,a+low,x);
    emit(OP_BOR,r+high,r+high,x);
    int end=emit(OP_JMP,0,0,0);
    mark(big);
    emit(OP_SUB,x,b,boundary);
    emit(op,r+high,a+low,x);
    if (op==OP_SAR) emit(OP_SARI,r+low,a+1,31);
    else emit(OP_ICONST,r+low,0,0);
    mark(done); mark(end);
    release(boundary); release(x);
}

static int pair_op(int op,int a,int b,Type *t) {
    if (op==OP_DIV || op==OP_UDIV || op==OP_REM || op==OP_UREM) {
        return helper(op==OP_DIV?"__div64":op==OP_UDIV?"__udiv64":
                      op==OP_REM?"__rem64":"__urem64",a,b);
    }
    int r=temp(t);
    if (op==OP_SHL || op==OP_SHR || op==OP_SAR) shift(op,r,a,b);
    else {
        emit(op,r,a,b);
        if (op==OP_MUL) {
            int x=integer();
            emit(OP_MULHU,r+1,a,b);
            emit(OP_MUL,x,a+1,b);
            emit(OP_ADD,r+1,r+1,x);
            emit(OP_MUL,x,a,b+1);
            emit(OP_ADD,r+1,r+1,x);
            release(x);
        } else {
            emit(op,r+1,a+1,b+1);
            if (op==OP_ADD || op==OP_SUB) {
                int skip=op==OP_ADD?emit(OP_BGEU,r,a,0):emit(OP_BGEU,a,b,0);
                emit(OP_ADDI,r+1,r+1,op==OP_ADD?1:-1);
                mark(skip);
            }
        }
    }
    return r;
}

int operation(int kind,int a,int b,Type *t) {
    static const int ops[]={OP_ADD,OP_SUB,OP_MUL,OP_DIV,OP_REM,OP_BAND,OP_BOR,OP_BXOR,OP_SHL,OP_SAR};
    int op=ops[kind-EX_ADD];
    if (is_unsigned(t)) {
        if (op==OP_DIV) op=OP_UDIV;
        if (op==OP_REM) op=OP_UREM;
        if (op==OP_SAR) op=OP_SHR;
    }
    int r;
    if (wide(t)) r=pair_op(op,a,b,t);
    else {
        if (is_flonum(t)) op=OP_DADD+(kind-EX_ADD);
        r=temp(t);
        emit(op,r,a,b);
        if (float32(t)) emit(OP_FROUND,r,r,0);
    }
    release(a);
    release(b);
    return r;
}
