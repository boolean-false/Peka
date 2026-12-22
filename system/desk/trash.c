/* В корзине лежат сами объекты. Небольшие записи в .info хранят их полные пути */
#include "ui.h"
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

const char trash[]="C:/home/trash";
static const char info[]="C:/home/trash/.info";

int under(const char *path,const char *folder) {
    int n=strlen(folder);
    return !strncasecmp(path,folder,n) && (!path[n] || path[n]=='\\' || path[n]=='/');
}

int ensure_dir(const char *path,int final) {
    char dir[LINE];
    if (strlen(path)<3 || strlen(path)>=LINE) return FS_INVALID;
    strcpy(dir,path);
    for (char *p=dir+3;;p++) {
        if (*p=='\\' || *p=='/' || (final && !*p)) {
            char sep=*p;
            *p=0;
            struct stat st;
            int rc=0;
            if (stat(dir,&st)) rc=d2_request(D2_MKDIR,0,0,0,dir,strlen(dir)+1,0);
            else if (!(st.st_mode&0040000)) rc=FS_NOT_DIR;
            *p=sep;
            if (rc) return rc;
        }
        if (!*p) return 0;
    }
}

int in_trash(const char *path) {
    return under(path,trash) && path[strlen(trash)] && !under(path,info);
}

int trash_full(void) {
    d2_dirent e;
    int i=0;
    while ((i=d2_next(trash,i,&e))>0) if (strcasecmp(e.name,".info")) return 1;
    return 0;
}

static int record(const char *path,char *note) {
    if (!in_trash(path) || leaf(path)!=path+strlen(trash)+1) return FS_INVALID;
    return join_path(note,info,leaf(path));
}

void forget_origin(const char *path) {
    char note[LINE];
    if (!record(path,note)) unlink(note);
}

int origin(const char *path,char *out) {
    char note[LINE];
    if (record(path,note)) return FS_INVALID;
    FILE *f=fopen(note,"rb");
    if (!f) return -errno;
    unsigned n=fread(out,1,LINE,f);
    fclose(f);
    if (n<4 || n>=LINE) return FS_INVALID;
    out[n]=0;
    for (char *s=out;*s;s++) if (*s=='\\') *s='/';
    if (strlen(out)!=n || strncasecmp(out,"C:/",3) || under(out,trash) ||
        strchr(out+3,':')) return FS_INVALID;
    for (char *p=out+3;p;) {
        if (!*p || *p=='/' || !strcmp(p,".") || !strcmp(p,"..") ||
            !strncmp(p,"./",2) || !strncmp(p,"../",3)) return FS_INVALID;
        p=strchr(p,'/');
        if (p) p++;
    }
    return 0;
}

int trash_put(const char *path) {
    if (strncasecmp(path,"C:/",3) || under(path,trash) || under(trash,path)) return FS_INVALID;
    int rc=ensure_dir(info,1);
    if (rc) return rc;
    char target[LINE],note[LINE],buf[LINE];
    rc=join_path(target,trash,leaf(path));
    if (rc) return rc;
    struct stat s;
    if (!stat(target,&s)) {
        rc=unique_name(target,trash,leaf(path),0);
        if (rc) return rc;
    } else if (errno!=ENOENT) return -errno;
    if ((rc=record(target,note))) return rc;
    strcpy(buf,note);
    rc=d2_request(D2_DOCUMENT,0,0,0,buf,strlen(note)+1,LINE);
    if (rc<0 && rc!=FS_MISSING) return rc;
    rc=d2_request(D2_SAVE,0,0,0,path,strlen(path),0);
    if (rc) return rc;
    rc=move_file(path,target,0);
    if (rc) unlink(note);
    return rc;
}

int trash_restore(const char *path) {
    char target[LINE];
    int rc=origin(path,target);
    if (!rc) rc=ensure_dir(target,0);
    if (!rc) rc=move_file(path,target,0);
    if (!rc) forget_origin(path);
    return rc;
}

static d2_tree contents;

static void empty(const char *unused) {
    (void)unused;
    int rc=d2_tree_remove(trash,&contents,1);
    folder_changed();
    if (rc) error_box(rc);
}

void empty_trash(void) {
    d2_tree index;
    int rc=d2_tree_info(trash,&contents);
    if (rc==FS_MISSING) return;
    if (rc) { error_box(rc); return; }
    rc=d2_tree_info(info,&index);
    if (rc && rc!=FS_MISSING) { error_box(rc); return; }
    d2_dirent e;
    int i=0,n=0;
    while ((i=d2_next(trash,i,&e))>0) if (strcasecmp(e.name,".info")) n++;
    if (i<0) { error_box(i); return; }
    if (!n) return;
    unsigned bytes=contents.bytes-(rc?0:index.bytes);
    char question[192];
    snprintf(question,sizeof(question),"Очистить корзину?\nУдалить навсегда   %d %s   ·   %u Б",n,plural(n),bytes);
    confirm(question,"Очистить",empty);
}
