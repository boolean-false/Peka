/* Ядро PekOS. Дисковод A, системный диск C и общие папки S и T */
#include "system.h"

Volume volumes[VOLUMES];
WorkingDir initial;
int boot_drive;
static unsigned invalid[VOLUMES];

int discover(int drive,d2_device *d) {
    int next=SHARED_S;
    for (unsigned i=0;!d2_device_at(i,d);i++) {
        if (drive<SHARED_S && d->kind==(drive==C?D2_DEV_HDD:D2_DEV_FDD)) return d->value?0:-19;
        if (d->kind==D2_DEV_SHARED && d->value && next++==drive) return 0;
    }
    return -19;
}

int refresh(int drive) {
    d2_device d;
    Volume *v=&volumes[drive];
    if (discover(drive,&d)) {
        v->online=0;
        initial.dirs[drive]=0;
        return -19;
    }
    if (drive>=SHARED_S) return share_sync(v,&d,0);
    if (v->online && v->disk.generation==d.generation) return 0;
    if (invalid[drive]==d.generation) return -61;
    initial.dirs[drive]=0;
    int err=fs_mount(v,&d);
    if (!err) initial.generation[drive]=d.generation;
    if (err==FS_INVALID) { invalid[drive]=d.generation; return -61; }
    return err;
}

int locate(WorkingDir *wd, const char *name, Location *out) {
    int drive=wd->drive;
    if (name[0] && name[1]==':') {
        drive=d2_drive_index(*name);
        if (drive<0) return -19;
        name+=2;
    }
    int err=refresh(drive);
    if (err) return err;
    out->v=&volumes[drive];
    /* На сменном носителе тот же номер каталога может обозначать другие файлы */
    if (wd->generation[drive]!=out->v->disk.generation) {
        wd->dirs[drive]=0;
        wd->generation[drive]=out->v->disk.generation;
    }
    out->dir=wd->dirs[drive];
    out->path=*name?name:".";
    return 0;
}

int lookup_path(WorkingDir *wd,const char *name,Location *out) {
    int err=locate(wd,name,out);
    if (err) return err;
    return fs_find(out->v,out->dir,out->path);
}

/* Пока игрок подтверждал операцию, файл мог открыть фоновый процесс */
int reformat(int drive,unsigned generation) {
    if (drive!=A && drive!=C) return FS_RO;
    d2_device disk;
    if (discover(drive,&disk) || disk.generation!=generation) return FS_CHANGED;
    const d2_device *device=&disk;
    Volume *v=&volumes[drive];
    if (v->disk.generation==device->generation && in_use(v,0,1)) return FS_BUSY;
    int err=fs_format(v,device);
    if (!err) {
        invalid[drive]=0;
        initial.dirs[drive]=0;
        initial.generation[drive]=device->generation;
    }
    return err;
}

/* До первой записи проверяем весь индекс и ядро. Загрузочный сектор пишется последним */
int write_image(int file,unsigned generation) {
    d2_device d;
    if (discover(A,&d) || d.generation!=generation) return FS_CHANGED;
    if (!(d.caps&D2_DISK_WRITABLE)) return FS_RO;
    Volume *v=&volumes[A];
    if (v->disk.generation==generation && in_use(v,0,1)) return FS_BUSY;
    Volume *src=malloc(sizeof(*src));
    if (!src) return FS_KERNEL_MEMORY;
    int err=fs_image(src,&volumes[C],file,d.value);
    if (err) { free(src); return err; }
    unsigned stored=fs_entry(&volumes[C],file)->size/D2_SECTOR_SIZE;
    v->online=0;
    v->disk=d;
    invalid[A]=generation;
    memset(v->buf,0,D2_SECTOR_SIZE);
    err=fs_io(v,D2_DISK_WRITE,0,1,v->buf);
    for (unsigned i=1;!err && i<stored;i+=D2_MAX_SECTORS) {
        unsigned n=stored-i;
        if (n>D2_MAX_SECTORS) n=D2_MAX_SECTORS;
        err=fs_io(src,D2_DISK_READ,i,n,v->buf);
        if (!err) err=fs_io(v,D2_DISK_WRITE,i,n,v->buf);
    }
    if (!err) err=fs_io(src,D2_DISK_READ,0,1,v->buf);
    if (!err) err=fs_io(v,D2_DISK_WRITE,0,1,v->buf);
    if (!err && d2_disk_flush(&d)<0) err=FS_IO;
    free(src);
    if (err) return err;
    invalid[A]=0;
    return refresh(A);
}

int main(void) {
    console_init();
    int source=d2_boot_device();
    if (!refresh(A) && (int)volumes[A].disk.handle==source) boot_drive=A;
    else if (!refresh(C) && (int)volumes[C].disk.handle==source) boot_drive=C;
    else {
        output("PekOS   Загрузочный том D2FS недоступен.\n",PINK);
        present(-1,-1);
        return 1;
    }
    initial.drive=boot_drive;
    wifi_init();
    return run_init();
}
