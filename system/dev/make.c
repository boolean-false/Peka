/* D2FS не хранит время изменения. Запоминаем содержимое входов, команд и результата */
#include "args.h"
#include <ctype.h>
#include <sys/stat.h>

enum { FILES=1024, RULES=512, VARS=48, LINE=2048, DEPS=128 };
typedef struct File File;
typedef struct { unsigned a,b; } Sum;
typedef struct { Sum name,inputs,output; } Record;
typedef struct { char *name,*value; int fixed; } Var;
typedef struct { char *recipe; File **in; int count; } Rule;
struct File { char *name; int mark,exists; Sum sum; Rule *rule; };

static const char cache[]=".D2MAKE";
static File files[FILES],*goal;
static Var vars[VARS];
static Record records[RULES];
static unsigned count,nfiles,nvars,built,force;
static const char *path="Makefile";
static int line_no;

static Sum initial(void) { Sum s={2166136261u,5381}; return s; }
static int same(Sum x,Sum y) { return x.a==y.a && x.b==y.b; }
static Sum add(Sum s,unsigned n) {
    s.a=(s.a^n)*16777619u;
    s.b=((s.b<<5)|(s.b>>27))+n;
    return s;
}
static Sum text(Sum s,const char *name) {
    while (*name) s=add(s,(unsigned char)*name++);
    return add(s,0);
}
static Sum include_sum(Sum s,Sum other) { return add(add(s,other.a),other.b); }

static void check_file(File *node) {
    FILE *f=fopen(node->name,"rb");
    node->exists=f!=NULL;
    if (!f) return;
    static unsigned words[4096];
    Sum s=initial();
    unsigned n,total=0;
    while ((n=fread(words,1,sizeof(words),f))!=0) {
        total+=n;
        for (unsigned j=0;j<n/4;j++) s=add(s,words[j]);
        for (unsigned j=n&~3u;j<n;j++) s=add(s,((Byte *)words)[j]);
    }
    if (ferror(f) || fclose(f)) fail("Ошибка чтения %s",node->name);
    node->sum=add(s,total);
}

static void load(void) {
    FILE *f=fopen(cache,"rb");
    if (!f) return;
    unsigned h[2];
    if (fread(h,1,8,f)!=8 || h[0]!=0x314d3244 || h[1]>RULES ||
        fread(records,sizeof(Record),h[1],f)!=h[1] || fgetc(f)!=EOF)
        fail("Повреждён %s. Переместите файл и повторите сборку",cache);
    count=h[1];
    fclose(f);
}
static void save(void) {
    if (!built) return;
    Buffer b={0};
    number(&b,0x314d3244);
    number(&b,count);
    put(&b,records,count*sizeof(Record));
    publish(cache,b.p,b.n);
    free(b.p);
}
static Record *find_record(File *file) {
    Sum id=text(initial(),file->name);
    for (unsigned i=0;i<count;i++) if (same(records[i].name,id)) return records+i;
    /* В одном каталоге могут собираться разные проекты. Вытеснение старой
       записи приведёт только к повторной сборке цели */
    if (count==RULES) {
        count--;
        memmove(records,records+1,count*sizeof(Record));
        memset(records+count,0,sizeof(Record));
    }
    records[count].name=id;
    return records+count++;
}
static char *dup_text(const char *s) {
    char *p=zero(strlen(s)+1);
    return strcpy(p,s);
}
static File *file(const char *name) {
    if (!*name || !strcasecmp(name,cache)) fail("Недопустимое имя файла в %s",path);
    for (unsigned i=0;i<nfiles;i++) if (!strcasecmp(name,files[i].name)) return files+i;
    if (nfiles==FILES) fail("Больше %d файлов в проекте",FILES);
    File *p=files+nfiles++;
    p->name=dup_text(name);
    return p;
}
static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    int n=strlen(s);
    while (n && isspace((unsigned char)s[n-1])) s[--n]=0;
    return s;
}

static Var *var(const char *name) {
    for (unsigned i=0;i<nvars;i++) if (!strcmp(vars[i].name,name)) return vars+i;
    return NULL;
}
static void assign(char *name,char *value,int fixed) {
    if (!*name || strchr(name,' ')) fail("%s(%d): неверное имя переменной",path,line_no);
    Var *v=var(name);
    if (v && v->fixed && !fixed) return;
    if (!v) {
        if (nvars==VARS) fail("Много переменных");
        v=vars+nvars++;
        v->name=dup_text(name);
    }
    v->value=dup_text(value);
    v->fixed=fixed;
}
static int append(char *dst,int n,const char *s) {
    int len=strlen(s);
    if (len>=LINE-n) fail("Длинная строка в %s",path);
    memcpy(dst+n,s,len);
    return n+len;
}
static void expand(char *dst,const char *s,File *out) {
    int n=0;
    while (*s) {
        if (n>=LINE-1) fail("Длинная строка в %s",path);
        if (*s!='$') { dst[n++]=*s++; continue; }
        s++;
        if (*s=='(') {
            char name[80];
            const char *end=strchr(++s,')');
            if (!end || end-s>=80) fail("%s(%d): проверьте $(имя)",path,line_no);
            memcpy(name,s,end-s);
            name[end-s]=0;
            Var *v=var(name);
            if (!v) fail("Нет переменной %s",name);
            n=append(dst,n,v->value);
            s=end;
        } else if (*s=='$') dst[n++]='$';
        else if (out && *s=='@') n=append(dst,n,out->name);
        else if (out && (*s=='<' || *s=='^')) {
            Rule *rule=out->rule;
            for (int i=0;i<rule->count;i++) {
                if (i) n=append(dst,n," ");
                n=append(dst,n,rule->in[i]->name);
                if (*s=='<') break;
            }
        } else fail("%s(%d): проверьте подстановку",path,line_no);
        s++;
    }
    dst[n]=0;
}
static void parse(unsigned depth) {
    FILE *f=fopen(path,"r");
    if (!f) fail("Не открыть %s",path);
    char line[LINE],body[LINE],buf[BUFSIZ],*list[DEPS];
    File *target=NULL;
    setbuf(f,buf);
    while (fgets(line,sizeof(line),f)) {
        line_no++;
        if (strlen(line)>=LINE-1) fail("%s(%d): длинная строка",path,line_no);
        char *s=trim(line);
        if (!*s || *s=='#') continue;
        if (*line=='\t') {
            if (!target || target->rule->recipe) fail("%s(%d): нужна одна команда для цели",path,line_no);
            expand(body,s,target);
            target->rule->recipe=dup_text(body);
            continue;
        }
        if (!strncmp(s,"include ",8)) {
            if (depth>=6) fail("%s(%d): слишком много вложенных файлов",path,line_no);
            const char *parent=path;
            int pos=line_no;
            expand(body,trim(s+8),NULL);
            path=body;
            line_no=0;
            parse(depth+1);
            path=parent;
            line_no=pos;
            target=NULL;
            continue;
        }
        char *eq=strchr(s,'=');
        if (eq) {
            *eq++=0;
            expand(body,trim(eq),NULL);
            assign(trim(s),body,0);
            target=NULL;
            continue;
        }
        expand(body,s,NULL);
        char *sep=strchr(body,':');
        if (!sep) fail("%s(%d): ожидалась цель",path,line_no);
        *sep++=0;
        target=file(trim(body));
        if (target->rule) fail("Повторная цель %s",target->name);
        if (!goal) goal=target;
        Rule *r=target->rule=zero(sizeof(*r));
        r->count=arguments(sep,list,DEPS,1);
        r->in=zero(sizeof(File *)*r->count);
        for (int i=0;i<r->count;i++) r->in[i]=file(list[i]);
    }
    if (ferror(f) || fclose(f)) fail("Ошибка чтения %s",path);
}

static int command(const char *recipe) {
    char name[256],args[LINE];
    const char *end=recipe;
    while (*end && !isspace((unsigned char)*end)) end++;
    if (end-recipe>220 || !*recipe) fail("Недопустимое имя программы");
    memcpy(args,recipe,end-recipe);
    args[end-recipe]=0;
    const char *prefix=strchr(args,'/') || strchr(args,':')?"":"C:/APPS/DEV/BIN/";
    const char *suffix=strlen(args)>3 && !strcasecmp(args+strlen(args)-3,".d2")?"":".D2";
    snprintf(name,sizeof(name),"%s%s%s",prefix,args,suffix);
    while (*end && isspace((unsigned char)*end)) end++;
    if (strlen(end)>=256) fail("Для длинной команды используйте @файл");
    static char output[D2_CALL_MAX+1];
    int n=d2_run(name,end,D2_STREAM,output,D2_CALL_MAX);
    while (n>0) {
        fwrite(output,1,n,stdout);
        n=d2_request(D2_ANSWER,0,0,0,output,0,D2_CALL_MAX);
    }
    if (n==D2_ENDED) memcpy(&n,output,sizeof(n));
    return n;
}
static void build(File *node,int depth) {
    if (node->mark==2) return;
    if (node->mark || depth>64) fail("Цикл или глубокая зависимость у %s",node->name);
    node->mark=1;
    Rule *r=node->rule;
    if (!r) {
        check_file(node);
        if (!node->exists) fail("Нет файла или правила %s",node->name);
    } else {
        Sum s=text(initial(),r->recipe?r->recipe:"");
        for (int i=0;i<r->count;i++) {
            File *dep=r->in[i];
            build(dep,depth+1);
            s=include_sum(text(s,dep->name),dep->sum);
        }
        if (!r->recipe) node->sum=s;
        else {
            Record *rec=find_record(node);
            if (!force && same(rec->inputs,s)) check_file(node);
            if (!node->exists || !same(rec->output,node->sum)) {
                printf("  %s\n",node->name);
                int rc=command(r->recipe);
                if (rc) { save(); fail("%s   код %d",r->recipe,rc); }
                check_file(node);
                if (!node->exists) fail("Не создан %s",node->name);
                rec->inputs=s;
                rec->output=node->sum;
                built++;
            }
        }
    }
    node->mark=2;
}
int main(void) {
    char line[256],*args[32];
    int argc=command_line(line,args,32);
    const char *want=NULL;
    assign("CC","cc",0);
    assign("LD","ld",0);
    for (int i=0;i<argc;i++) {
        char *s=args[i],*eq=strchr(s,'=');
        if (!strcmp(s,"-B")) force=1;
        else if (!strcmp(s,"-f") && i+1<argc) path=args[++i];
        else if (eq) { *eq++=0; assign(s,eq,1); }
        else if (*s=='-' || want) {
            puts("MAKE [-B] [-f файл] [цель] [имя=значение]");
            return 1;
        } else want=s;
    }
    parse(0);
    if (want) goal=file(want);
    if (!goal) fail("Нет целей сборки");
    load();
    build(goal,0);
    save();
    if (built) printf("Собрано целей   %u\n",built);
    else puts("Изменений нет");
    return 0;
}
