/* Родитель на Lua передаёт документ и получает подтверждение после записи */
#include <pek_file.h>

static char raw[D2_CALL_MAX];

int main(void) {
    char path[256],msg[16];
    unsigned serial;
    if (pek_profile(path,"test","shared.bin",0)) return 1;
    int n=pek_read(path,&serial,raw);
    if (n!=3 || memcmp(raw,"a\0b",3)) return 2;
    if (d2_clip_get(msg,sizeof(msg))!=n || memcmp(raw,msg,n)) return 3;
    for (int i=0;i<200;i++) {
        int got=d2_receive(0,msg,sizeof(msg));
        if (!got) { d2_sleep_ms(4); continue; }
        if (got!=3 || memcmp(msg,"b\0a",3)) return 4;
        if (pek_save(path,msg,got,raw,n,serial)) return 5;
        if (d2_post(0,raw,n)) return 6;
        for (int j=0;j<200;j++) {
            if (d2_receive(0,msg,sizeof(msg))==1) return 0;
            d2_sleep_ms(4);
        }
        break;
    }
    return 7;
}
