/* Диагностика ПК. Работает с шиной через тот же SDK, что и другие программы */
#include "panel.h"
#include "d2_boot.h"

static d2_u32 record[128];
static d2_u32 speed,memory,audio;
static d2_device drives[2];
enum { SIGNATURE=0x31573244 };
enum { ASK=1, DONE=2, OCCUPIED=-13, TOO_LARGE=-14 };

static void probe(void) {
    d2_device device;
    drives[0].value=drives[1].value=0;
    drives[0].generation=drives[1].generation=0;
    audio=0;
    for (unsigned i=0;d2_device_at(i,&device)==0;i++) {
        switch (device.kind) {
        case D2_DEV_CPU: speed=device.value; break;
        case D2_DEV_RAM: memory=device.value>>20; break;
        case D2_DEV_AUDIO: audio=device.caps; break;
        case D2_DEV_HDD: drives[0]=device; break;
        case D2_DEV_FDD: drives[1]=device; break;
        }
    }
}

/* Пишем только в пустой сектор или поверх собственной метки D2 */
static int stamp(d2_device *d, int write) {
    if (!d->value) return D2_NO_MEDIA;
    if (write && !(d->caps&D2_DISK_WRITABLE)) return D2_READ_ONLY;
    unsigned sector=d->value-1;
    if (d2_disk_read(d,sector,1,record)!=1) return D2_IO_ERROR;
    int empty=1;
    for (int i=0;i<128;i++) if (record[i]) empty=0;
    if (!empty) {
        if (record[0]!=SIGNATURE || record[4]!=(record[1]^record[2]^record[3])) return D2_READ_ONLY;
        for (int i=5;i<128;i++) if (record[i]) return D2_READ_ONLY;
    }
    if (!write) return empty ? 0 : 1;
    record[0]=SIGNATURE;
    record[1]=speed;
    record[2]=memory;
    record[3]++;
    record[4]=record[1]^record[2]^record[3];
    if (d2_disk_write(d,sector,1,record)!=1 || d2_disk_flush(d)) return D2_IO_ERROR;
    return 2;
}

/* До подтверждения сверяем все исходные байты и весь диапазон назначения.
   Повтор разрешён для уже совпадающих страниц после прерывания копирования */
static int copy_program(int selected, int commit) {
    static d2_boot_record header, destination;
    static unsigned data[4096],old[4096];
    d2_device *src=&drives[1-selected], *dst=&drives[selected];
    if (!src->value || !dst->value) return D2_NO_MEDIA;
    if (!(dst->caps&D2_DISK_WRITABLE)) return D2_READ_ONLY;
    int status=d2_read_boot_record(src,&header);
    if (status) return status;
    status=d2_read_boot_record(dst,&destination);
    if (status!=D2_EMPTY_RECORD)
        return status==0 || status==D2_BAD_RECORD ? OCCUPIED : status;
    unsigned left=header.bytes, a=1,b=0;
    if ((left+511)/512>dst->value-1) return TOO_LARGE;
    for (unsigned offset=0;left;) {
        unsigned bytes=left>sizeof(data)?sizeof(data):left;
        unsigned count=(bytes+511)/512;
        int n=d2_disk_read(src,header.first+offset,count,data);
        if (n!=(int)count) return n<0?n:D2_IO_ERROR;
        unsigned char *p=(unsigned char *)data;
        for (unsigned i=bytes;i<count*512;i++) p[i]=0;
        n=d2_disk_read(dst,1+offset,count,old);
        if (n!=(int)count) return n<0?n:D2_IO_ERROR;
        int same=1,empty=1;
        for (unsigned i=0;i<count*128;i++) {
            if (old[i]) empty=0;
            if (old[i]!=data[i]) same=0;
        }
        if (!empty && !same) return OCCUPIED;
        for (unsigned i=0;i<bytes;i++) {
            a+=p[i];
            if (a>=65521) a-=65521;
            b+=a;
            if (b>=65521) b-=65521;
        }
        if (commit && !same) {
            n=d2_disk_write(dst,1+offset,count,data);
            if (n!=(int)count) return n<0?n:D2_IO_ERROR;
        }
        offset+=count;
        left-=bytes;
    }
    if (header.checksum!=(a|(b<<16))) return D2_BAD_CHECKSUM;
    if (!commit) return ASK;
    /* Только полностью записанный образ становится загрузочным */
    if (d2_disk_flush(dst)) return D2_IO_ERROR;
    header.first=1;
    int n=d2_disk_write(dst,0,1,&header);
    if (n!=1) return n<0?n:D2_IO_ERROR;
    return d2_disk_flush(dst)?D2_IO_ERROR:DONE;
}

static const char *report(int code) {
    switch (code) {
        case DONE: return "ЗАПИСАНО   /   ПЕРЕЗАПУСТИТЕ ПК";
        case D2_NO_MEDIA: return "НУЖНЫ HDD И ДИСКЕТА";
        case D2_READ_ONLY: return "ДИСК ЗАЩИЩЕН ОТ ЗАПИСИ";
        case D2_EMPTY_RECORD: case D2_BAD_RECORD: return "НА ИСТОЧНИКЕ НЕТ ПРОГРАММЫ";
        case OCCUPIED: return "ДИСК ЗАНЯТ   /   ЗАПИСЬ ОТМЕНЕНА";
        case TOO_LARGE: return "ПРОГРАММА НЕ ПОМЕЩАЕТСЯ";
        case D2_NO_SPACE: return "НЕТ МЕСТА В МИРЕ";
        case D2_BAD_CHECKSUM: return "ОШИБКА КОНТРОЛЬНОЙ СУММЫ";
        case D2_STALE: return "ДИСКЕТА ЗАМЕНЕНА";
        default: return "ОШИБКА ДОСТУПА";
    }
}

static void draw(int selected, int state, int copy) {
    const d2_u32 dark=COLOR(0x101329), muted=COLOR(0x99a9d8), cream=COLOR(0xffeccd);
    const d2_u32 mint=COLOR(0x7dedda), orange=COLOR(0xffbc75), panel=COLOR(0x222944);
    rect(0,0,W,H,dark);
    rect(12,10,5,7,mint);
    text(24,10,"PEKA M1",cream);
    text(218,10,"ДИАГНОСТИКА",mint);
    line(12,25,296,panel);
    text(12,35,"ПРОЦЕССОР",muted);
    text(120,35,"ОЗУ / МИБ",muted);
    text(228,35,"ЗВУК",muted);
    text(12,49,"D2-",cream);
    number(30,49,speed,cream);
    number(120,49,memory,cream);
    text(228,49,(audio&D2_AUDIO_FM)?"PCM / FM":(audio?"PCM":"НЕТ"),cream);
    for (int i=0;i<2;i++) {
        int x=12+151*i;
        rect(x,69,145,35,selected==i?COLOR(0x215058):panel);
        if (selected==i) rect(x,69,2,35,mint);
        text(x+10,76,i?"2   ДИСКЕТА":"1   HDD",selected==i?mint:cream);
        if (!drives[i].value) text(x+10,90,"НЕТ НОСИТЕЛЯ",muted);
        else {
            number(x+10,90,drives[i].value>>1,cream);
            text(x+56,90,"КИБ",muted);
        }
    }
    rect(12,111,296,49,panel);
    if (!copy) text(22,120,"МЕТКА НОСИТЕЛЯ",muted);
    if (copy) {
        text(22,120,selected?"С HDD НА ДИСКЕТУ":"С ДИСКЕТЫ НА HDD",muted);
        if (copy==ASK) text(22,136,"ЗАПИСАТЬ ПРОГРАММУ   Y ДА   N НЕТ",orange);
        else text(22,136,report(copy),copy==DONE?mint:orange);
    } else if (state>0) {
        text(22,136,"D2-",cream);
        number(40,136,record[1],cream);
        number(82,136,record[2],cream);
        text(102,136,"МИБ",cream);
        text(157,136,"ЗАПИСЕЙ",muted);
        number(210,136,record[3],cream);
        if (state==2) text(228,120,"СОХРАНЕНО",mint);
    } else {
        const char *message=state==0?"ПУСТО":state==D2_NO_MEDIA?"НЕТ НОСИТЕЛЯ":
            state==D2_READ_ONLY?"СЕКТОР ЗАНЯТ":"ОШИБКА ДОСТУПА";
        text(22,136,message,orange);
    }
    text(12,174,"1 / 2  ДИСК",muted);
    text(96,174,"F  МЕТКА",mint);
    text(166,174,"3  ЗАПИСАТЬ ПРОГРАММУ",mint);
    line(12,190,296,panel);
}

int main(void) {
    unsigned previous=0, hdd=0, fdd=0;
    int selected=0, state=0, last=-1, copy=0, was_f=0;
    for (;;) {
        unsigned keys=d2_keyboard();
        unsigned pressed=keys&~previous;
        int f=d2_key_down(D2_SCAN_F), write=f && !was_f;
        was_f=f;
        previous=keys;
        if (pressed&D2_KEY_1) selected=0;
        if (pressed&D2_KEY_2) selected=1;
        probe();
        d2_device *d=&drives[selected];
        if (selected!=last || drives[0].generation!=hdd || drives[1].generation!=fdd ||
            write || (pressed&(D2_KEY_1|D2_KEY_2|D2_KEY_N))) {
            copy=0;
            state=stamp(d,write);
            last=selected;
            hdd=drives[0].generation;
            fdd=drives[1].generation;
        } else if (pressed&D2_KEY_3) {
            copy=copy_program(selected,0);
        } else if (copy==ASK && (pressed&D2_KEY_Y)) {
            copy=copy_program(selected,1);
        }
        draw(selected,state,copy);
        int result=d2_present();
        if (result && result!=D2_UNAVAILABLE) return 0;
        d2_sleep_ms(80);
    }
}
