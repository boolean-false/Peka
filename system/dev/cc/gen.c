/* Сериализация секций. Таблицу операндов получаем из vm/isa.lua */
#define D2_ENCODER
#include "gen.h"

static Buffer *object,body,fix;
static unsigned refs;
static int serial;
static Table prototypes;

VarInfo *variable(Expr *e) {
    Scope *scope=NULL;
    VarInfo *v=scope_find(e->var.scope,e->var.name,&scope);
    if (!v) report(e->token,"Неизвестная переменная");
    if (!is_global_scope(scope) && (v->storage&VS_STATIC)) v=v->static_.svar;
    return v;
}
const char *symbol(VarInfo *v) {
    if (!v->symbol) {
        const Name *n=v->ident->ident;
        v->symbol=cc_copy(n->chars,n->bytes);
    }
    return v->symbol;
}

static void section(const char *name,int flags,unsigned size) {
    addstr(object,name);
    byte(object,flags);
    number(object,size);
    number(object,body.n);
    number(object,refs);
    put(object,body.p,body.n);
    put(object,fix.p,fix.n);
    body.n=fix.n=refs=0;
}

static void reference(unsigned off,const char *name) {
    refs++;
    number(&fix,off);
    addstr(&fix,name);
}
static void padding(void *data,int align) {
    (void)data;
    while (body.n%align) byte(&body,0);
}
static void value(void *data,const Type *t,Expr *var,int64_t offset) {
    (void)data;
    unsigned n=type_size(t);
    if (var) {
        if (n<4) report(var->token,"Адрес не помещается в поле");
        reference(body.n,symbol(variable(var)));
    }
    put(&body,&offset,n);
}
static void string_data(void *data,Expr *e,size_t size) {
    (void)data;
    unsigned n=e->str.len*(e->str.kind==STR_CHAR?1:4);
    put(&body,e->str.buf,n>size?size:n);
    while (n++<size) byte(&body,0);
}
const char *literal_string(Expr *e) {
    char name[32];
    snprintf(name,sizeof(name),"$str%d",++serial);
    string_data(NULL,e,e->str.len*(e->str.kind==STR_CHAR?1:4));
    section(name,OBJ_LOCAL,body.n);
    return cc_copy(name,strlen(name));
}

static int flags_of(VarInfo *v) {
    return (v->storage&VS_STATIC?OBJ_LOCAL:0)|(v->storage&VS_WEAK?OBJ_WEAK:0);
}
static void globals(Vector *vars) {
    static const ConstructInitialValueVTable hooks={padding,value,string_data};
    for (int i=0;i<vars->len;i++) {
        VarInfo *v=vars->data[i];
        if ((v->storage&(VS_EXTERN|VS_TYPEDEF|VS_ENUM_MEMBER)) || v->type->kind==TY_FUNC) continue;
        if (v->global.init) construct_initial_value(v->type,v->global.init,&hooks,NULL);
        unsigned size=type_size(v->type);
        if (body.n>size) fail("Данные выходят за границу %s",symbol(v));
        if (!refs) while (body.n && !body.p[body.n-1]) body.n--;
        section(symbol(v),flags_of(v),size);
    }
}

/* Прототип для calli содержит только сигнатуру и ловушку */
const char *prototype(const char *types,int n,int result) {
    char text[REGS+4]={'$',(char)result};
    memcpy(text+2,types,n);
    const Name *key=alloc_name(text,text+n+2,true);
    const char *name=table_get(&prototypes,key);
    if (name) return name;
    name=cc_copy(text,n+2);
    table_put(&prototypes,key,(void *)name);
    byte(&body,n?n:1); byte(&body,n); byte(&body,result); word(&body,1);
    if (n) put(&body,types,n);
    else byte(&body,'i');
    byte(&body,OP_TRAP);
    number(&body,0);
    section(name,OBJ_CODE|OBJ_LOCAL|OBJ_V3,body.n);
    return name;
}

static void encode(void) {
    /* У функций без стека убираем пролог и восстановление SP */
    static unsigned short pc[MAX_INS+2];
    int count=0,start=g.frame?1:7;
    for (int j=start;j<=g.pc;j++) {
        pc[j]=count+1;
        if (g.frame || code[j].op!=LEAVE) count++;
    }
    byte(&body,g.regs);
    byte(&body,g.params);
    byte(&body,regtype(g.result));
    word(&body,count);
    put(&body,g.types+1,g.regs);
    for (int j=start;j<=g.pc;j++) {
        Instruction *i=code+j;
        int op=i->op;
        if (op==LEAVE) {
            if (!g.frame) continue;
            op=OP_STORE32;
        }
        if (op>LAST_V3) g.flags|=OBJ_V4;
        else if (op>LAST_V2) g.flags|=OBJ_V3;
        byte(&body,op);
        const char *form=forms[op];
        for (int k=0;form[k];k++) {
            int v=i->arg[k];
            switch (form[k]) {
            case 'p':
                if (v<start || v>g.pc) fail("Неверная метка в %s",g.name);
                word(&body,pc[v]);
                break;
            case 'f':
                reference(body.n|SHORT_FIX,i->ref);
                word(&body,0);
                break;
            case 'k':
                if (i->ref) reference(body.n,i->ref);
                number(&body,v);
                break;
            case 'n': put(&body,&i->real,8); break;
            default:
                if (v<=0 || v>g.regs || (form[k]!='r' && form[k]!=g.types[v]))
                    fail("%s: неверный регистр %d в команде %d (%d)",g.name,v,j,op);
                byte(&body,v);
            }
        }
    }
    section(g.name,g.flags|OBJ_CODE,body.n);
}

void generate(Buffer *out,Vector *decls) {
    object=out;
    table_init(&prototypes);
    put(out,"D2O1",4);
    for (int i=0;i<decls->len;i++) {
        Declaration *d=decls->data[i];
        if (d->kind!=DCL_DEFUN) fail("Вставки asm недоступны на D2IR");
        Function *fn=d->defun.func;
        if (!fn->body_block) continue;
        VarInfo *v=scope_find(global_scope,fn->ident->ident,NULL);
        if (is_function_omitted(v,fn->attributes)) continue;
        memset(&g,0,sizeof(g));
        g.name=symbol(v);
        g.flags=flags_of(v);
        function(fn);
        encode();
        globals(fn->static_vars);
    }
    globals(global_scope->vars);
    byte(out,0);
}
