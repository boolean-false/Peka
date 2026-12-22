#include "boot.h"

static d2_u32 mix(d2_u32 a, d2_u32 b, int t) {
    int u = 256-t;
    int r = ((a&255)*u + (b&255)*t)>>8;
    int g = (((a>>8)&255)*u + ((b>>8)&255)*t)>>8;
    int blue = (((a>>16)&255)*u + ((b>>16)&255)*t)>>8;
    return RGB(r,g,blue);
}

static unsigned noise(unsigned n) {
    n ^= n >> 13;
    n *= 0x45d9f3bu;
    return n ^ (n >> 15);
}

static void sky(int phase) {
    for (int y=0; y<SPLIT; y++) {
        int step=y&~3;
        unsigned tint;
        if (y<52) tint=mix(COLOR(0x111332),COLOR(0x533a85),step*5);
        else if (y<92) tint=mix(COLOR(0x533a85),COLOR(0xf4798b),(step-52)*6);
        else tint=mix(COLOR(0xf4798b),COLOR(0xffc073),(step-92)*8);
        for (int x=0; x<W; x++) D2_PIXELS[y*W+x]=tint;
    }
    for (int i=0; i<145; i++) {
        unsigned v=noise(i+73);
        int x=v%W, y=(v>>12)%73;
        if (x<131 && y>13) continue;
        unsigned tint=((i+phase)&15)<3 ? COLOR(0xfff8d4) : COLOR(0x9489c6);
        dot(x,y,tint);
        if (i%24==0) {
            line(x-1,y,3,tint);
            dot(x,y-1,tint);
            dot(x,y+1,tint);
        }
    }
    for (int y=-38; y<=38; y++) {
        if (y>7 && (y&7)<(y>>3)) continue;
        unsigned tint=mix(COLOR(0xfff6b0),COLOR(0xff9269),(y+38)*3);
        for (int x=-38; x<=38; x++) {
            if (x*x+y*y<=38*38) dot(229+x,65+y,tint);
        }
    }
    for (int i=0; i<28; i++) {
        unsigned v=noise(108+i);
        int x=(v+phase/2)%380-60;
        int y=66+(v>>10)%45;
        int w=7+(v>>18)%61;
        line(x,y,w,COLOR(0xfe9a8b));
        if ((i&3)==0) line(x+6,y-1,w/2,COLOR(0xffbe94));
    }
}

static const d2_u8 ridge[] = {
    24,28,21,30,26,38,27,17,29,25,41,27,18,24,16,11,13,22,18,37,29,
    26,20,30,23,17,15,28,31,42,30,20,12,23,27,14,30,21,20,18,32,29
};

static void peaks(int shift, int base, unsigned lit, unsigned dark) {
    for (int x=0; x<W; x++) {
        int i=(x+shift)>>4, t=(x+shift)&15;
        int a=ridge[i], b=ridge[i+1];
        int top=base-(a*(16-t)+b*t)/16+((int)noise(x>>1)&3);
        int middle=top+((int)noise((x>>2)+41)&7)+3;
        for (int y=top; y<SPLIT; y++)
            dot(x,y,(y<middle && ((b>a) == (x<229))) ? lit : dark);
    }
}

static void lake(int phase) {
    for (int y=SPLIT; y<178; y++) {
        int depth=y-SPLIT;
        int pixel=1+(depth>>4);
        int across=((int)noise(y+phase/3)&15)-8;
        unsigned water=mix(COLOR(0x975080),COLOR(0x191938),depth*4);
        for (int x=0; x<W; x++) {
            int u=(x+across+W)%W;
            unsigned color=D2_PIXELS[(SPLIT-1-depth)*W+u];
            D2_PIXELS[y*W+x]=mix(color,water,125);
        }
        for (int i=0; i<9; i++) {
            unsigned k=noise(y*23+i+(phase>>2));
            int x=k%W;
            line(x,y,pixel+((k>>12)&7),water);
        }
        if (depth && (depth%3)!=0) {
            int half=(depth>>2)+2;
            line(229+across-half,y,half*2,COLOR(0xffae79));
        }
    }
}

static void fir(int x,int y,int h,unsigned color) {
    for (int i=0; i<h; i++) {
        int thick=1+(i/3)-(i%6)/2;
        if (thick<1) thick=1;
        line(x-thick,y-h+i,thick*2-1,color);
    }
    for (int i=0; i<6; i++) line(x-1,y+i,2,color);
}

static void shore(void) {
    unsigned black=COLOR(0x0c1027);
    for (int x=0; x<W; x++) {
        int d=x-180;
        int y=173-((d*d)>>10)-((int)noise(x>>2)&3);
        for (int j=y; j<H; j++) D2_PIXELS[j*W+x]=black;
        if (x%5==0) {
            int h=((d*d)>>10)+((int)noise(x)&15);
            fir(x,y+3,h,black);
        }
    }
    fir(23,148,60,black);
    fir(37,156,48,black);
    fir(4,148,71,black);
    fir(308,166,65,black);
    fir(292,166,45,black);
}

int main(void) {
    d2_putc('D'); d2_putc('2'); d2_putc(10);
    int phase=0;
    for (;;) {
        sky(phase);
        peaks(0,116,COLOR(0xff9989),COLOR(0xaa5386));
        peaks(167,128,COLOR(0xae578c),COLOR(0x603e81));
        peaks(261,142,COLOR(0x644684),COLOR(0x382d65));
        lake(phase);
        shore();
        title(phase);
        if (d2_present()) return 0;
        int keys=d2_buttons();
        if (!(keys&D2_ACTION)) phase=(phase+((keys&D2_LEFT)?-2:((keys&D2_RIGHT)?4:1)))&255;
    }
}
