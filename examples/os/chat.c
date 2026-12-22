#include "../../system/os/system.h"
#include "../../system/os/netio.h"

enum { ROW_COUNT=15, WIDTH=60 };
typedef struct { char text[LINE]; int mine; } Message;
static Message rows[ROW_COUNT];
static int count;

static void append(const char *text,int mine) {
    if (count==ROW_COUNT) {
        memmove(rows,rows+1,(ROW_COUNT-1)*sizeof(*rows));
        count--;
    }
    strcpy(rows[count].text,text);
    rows[count++].mine=mine;
}

static void draw(const char *peer,const char *line) {
    clear(BLACK);
    banner(BLACK,"Чат");
    for (int i=0;i<count;i++) {
        at(3,i+4,rows[i].mine?"Вы":peer,rows[i].mine?MINT:SKY);
        at(17,i+4,rows[i].text,WHITE);
    }
    area(3,20,74,1,0x2500,GRAY);
    at(3,21,">",MINT);
    at(5,21,line,WHITE);
    at(3,23,"Enter   Отправить",GRAY);
    at(41,23,peer,SKY);
    at(64,23,"Esc   Выйти",GRAY);
    present(5+cells_in(line),21);
}

static int chat(int fd,const char *peer,int hosting) {
    (void)hosting;
    char line[LINE]={0},received[LINE];
    int len=0,dirty=1;
    for (;;) {
        if (dirty) { draw(peer,line); dirty=0; }
        int ready=d2_net_wait(fd,D2_NET_IN,d2_key_count()?0:32);
        if (ready<0) return ready;
        if (ready) {
            unsigned char size=0;
            int rc=net_exact(fd,&size,1,0);
            if (rc) return rc;
            if (!size) return -71;
            rc=net_exact(fd,received,size,0);
            if (rc) return rc;
            received[size]=0;
            for (int i=0;i<size;i++) if ((unsigned char)received[i]<32) return -71;
            if (cells_in(received)>WIDTH) return -71;
            append(received,0);
            dirty=1;
        }
        int ch;
        while ((ch=d2_getkey())>0) {
            if (ch==27 || ch==3) return 0;
            if (ch==13 && len) {
                unsigned char size=len;
                int rc=net_exact(fd,&size,1,1);
                if (!rc) rc=net_exact(fd,line,len,1);
                if (rc) return rc;
                append(line,1);
                line[len=0]=0;
            } else if (ch==8 && len) {
                do len--; while (len && (line[len]&192)==128);
                line[len]=0;
            } else if (ch>=32 && ch<=0x10ffff && len+4<LINE && cells_in(line)<WIDTH) {
                len+=utf8_put(line+len,ch);
                line[len]=0;
            }
            dirty=1;
        }
    }
}

int main(void) {
    return net_screen("CHAT","Чат",7411,"D2C1",chat);
}
