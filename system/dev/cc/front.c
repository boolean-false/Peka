#include "cc.h"

void compile(Input *in,const char *path,int argc,char **argv,int preprocess_only) {
    Source *source=cc_open(path);
    if (!source) fail("Нет файла %s",path);
    Source expanded={0};
    init_preprocessor(&expanded);
    static const char *constants[]={
        "__D2__=1","__ILP32__=1","__STDC__=1","__STDC_VERSION__=201112L",
        "__SIZEOF_POINTER__=4","__SIZEOF_INT__=4","__SIZEOF_LONG__=4",
        "__SIZEOF_LONG_LONG__=8","__SIZEOF_SIZE_T__=4","__UINTPTR_TYPE__=unsigned int",
        "__INTPTR_TYPE__=int","__SIZE_TYPE__=unsigned int","__PTRDIFF_TYPE__=int"
    };
    for (unsigned i=0;i<sizeof(constants)/sizeof(*constants);i++) define_macro(constants[i]);
    for (int i=1;i<argc;i++) {
        char *s=argv[i];
        if (*s!='-' || (s[1]!='I' && s[1]!='D' && s[1]!='U')) continue;
        char *arg=s[2]?s+2:argv[++i];
        if (s[1]=='I') add_inc_path(INC_NORMAL,arg);
        else if (s[1]=='D') define_macro(arg);
        else undef_macro(arg,NULL);
    }
#ifdef D2_GUEST
    add_inc_path(INC_SYSTEM,"C:/APPS/DEV/INCLUDE");
#endif
    static char prelude[]=
        "#define __d2join1(a,b) a##b\n#define __d2join(a,b) __d2join1(a,b)\n"
        "#define _Static_assert(test,msg) typedef char __d2join(__check_,__LINE__)[(test)?1:-1]\n";
    preprocess(cc_input(prelude,sizeof(prelude)-1),"<cc>");
    preprocess(source,path);
    if (preprocess_only) {
        in->p=(Byte *)expanded.data;
        in->len=expanded.size;
        return;
    }
    init_types();
    init_lexer();
    init_global();
    set_fixnum_size(FX_LONG,4,4);
    set_fixnum_size(FX_LLONG,8,4);
    static BuiltinExprProc function_name=proc_builtin_function_name;
    add_builtin_expr_ident("__func__",&function_name);
    add_builtin_expr_ident("__FUNCTION__",&function_name);
    Vector *decls=new_vector();
    static char builtins[]=
        "void *__builtin_memcpy(void *,const void *,unsigned);\n"
        "void *__builtin_memmove(void *,const void *,unsigned);\n"
        "void *__builtin_memset(void *,int,unsigned);\n"
        "double __builtin_sqrt(double);\ndouble __builtin_fabs(double);\n"
        "_Noreturn void __builtin_trap(void);\n";
    set_source_file(cc_input(builtins,sizeof(builtins)-1),"<cc>");
    parse(decls);
    set_source_file(&expanded,path);
    parse(decls);
    if (compile_error_count) exit(1);
    Buffer object={0};
    generate(&object,decls);
    in->path=path;
    in->p=object.p;
    in->len=object.n;
}
