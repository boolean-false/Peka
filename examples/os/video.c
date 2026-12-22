/* Испытательная таблица и осциллограмма. Оба выхода остаются неподвижными до клика */
#include <d2_video.h>
#include <d2_raster.h>
#include <string.h>
#include "../../system/os/pekfont.h"

#define RGB(r,g,b) (0xff000000u|((unsigned)(b)<<16)|((unsigned)(g)<<8)|(unsigned)(r))
#define BLACK RGB(15,18,23)
#define WHITE RGB(243,245,236)
#define GREEN RGB(134,251,174)
#define TUBE RGB(7,29,25)

static unsigned tile[128*128];

/* Знаки PekOS увеличиваем целым множителем */
static void title(int head,int x,int y,const char *s,int scale,unsigned ink,unsigned paper) {
    int w=strlen(s)*8*scale, h=16*scale;
    if (w*h>128*128) return;
    for (int j=0;j<h;j++) {
        for (int i=0;i<w;i++) {
            int k=i/scale;
            tile[j*w+i]=font[s[k/8]-32][j/scale]&(128>>(k%8))?ink:paper;
        }
    }
    d2_upload(head,x,y,w,h,tile,w*4);
}

static void bars(void) {
    static const unsigned color[]={WHITE,RGB(246,219,43),RGB(50,218,221),RGB(65,204,82),
        RGB(208,66,201),RGB(227,55,50),RGB(39,70,200),BLACK};
    d2_video_mode(0,640,480);
    d2_rect(0,0,0,640,480,BLACK);
    for (int x=0;x<640;x+=40) d2_rect(0,x,0,1,480,RGB(113,119,124));
    for (int y=0;y<480;y+=40) d2_rect(0,0,y,640,1,RGB(113,119,124));
    for (int i=0;i<8;i++) {
        d2_rect(0,40+i*70,80,70,160,color[i]);
        d2_rect(0,40+i*70,240,70,28,i%2?BLACK:color[6-i]);
    }
    for (int i=0;i<16;i++) {
        unsigned v=i*17;
        d2_rect(0,40+i*35,284,35,54,RGB(v,v,v));
    }
    for (int i=0;i<8;i++) {
        int step=i+1;
        d2_rect(0,40+i*70,354,70,46,BLACK);
        for (int j=0;j+step<=70;j+=step*2) d2_rect(0,40+i*70+j,354,step,46,WHITE);
    }
    for (int x=0;x<640;x+=20) d2_rect(0,x,0,20,10,x%40?WHITE:BLACK);
    d2_copy_rect(0,0,470,640,10,0,0);
    d2_rect(0,40,40,560,40,WHITE);
    title(0,54,44,d2_raster_caps()?"D2 GRAPHICS":"PEKA  M1",2,BLACK,WHITE);
    title(0,458,44,"VIDEO 01",2,BLACK,WHITE);
    d2_rect(0,40,400,560,40,BLACK);
    title(0,54,404,"640 x 480",2,WHITE,BLACK);
    title(0,426,404,"ESC   EXIT",2,WHITE,BLACK);
    d2_show(0);
}

static void scope(void) {
    unsigned grid=RGB(33,88,67);
    if (d2_video_mode(1,320,200)<0) return;
    d2_rect(1,0,0,320,200,TUBE);
    for (int x=10;x<=310;x+=15) d2_rect(1,x,25,1,151,x==160?GREEN:grid);
    for (int y=25;y<=175;y+=15) d2_rect(1,10,y,301,1,y==100?GREEN:grid);
    /* Периодическая парабола на прозрачном фоне. Три копии одного спрайта */
    for (int i=0;i<100*120;i++) {
        int x=i%100,y=i/100,dx=x%50-25;
        int v=60+(x<50?-1:1)*(625-dx*dx)*56/625-y;
        tile[i]=v>=-1 && v<=1?GREEN:v>=-3 && v<=3?0x6097fa74u:0;
    }
    d2_sprite(1,100,120,tile);
    for (int i=0;i<3;i++) d2_draw(1,10+i*100,40,1,255);
    title(1,10,4,"D2 GRAPHICS    CH 2",1,GREEN,TUBE);
    title(1,246,4,"VIDEO 02",1,GREEN,TUBE);
    title(1,10,180,"320 x 200",1,GREEN,TUBE);
    title(1,230,180,"TRIG  AUTO",1,GREEN,TUBE);
    d2_show(1);
}

int main(void) {
    d2_input_mode(D2_INPUT_ESCAPE|D2_INPUT_POINTER);
    /* Контрастное перекрестие с прозрачными углами */
    for (int i=0;i<17*17;i++) {
        int x=i%17,y=i/17;
        tile[i]=(x==8 || y==8)?WHITE:(x>=7 && x<=9) || (y>=7 && y<=9)?BLACK:0;
    }
    d2_sprite(0,17,17,tile);
    scope();
    bars();
    while (!(d2_keyboard()&D2_KEY_ESCAPE)) {
        d2_mouse_event e;
        while (d2_mouse(&e)>0) {
            unsigned head=d2_video_focus();
            d2_cursor(head,e.x,e.y,e.buttons==D2_MOUSE_RIGHT?-1:0,8,8);
            d2_show(head);
        }
        d2_sleep_ms(15);
    }
    return 0;
}
