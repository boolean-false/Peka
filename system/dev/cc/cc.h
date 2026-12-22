#ifndef CC_H
#define CC_H
#include "config.h"
#include "object.h"
#include "ast.h"
#include "type.h"
#include "var.h"
#include "table.h"
#include "util.h"
#include "fe_misc.h"
#include "initializer.h"
#include "cc_misc.h"
#include "lexer.h"
#include "parser.h"
#include "preprocessor.h"
void generate(Buffer *out,Vector *decls);
void compile(Input *in,const char *path,int argc,char **argv,int preprocess_only);
#endif
