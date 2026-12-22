#ifndef M1_SCREEN_H
#define M1_SCREEN_H

#include "d2.h"
#include "font.h"

enum { WIDTH=640, HEIGHT=400, BOLD=256 };
enum { BLACK, LIGHT, GRAY, WHITE, BLUE, PAPER, INK, COPPER };
static const d2_u8 palette[256][3]={
    {9,12,13}, {225,228,220}, {179,184,178}, {246,247,238},
    {16,36,104}, {195,198,199}, {16,18,36}, {222,110,56}
};

/* Буфер входит в раскладку ОЗУ. Начальные нули не увеличивают образ прошивки */
static d2_u8 screen[WIDTH*HEIGHT];

static void present(void) {
    d2_present_frame(WIDTH,HEIGHT,D2_INDEX8,screen,palette);
}

static void rect(int x,int y,int w,int h,int color) {
    int pos=(int)(__UINTPTR_TYPE__)screen+y*WIDTH+x;
    if (w==WIDTH) d2_fill(pos,color,w*h);
    else for (int i=0;i<h;i++,pos+=WIDTH) d2_fill(pos,color,w);
}

typedef __CHAR16_TYPE__ letter;

static int glyph(unsigned c) {
    if (c>=32 && c<127) return c-32;
    if (c>=0x410 && c<=0x44f) return 95+c-0x410;
    if (c==0x401 || c==0x451) return c==0x401?159:160;
    if (c>=0x2190 && c<=0x2193) return 161+c-0x2190;
    return '?'-32;
}

static void text(int x,int y,const letter *s,int color) {
    for (;*s && x<=WIDTH-8;s++,x+=8) {
        if (*s==' ') continue;
        const d2_u8 *rows=font[glyph(*s)];
        d2_u8 *pixel=screen+y*WIDTH+x;
        for (int k=0;k<16;k++,pixel+=WIDTH) {
            unsigned mask=rows[k];
            if (color&BOLD) mask|=mask>>1;
            for (int j=0;mask;j++,mask=(mask<<1)&255)
                if (mask&128) pixel[j]=(d2_u8)color;
        }
    }
}

static int number(int x,int y,unsigned n,int color) {
    letter digits[14];
    int i=13;
    digits[i]=0;
    do {
        if (i<13 && (13-i)%4==3) digits[--i]=' ';
        digits[--i]='0'+n%10;
        n/=10;
    } while (n);
    text(x,y,digits+i,color);
    return x+(13-i)*8;
}

#endif
