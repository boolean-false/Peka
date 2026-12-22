#include "gen.h"

typedef struct { int pc,chain; } Label;

static void discard(Expr *e) {
    if (e) release(expr(e));
}
static void finish(int r) {
    if (indirect_result(g.result) && r) save(1,0,r,g.result);
    emit(LEAVE,g.base,g.z,4);
    emit(OP_RET,r && !indirect_result(g.result)?r:g.z,0,0);
    release(r);
}

static void switch_body(Stmt *s) {
    int outer=g.breaks;
    g.breaks=0;
    int a=expr(s->switch_.value);
    Vector *cases=s->switch_.cases;
    for (int i=0;i<cases->len;i++) {
        Stmt *c=cases->data[i];
        if (!c->case_.value) continue;
        int b=expr(c->case_.value);
        c->case_.block_index=compare(EX_EQ,a,b,s->switch_.value->type,1);
        release(b);
    }
    release(a);
    if (s->switch_.default_) s->switch_.default_->case_.block_index=emit(OP_JMP,0,0,0);
    else jump(&g.breaks);
    statement(s->switch_.body);
    resolve(g.breaks);
    g.breaks=outer;
}

static void loop(Stmt *s) {
    int old_breaks=g.breaks,old_continues=g.continues;
    g.breaks=g.continues=0;
    int is_for=s->kind==ST_FOR,post=s->kind==ST_DO_WHILE;
    Expr *cond=is_for?s->for_.cond:s->while_.cond;
    if (is_for) discard(s->for_.pre);
    int top=g.pc+1;
    int leave=!post && cond?branch(cond,0):0;
    statement(is_for?s->for_.body:s->while_.body);
    resolve(g.continues);
    if (is_for) discard(s->for_.post);
    if (post) {
        Instruction *i=&code[branch(cond,1)];
        i->arg[i->op==OP_JMP?0:2]=top;
    } else emit(OP_JMP,top,0,0);
    if (leave) mark(leave);
    resolve(g.breaks);
    g.breaks=old_breaks;
    g.continues=old_continues;
}

void statement(Stmt *s) {
    if (!s) return;
    switch (s->kind) {
    case ST_EMPTY: break;
    case ST_EXPR: discard(s->expr); break;
    case ST_BLOCK: {
        Vector *v=s->block.stmts;
        if (v) for (int i=0;i<v->len;i++) statement(v->data[i]);
        break;
    }
    case ST_IF: {
        int no=branch(s->if_.cond,0);
        statement(s->if_.tblock);
        if (s->if_.fblock) {
            int done=emit(OP_JMP,0,0,0);
            mark(no);
            statement(s->if_.fblock);
            mark(done);
        } else mark(no);
        break;
    }
    case ST_CASE: mark(s->case_.block_index); statement(s->case_.stmt); break;
    case ST_SWITCH: switch_body(s); break;
    case ST_WHILE: case ST_DO_WHILE: case ST_FOR: loop(s); break;
    case ST_BREAK: jump(&g.breaks); break;
    case ST_CONTINUE: jump(&g.continues); break;
    case ST_GOTO: case ST_LABEL: {
        const Name *name=s->kind==ST_GOTO?s->goto_.label->ident:s->token->ident;
        Label *label=table_get(&g.labels,name);
        if (!label) {
            label=zero(sizeof(Label));
            table_put(&g.labels,name,label);
        }
        if (s->kind==ST_LABEL) {
            label->pc=g.pc+1;
            resolve(label->chain);
            statement(s->label.stmt);
        } else if (label->pc) emit(OP_JMP,label->pc,0,0);
        else jump(&label->chain);
        break;
    }
    case ST_VARDECL: {
        VarInfo *v=s->vardecl->varinfo;
        if (!is_local_storage(v)) break;
        if (v->local.init && (record(v->type) || v->type->kind==TY_ARRAY)) {
            int p=local(v->slot-1);
            clear(p,type_size(v->type));
            release(p);
        }
        statement(s->vardecl->init_stmt);
        break;
    }
    case ST_RETURN: finish(s->return_.val?expr(s->return_.val):0); break;
    default: report(s->token,"Оператор недоступен на D2IR");
    }
}

int signature(char *buf,Type *type) {
    const Vector *params=type->func.params;
    int n=0;
    if (indirect_result(type->func.ret)) buf[n++]='i';
    if (params) for (int i=0;i<params->len;i++) {
        Type *t=params->data[i];
        if (n>REGS-4) fail("Слишком много аргументов в %s",g.name);
        buf[n++]=regtype(t);
        if (wide(t)) buf[n++]='i';
    }
    if (type->func.vaargs) buf[n++]='i';
    return n;
}

static void locals(Function *fn) {
    int arg=1+indirect_result(g.result);
    for (int i=0;i<fn->scopes->len;i++) {
        Scope *s=fn->scopes->data[i];
        for (int j=0;j<s->vars->len;j++) {
            VarInfo *v=s->vars->data[j];
            if (!is_local_storage(v)) continue;
            Type *t=v->type;
            int param=(v->storage&VS_PARAM)!=0;
            if (t->kind==TY_FUNC) continue;
            if (t->kind==TY_ARRAY && t->pa.length<0) report(v->ident,"Нужен постоянный размер массива");
            if (!(v->storage&VS_REF_TAKEN) && !record(t) && t->kind!=TY_ARRAY && (param || g.regs<20)) {
                v->reg=param?arg:temp(t);
                if (wide(t)) g.pair[v->reg]=1;
            } else {
                v->slot=1+slot(type_size(t));
                if (param) save(g.base,v->slot-1,arg,t);
            }
            if (param) arg+=1+wide(t);
        }
    }
}

void function(Function *fn) {
    char params[REGS];
    g.result=fn->type->func.ret;
    g.params=signature(params,fn->type);
    window(params,g.params);
    if (fn->type->func.vaargs) g.va=g.params;
    table_init(&g.labels);
    g.z=integer();
    g.base=integer();
    int next=integer(),limit=integer();
    emit(OP_LOAD32,g.base,g.z,4);
    emit(OP_ADDI,next,g.base,0);
    code[emit(OP_ICONST,limit,0,0)].ref="@limit";
    emit(OP_BGEU,limit,next,6);
    emit(OP_TRAP,1,0,0);
    emit(OP_STORE32,next,g.z,4);
    release(next);
    release(limit);
    locals(fn);
    statement(fn->body_block);
    finish(is_flonum(g.result)?real(0):0);
    code[2].arg[2]=(g.frame+7)&~7;
}
