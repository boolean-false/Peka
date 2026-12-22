// @fullscreen
/* Одна панорама на двух видеовыходах. При отключении второго монитора обе половины видны на первом */
#include <d2_video.h>
#include <math.h>
#include <string.h>

enum { W=320,H=200 };
static unsigned char canvas[H][W];
static const unsigned char colors[256][3]={
    {14,26,38},{19,39,58},{23,57,78},{28,79,99},{47,127,138},
    {117,190,189},{212,231,207},{249,228,184},{255,169,92},{215,104,75}
};

static void panorama(int side,int small,int pos) {
    int w=small?160:W,h=small?100:H,left=small?side*w:0,top=small?50:0;
    for (int i=0;i<w;i++) {
        int x=(side*w+i)*(1+small);
        int height=101+19*sin(x*.047)+14*cos(x*.021);
        int ridge=135+18*cos(x*.029)+15*sin(x*.02);
        for (int j=0;j<h;j++) {
            int y=j*(1+small);
            int c=y/18+1;
            if ((x-320)*(x-320)+(y-107)*(y-107)<3200) c=8;
            if (y>height) c=3;
            if (y>ridge) c=1;
            if (y>151) c=(x*17+y*31)%221<24?4:2;
            if (y>151 && (x-320)*(x-320)<(y-138)*55) c=y%4?8:9;
            if (y>190) c=1;
            int dx=x-pos,dy=y-52-(x-320)/18;
            if (dx<0 && dx>-140 && dy>=0 && dy<4) c=dx<-90?4:dx<-45?5:6;
            if ((dx>-11 && dx<14 && dy>=-3 && dy<=3) ||
                (dx>=-10 && dx<4 && dy>=-12 && dy<=12 && dx<4-(dy<0?-dy:dy))) c=7;
            canvas[top+j][left+i]=c;
        }
    }
    if (!small) d2_output_frame(side,W,H,D2_INDEX8,canvas,colors);
}

int main(void) {
    d2_input_mode(D2_INPUT_ESCAPE);
    d2_text_mode(1);
    d2_video card,info;
    int second=d2_mode_info(0,&card)>=0 && card.a>1,pos=-20,split=-1;
    for (;;) {
        int k=d2_getkey();
        if (k==27 || k==13) break;
        int small=!second || d2_monitor_info(1,0,&info)<0;
        if (small!=split) { memset(canvas,0,sizeof(canvas)); split=small; }
        panorama(1,small,pos);
        panorama(0,small,pos);
        if (small) {
            for (int i=50;i<150;i++) canvas[i][W/2]=0;
            d2_output_frame(0,W,H,D2_INDEX8,canvas,colors);
        }
        pos=pos>808?-20:pos+6;
        d2_sleep_ms(33);
    }
    if (second && !split) { d2_video_mode(1,W,H); d2_show(1); }
    return 0;
}
