/* Две программы D2B1 подряд. Вторую загружает ядро, файловая система не нужна */
#include <d2_boot.h>
#include <d2_video.h>
#include <d2_process.h>
#include <d2_usb.h>
#include "font.h"

static unsigned char binary[32*512];
static d2_mailbox mailbox;
enum { COLS=40, ROWS=15, WIDTH=COLS*8, HEIGHT=ROWS*16 };
static unsigned short cells[COLS*ROWS];
static const unsigned char palette[16][3]={{14,24,32},{231,238,235},{111,216,169}};

static int start(void) {
    d2_boot_record record;
    d2_device d;
    int source=d2_boot_device();
    for (unsigned i=0;;i++) {
        if (d2_device_at(i,&d)) return 1;
        if ((int)d.handle==source) break;
    }
    if (d2_read_boot_record(&d,&record)) return 2;
    unsigned next=record.first+(record.bytes+511)/512;
    if (d2_disk_read(&d,next,1,&record)!=1 || record.magic!=D2_BOOT_MAGIC ||
        record.version!=1 || record.first!=1 || !record.bytes || record.bytes>sizeof(binary)) return 3;
    unsigned n=(record.bytes+511)/512;
    if (d2_disk_read(&d,next+1,n,binary)!=(int)n) return 4;
    unsigned a=1,b=0;
    for (unsigned i=0;i<record.bytes;i++) { a=(a+binary[i])%65521; b=(a+b)%65521; }
    if ((a|(b<<16))!=record.checksum) return 5;
    if (d2_validate(binary,record.bytes)<=0) return 6;
    d2_task load={.op=D2_CREATE,.id=1,.address=D2_ADDR(binary),.bytes=record.bytes};
    if (d2_control(&load)) return 6;
    int answered=0;
    for (;;) {
        d2_task run={.op=D2_RUN,.id=1,.value=8192,.address=D2_ADDR(&mailbox),.bytes=sizeof(mailbox)};
        int state=d2_control(&run);
        if (state==D2_QUANTUM) continue;
        if (state==D2_EXIT) return !run.value && answered?0:7;
        if (state!=D2_REQUEST || mailbox.msg.op!=42 || mailbox.msg.input!=3 ||
            mailbox.data[0]!='O' || mailbox.data[1]!='K' || answered) return 8;
        d2_task grant={.op=D2_GRANT,.id=1,.rights=D2_IO_SERIAL};
        mailbox.data[0]='+';
        d2_task reply={.op=D2_REPLY,.id=1,.value=7,.address=D2_ADDR(mailbox.data),.bytes=1};
        if (d2_control(&grant) || d2_control(&reply)) return 9;
        answered=1;
    }
}

static void line(unsigned y,const char *s,int color) {
    unsigned i=COLS*y+3;
    while (*s) cells[i++]=glyph(*s++)|(color<<8);
}

static void usb_devices(void) {
    for (unsigned i=COLS*7;i<COLS*9;i++) cells[i]=0;
    d2_device d;
    for (unsigned i=0;!d2_device_at(i,&d);i++) {
        d2_info info;
        if (d.kind!=D2_DEV_USB || !d.caps || d.value<1 || d.value>2 || d2_describe(d.handle,&info)) continue;
        char text[38]="USB 1   ";
        text[4]='0'+d.value;
        for (int j=0;j<28 && info.model[j];j++) {
            char c=info.model[j];
            text[8+j]=c>='a' && c<='z'?c-32:c==':'?'/':c;
        }
        line(6+d.value,text,2);
    }
}

static int init_screen(int result) {
    unsigned pointer[9*9]={0};
    for (int i=0;i<9;i++) {
        pointer[9*4+i]=0xffa9d86f;
        pointer[9*i+4]=0xffa9d86f;
    }
    pointer[40]=0xffffffff;
    make_font();
    line(3,"D2   /   KERNEL SDK",1);
    line(5,result?"BOOT ERROR":"D2B1   +   IPC   +   SERIAL     OK",2);
    if (!result) line(10,"W  >  DRAW        ESC  >  BACK",1);
    return d2_charset(0,codes,CHARS) || d2_sprite(3,9,9,pointer) ||
           d2_pointer_sprite(3,4,4) || d2_pointer_mode(11,100);
}

static int title(void) {
    usb_devices();
    return d2_text_grid(0,COLS,ROWS,0,cells,font,CHARS,palette,-1,-1);
}

int main(void) {
    int result=start();
    d2_task stop={.op=D2_KILL,.id=1};
    d2_control(&stop);
    if (init_screen(result) || title()) return 10;
    if (result) return result;
    int drawing=0;
    for (;;) {
        int key,dirty=0;
        d2_usb_change event;
        if (!drawing && d2_usb_next(&event)>0) title();
        while ((key=d2_key_event())) {
            if (key==D2_SCAN_W && !drawing) {
                if (d2_video_mode(0,WIDTH,HEIGHT)) return 11;
                d2_rect(0,0,0,WIDTH,HEIGHT,0xff20180e);
                drawing=dirty=1;
            } else if (key==D2_SCAN_ESCAPE && drawing) {
                drawing=dirty=0;
                title();
            }
        }
        d2_mouse_event e;
        while (d2_mouse(&e)>0) {
            if (drawing && (e.buttons&D2_MOUSE_LEFT)) {
                d2_draw(0,e.x-4,e.y-4,3,255);
                dirty=1;
            }
        }
        if (dirty) d2_show(0);
        else d2_sleep_ms(20);
    }
}
