#include "boot.h"

/* Пять вертикальных столбцов на букву. Младший бит находится сверху */
static const d2_u8 font[] = {
    126,9,9,9,126,  127,73,73,73,54,  62,65,65,65,65,
    127,65,65,65,62,  127,73,73,73,65,  127,9,9,9,1,
    62,65,73,73,121,  127,8,8,8,127,  65,65,127,65,65,
    32,64,64,64,63,  127,8,20,34,65,  127,64,64,64,64,
    127,2,12,2,127,  127,4,8,16,127,  62,65,65,65,62,
    127,9,9,9,6,  62,65,81,33,94,  127,9,25,41,70,
    70,73,73,73,49,  1,1,127,1,1,  63,64,64,64,63,
    31,32,64,32,31,  127,32,24,32,127,  99,20,8,20,99,
    7,8,112,8,7,  97,81,73,69,67,  98,81,73,73,70
};

static void text(int x, int y, const char *s, int k, d2_u32 color) {
    for (; *s; s++, x+=6*k) {
        if (*s==' ') continue;
        int idx = *s=='2' ? 26 : *s-'A';
        for (int c=0; c<5; c++) {
            int bits = font[idx*5+c];
            for (int row=0; row<7; row++) {
                if ((bits>>row)&1) {
                    for (int j=0; j<k; j++) line(x+c*k,y+row*k+j,k+(k>1),color);
                }
            }
        }
    }
}

void title(int phase) {
    const d2_u32 ink = COLOR(0x171632);
    text(18,23,"PEKA",3,ink);
    text(18,50,"D2",3,ink);
    text(16,20,"PEKA",3,COLOR(0xfff5df));
    text(16,47,"D2",3,COLOR(0xffcd6b));
    for (int x=0; x<3; x++) {
        unsigned tint=x==0 ? COLOR(0xff9975) : (x==1 ? COLOR(0xff7270) : COLOR(0xe65681));
        for (int j=0; j<21; j++) line(80+13*x-j/3,47+j,9,tint);
    }
    text(16,178,"D2IR",1,COLOR(0xfff5df));
    text(50,178,"ONLINE",1,COLOR(0x6aede2));
    if ((phase&16)==0) line(89,184,5,COLOR(0x6aede2));
}
