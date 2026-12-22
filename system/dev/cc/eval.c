#include "gen.h"

int address(Expr *e) {
    switch (e->kind) {
    case EX_VAR: {
        VarInfo *v=variable(e);
        if (v->reg) fail("%s: запрошен адрес регистровой переменной %s",g.name,symbol(v));
        return v->slot?local(v->slot-1):symbol_address(symbol(v));
    }
    case EX_STR: return symbol_address(literal_string(e));
    case EX_DEREF: return expr(e->unary.sub);
    case EX_MEMBER: {
        int p=expr(e->member.target);
        if (e->member.info->offset) emit(OP_ADDI,p,p,e->member.info->offset);
        return p;
    }
    case EX_COMPLIT: {
        int p=address(e->complit.var);
        clear(p,type_size(e->type));
        Vector *v=e->complit.inits;
        if (v) for (int i=0;i<v->len;i++) statement(v->data[i]);
        return p;
    }
    default: report(e->token,"У выражения нет адреса"); return 0;
    }
}

static int read_value(Expr *e) {
    if (e->kind==EX_VAR) {
        VarInfo *v=variable(e);
        if (v->reg) {
            int r=temp(v->type);
            copy(r,v->reg);
            return r;
        }
    }
    Type *t=e->type;
    if (t->kind==TY_ARRAY || t->kind==TY_FUNC || record(t)) return address(e);
    int member=e->kind==EX_MEMBER;
    int p=member?expr(e->member.target):address(e);
    int r=fetch(p,member?e->member.info->offset:0,t);
    release(p);
    return r;
}

static int assign(Expr *e) {
    Expr *dst=e->bop.lhs;
    int r=expr(e->bop.rhs);
    int reg=dst->kind==EX_VAR?variable(dst)->reg:0;
    if (reg) copy(reg,r);
    else {
        int member=dst->kind==EX_MEMBER;
        int p=member?expr(dst->member.target):address(dst);
        save(p,member?dst->member.info->offset:0,r,dst->type);
        release(p);
    }
    return r;
}

static int increment(Expr *e) {
    Expr *target=e->unary.sub;
    Type *t=target->type;
    int addr=0,reg=target->kind==EX_VAR?variable(target)->reg:0;
    if (!reg) addr=address(target);
    int r=reg?expr(target):fetch(addr,0,t);
    int post=e->kind>=EX_POSTINC,dec=(e->kind-EX_PREINC)&1;
    int before=0;
    if (post) {
        before=temp(t);
        copy(before,r);
    }
    if (is_flonum(t) || wide(t)) {
        int one=convert(icon(1),&tyInt,t);
        r=operation(dec?EX_SUB:EX_ADD,r,one,t);
    } else {
        int step=t->kind==TY_PTR?type_size(t->pa.ptrof):1;
        emit(OP_ADDI,r,r,dec?-step:step);
        r=convert(r,&tyInt,t);
    }
    if (reg) copy(reg,r);
    else { save(addr,0,r,t); release(addr); }
    if (post) { release(r); return before; }
    return r;
}

/* Любое условие оставляет ровно один переход для вызывающего кода */
int branch(Expr *e,int yes) {
    if (e->kind>=EX_EQ && e->kind<=EX_GT) {
        int a=expr(e->bop.lhs);
        int b=expr(e->bop.rhs);
        int at=compare(e->kind,a,b,e->bop.lhs->type,yes);
        release(a); release(b);
        return at;
    }
    int a=expr(e),b=0;
    if (is_flonum(e->type)) b=real(0);
    if (wide(e->type)) emit(OP_BOR,a,a,a+1);
    int at=emit(yes?OP_BNE:OP_BEQ,a,b?b:g.z,0);
    release(a); release(b);
    return at;
}

static int boolean_value(Expr *e) {
    int logical=e->kind==EX_LOGAND || e->kind==EX_LOGIOR;
    int test=e->kind!=EX_LOGAND;
    int r=icon(test);
    int a=branch(logical?e->bop.lhs:e,test);
    int b=logical?branch(e->bop.rhs,test):0;
    emit(OP_ICONST,r,!test,0);
    mark(a);
    if (b) mark(b);
    return r;
}
static int conditional(Expr *e) {
    int r=temp(e->type);
    int no=branch(e->ternary.cond,0);
    int a=expr(e->ternary.tval);
    copy(r,a); release(a);
    int done=emit(OP_JMP,0,0,0);
    mark(no);
    int b=expr(e->ternary.fval);
    copy(r,b); release(b);
    mark(done);
    return r;
}

static int binary(Expr *e) {
    int a=expr(e->bop.lhs);
    Expr *rhs=e->bop.rhs;
    Type *t=e->type;
    int k=e->kind;
    if (!wide(t) && !is_flonum(t) && rhs->kind==EX_FIXNUM) {
        int op=k==EX_ADD||k==EX_SUB?OP_ADDI:k==EX_MUL?OP_MULI:k==EX_BITAND?OP_ANDI:
               k==EX_LSHIFT?OP_SHLI:k==EX_RSHIFT?(is_unsigned(t)?OP_SHRI:OP_SARI):0;
        if (op) {
            unsigned n=rhs->fixnum;
            emit(op,a,a,k==EX_SUB?0u-n:n);
            return a;
        }
    }
    int b=expr(rhs);
    return operation(k,a,b,t);
}

int expr(Expr *e) {
    Type *t=e->type;
    switch (e->kind) {
    case EX_FIXNUM: {
        int r=temp(t);
        emit(OP_ICONST,r,(int)e->fixnum,0);
        if (wide(t)) emit(OP_ICONST,r+1,e->fixnum>>32,0);
        return r;
    }
    case EX_FLONUM: return real(float32(t)?(float)e->flonum:e->flonum);
    case EX_STR: return address(e);
    case EX_VAR: case EX_DEREF: case EX_MEMBER: case EX_COMPLIT: return read_value(e);
    case EX_ADD: case EX_SUB: case EX_MUL: case EX_DIV: case EX_MOD:
    case EX_BITAND: case EX_BITOR: case EX_BITXOR: case EX_LSHIFT: case EX_RSHIFT:
        return binary(e);
    case EX_EQ: case EX_NE: case EX_LT: case EX_LE: case EX_GE: case EX_GT:
    case EX_LOGAND: case EX_LOGIOR: return boolean_value(e);
    case EX_ASSIGN: return assign(e);
    case EX_COMMA: release(expr(e->bop.lhs)); return expr(e->bop.rhs);
    case EX_EXPECT: return expr(e->bop.lhs);
    case EX_POS: return expr(e->unary.sub);
    case EX_NEG: case EX_BITNOT: {
        if (is_flonum(t)) {
            int r=expr(e->unary.sub),minus=real(-1);
            emit(OP_DMUL,r,r,minus);
            release(minus);
            return r;
        }
        int a=convert(icon(e->kind==EX_NEG?0:-1),&tyInt,t);
        int b=expr(e->unary.sub);
        return operation(e->kind==EX_NEG?EX_SUB:EX_BITXOR,a,b,t);
    }
    case EX_PREINC: case EX_PREDEC: case EX_POSTINC: case EX_POSTDEC: return increment(e);
    case EX_REF: return address(e->unary.sub);
    case EX_CAST: return convert(expr(e->unary.sub),e->unary.sub->type,t);
    case EX_TERNARY: return conditional(e);
    case EX_FUNCALL: return invoke(e);
    case EX_BLOCK: {
        Vector *v=e->block->block.stmts;
        for (int i=0;v && i<v->len;i++) {
            Stmt *s=v->data[i];
            if (i==v->len-1 && s->kind==ST_EXPR) return expr(s->expr);
            statement(s);
        }
        return icon(0);
    }
    default: report(e->token,"Выражение недоступно на D2IR"); return 0;
    }
}
