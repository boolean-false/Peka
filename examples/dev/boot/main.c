/* Первый экран своей системы. BIOS передаёт управление прямо сюда */
#include <d2_video.h>

static d2_cell screen[80*25];
static unsigned char blank[16],palette[48];

int main(void) {
    /* Запуск из редактора не должен перехватывать устройства у PekOS */
    if (d2_sys(D2_CALL,-1)==1) return 1;

    for (int i=0;i<80*25;i++) {
        screen[i].symbol=' ';
        screen[i].fg=0xfff4de;
        screen[i].bg=0x20363a;
    }
    const unsigned title[]={'P','e','k','a',' ','/',' ',0x41c,0x43e,0x451,' ',0x44f,0x434,0x440,0x43e};
    for (unsigned i=0;i<sizeof(title)/sizeof(*title);i++) {
        screen[2*80+3+i].symbol=title[i];
        screen[2*80+3+i].fg=0xf5b075|D2_BOLD;
    }

    /* Каждый символ идёт от клавиатуры прямо в видеопамять. Enter начинает строку */
    int pos=4*80+3;
    d2_text_mode(1);
    for (;;) {
        d2_unicode_screen(0,screen,blank,1,palette,pos%80,pos/80);
        int ch;
        while ((ch=d2_getkey())<=0) {
            if (d2_sys(D2_MACHINE_POWER,D2_POWER_BUTTON)==1) d2_sys(D2_MACHINE_POWER,D2_POWER_OFF);
            d2_sleep_ms(16);
        }
        if (ch==13) pos=(pos/80+1)*80+3;
        else if (ch==8 && pos%80>3) screen[--pos].symbol=' ';
        else if (ch>=32 && ch<0x110000) screen[pos++].symbol=ch;
        if (pos%80==0) pos+=3;
        if (pos>=80*25) pos=4*80+3;
    }
}
