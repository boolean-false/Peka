#ifndef PEK_FILE_H
#define PEK_FILE_H

#include <pek_app.h>

/* D2_DOCUMENT запоминает версию файла для ближайшего D2_SAVE в этом процессе */
static inline int pek_document(char *path,unsigned *serial) {
    if (serial) {
        d2_drive disk;
        int rc=d2_disk_info(d2_drive_index(*path),&disk);
        if (rc<0) return rc;
        *serial=disk.generation;
    }
    return d2_request(D2_DOCUMENT,0,0,0,path,strlen(path)+1,D2_CALL_MAX);
}

/* buffer вмещает D2_CALL_MAX байт */
static inline int pek_read(const char *name,unsigned *serial,void *buffer) {
    if (!buffer) return -22;
    int rc=pek_path(buffer,name);
    return rc<0?rc:pek_document(buffer,serial);
}

/* Отдельный буфер D2_CALL_MAX для повторного чтения */
static inline int pek_save_buffer(const char *name,const void *data,unsigned bytes,
                                  const void *original,unsigned length,unsigned serial,void *buffer) {
    if (bytes>D2_CALL_MAX || length>D2_CALL_MAX) return -36;
    if (!buffer || (bytes && !data)) return -22;
    int rc=pek_path(buffer,name);
    if (rc<0) return rc;
    unsigned current=0;
    int n=pek_document(buffer,original?&current:NULL);
    if (n<0 && n!=-2) return n;
    if (original && (n<0 || serial!=current || (unsigned)n!=length || memcmp(original,buffer,length)))
        return -116;
    return d2_request(D2_SAVE,0,0,0,data,bytes,0);
}

/* После редактирования передайте исходные байты и номер носителя из pek_read.
   С NULL разрешена замена без сравнения содержимого */
static inline int pek_save(const char *path,const void *data,unsigned bytes,
                           const void *original,unsigned length,unsigned serial) {
    void *buffer=malloc(D2_CALL_MAX);
    if (!buffer) return -12;
    int rc=pek_save_buffer(path,data,bytes,original,length,serial,buffer);
    free(buffer);
    return rc;
}

#endif
