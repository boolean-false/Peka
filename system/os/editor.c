/* Строчный редактор UTF-8. F2 публикует новый файл одной операцией D2FS */
#include "system.h"
#include <d2_document.h>
#include <d2_build.h>
#include <d2_app.h>

enum { HEIGHT=22 };
static Document doc;
static int error_line;
static d2_build report;
static char needle[LINE],original[D2_CALL_MAX],scratch[D2_CALL_MAX];
static int length,match=-1;
static unsigned generation;

static void build_log(const char *s) {
    output(s,PAPER);
    present(-1,-1);
}

static const char *compile(const char *path,int run) {
    clear(PAPER);
    build_log("Сборка    Ctrl+C  Прервать\n\n");
    int rc=build_file(path,&report,build_log);
    reset_input();
    if (rc) {
        if (report.line>0 && report.line<=doc.lines) {
            error_line=report.line;
            doc.caret=doc.first[error_line-1];
        }
        return *report.message?report.message:problem(rc);
    }
    if (!run) return report.message;
    d2_request(D2_TTY,D2_CLEAR,0,0,NULL,0,0);
    d2_app meta;
    if (d2_app_info(report.output,&meta) && meta.kind==D2_WINDOW)
        rc=d2_exec("DESK.D2",report.output,0);
    else rc=d2_run(report.output,"",D2_COMMAND,NULL,0);
    reset_input();
    if (rc<0) return problem(rc);
    char msg[100];
    snprintf(msg,sizeof(msg),"\nКод %d    Нажмите клавишу для возврата в редактор",rc);
    d2_request(D2_TTY,D2_OUTPUT,0,GRAY,msg,strlen(msg)+1,0);
    d2_request(D2_TTY,D2_MORE,0,0,NULL,0,0);
    return "Программа завершена";
}

static void draw(const char *path,const char *msg) {
    char title[128],pos[56];
    clear(ATTR(WHITE,BLUE));
    area(0,0,COLS,1,' ',ATTR(BLACK,PAPER));
    snprintf(title,sizeof(title),"Pek Edit    %.68s%s",path,doc.dirty?" *":"");
    at(1,0,title,ATTR(BLACK,PAPER));
    for (int i=0;i<HEIGHT && doc.top+i<doc.lines;i++) {
        int begin=doc_position(&doc,doc.top+i,doc.left);
        int end=doc.first[doc.top+i+1]-1;
        char saved=doc.text[end];
        doc.text[end]=0;
        at(1,1+i,doc.text+begin,error_line==doc.top+i+1?ATTR(BLACK,SKY):ATTR(WHITE,BLUE));
        if (match>=begin && match<end) {
            char save=doc.text[match];
            doc.text[match]=0;
            int x=1+cells_in(doc.text+begin);
            doc.text[match]=save;
            at(x,1+i,needle,ATTR(BLACK,MINT));
        }
        doc.text[end]=saved;
    }
    area(0,23,COLS,1,' ',ATTR(BLACK,PAPER));
    char note[224];
    const char *end=msg;
    for (int i=0;*end && i<54;i++) utf8_get(&end);
    snprintf(note,sizeof(note),"%.*s",(int)(end-msg),msg);
    at(1,23,note,ATTR(error_line?RED:BLACK,PAPER));
    snprintf(pos,sizeof(pos),"Стр %5d   Стл %5d",doc.number+1,doc.column+1);
    at(57,23,pos,ATTR(BLACK,PAPER));
    at(1,24,d2_source(path)?"F2 Записать   F4 Как...   Ctrl+F Найти   F5 Пуск   F7 Собрать   Esc Закрыть":
        "F2 Записать    F4 Сохранить как    Ctrl+F Найти    F3 Далее    Esc Закрыть",ATTR(ICE,BLUE));
    present(1+doc.column-doc.left,1+doc.number-doc.top);
}

static int read_document(const char *path,unsigned *token) {
    char cwd[LINE];
    if (path[1]!=':' && d2_getcwd(cwd,sizeof(cwd))<0) return FS_CHANGED;
    d2_drive disk;
    int drive=d2_drive_index(path[1]==':'?path[0]:cwd[0]);
    int rc=d2_disk_info(drive,&disk);
    if (rc<0) return rc;
    *token=disk.generation;
    strcpy(scratch,path);
    return d2_request(D2_DOCUMENT,0,0,0,scratch,strlen(path)+1,D2_CALL_MAX);
}

static int publish(char *path,int rename) {
    char name[LINE];
    if (rename) {
        if (prompt_bar("Сохранить как",name)<=0) return 0;
    } else strcpy(name,path);
    unsigned token=0;
    int n=read_document(name,&token);
    if (n<0 && n!=FS_MISSING) return n;
    if (!strcasecmp(name,path)) {
        if (token!=generation) return FS_CHANGED;
        if (n!=length || (n>0 && memcmp(original,scratch,n))) return FS_BUSY;
    } else if (n>=0) {
        draw(path,"Заменить существующий файл?  Y Да   Esc Отмена");
        int k=key();
        if (!d2_yes(k)) return 0;
    }
    int rc=d2_request(D2_SAVE,0,0,0,doc.text,doc.len,0);
    if (rc<0) return rc;
    strcpy(path,name);
    generation=token;
    length=doc.len;
    memcpy(original,doc.text,length);
    doc.dirty=0;
    return 1;
}

static const char *search(int again) {
    if (!again || !needle[0]) {
        char text[LINE];
        if (prompt_bar("Найти",text)<=0) return "Поиск отменён";
        strcpy(needle,text);
    }
    const char *found=strstr(doc.text+doc.caret,needle);
    if (!found) found=strstr(doc.text,needle);
    if (!found) return "Текст не найден";
    match=found-doc.text;
    doc.caret=match+strlen(needle);
    return "F3  Следующее совпадение";
}

static void editor(char *path) {
    if (strlen(path)>=LINE) { status(FS_LONG); return; }
    int err=read_document(path,&generation);
    if (err<0 && err!=FS_MISSING) { status(err); return; }
    int fresh=err==FS_MISSING;
    if (!fresh && memchr(scratch,0,err)) { output("Двоичный файл\n",YELLOW); return; }
    length=err;
    if (!fresh) memcpy(original,scratch,length);
    doc_init(&doc,scratch,fresh?0:err);
    const char *msg=fresh?"Новый файл":"UTF-8";
    for (;;) {
        doc_scroll(&doc,78,HEIGHT);
        if (!d2_key_count()) draw(path,msg);
        int k=key();
        msg="UTF-8";
        error_line=0;
        match=-1;
        if (k==6 || k==D2_F3) { msg=search(k==D2_F3); continue; }
        if (k==27) {
            if (!doc.dirty) break;
            draw(path,"Закрыть без сохранения?   Y   Да    Esc   Отмена");
            int answer=key();
            if (d2_yes(answer)) break;
            continue;
        }
        int build=d2_source(path) && (k==D2_F5 || k==D2_F7);
        if (build || k==D2_F2 || k==19 || k==D2_F4) {
            if (build && !doc.dirty && !fresh) { msg=compile(path,k==D2_F5); continue; }
            err=publish(path,k==D2_F4);
            if (err==FS_BUSY) msg="Файл изменился или занят. F4  Сохранить копию";
            else if (err==FS_CHANGED) msg="Носитель заменён. F4  Сохранить копию";
            else if (err<0) msg=problem(err);
            else if (!err) msg="Сохранение отменено";
            else { fresh=doc.dirty=0; msg=build?compile(path,k==D2_F5):"Записано"; }
        } else if (doc_key(&doc,k,HEIGHT)<0) msg="Файл достиг предела 32 КиБ";
    }
    clear(PAPER);
}

int main(void) {
    char path[LINE];
    if (d2_arguments(path,sizeof(path))<=0 || !strcmp(path,"/?")) { puts("edit file"); return 1; }
    unsigned n=strlen(path);
    if (n>1 && path[0]=='"' && path[n-1]=='"') {
        path[n-1]=0;
        memmove(path,path+1,n-1);
    }
    console_init();
    editor(path);
    return 0;
}
