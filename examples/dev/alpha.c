// @fullscreen
/* D2 Graphics. Два стекла на сетке. Порядок отрисовки меняет цвет пересечения */
#include <d2_raster.h>

static unsigned char pixels[200][320],rgb[256][3],lookup[32768];
static unsigned char mask[4]={0,96,160,255},tex[4];
static d2_blit_rect rect;

int main(void) {
    if (!(d2_raster_caps()&D2_R_BLEND)) return 1;
    /* Палитра 3:3:2. Из RGB555 берём старшие биты каждого канала */
    for (int i=0;i<256;i++) {
        rgb[i][0]=(i>>5)*255/7;
        rgb[i][1]=((i>>2)&7)*255/7;
        rgb[i][2]=(i&3)*85;
    }
    for (int i=0;i<32768;i++)
        lookup[i]=((i>>7)&224)|((i>>5)&28)|((i>>3)&3);
    for (int y=0;y<200;y++) for (int x=0;x<320;x++)
        pixels[y][x]=(x%16 && y%16)?5:78;

    d2_raster cmd={.op=D2_R_SCALE,.width=320,.height=200,.color=D2_ADDR(pixels),
        .texture=D2_ADDR(tex),.tw=2,.th=2,.list=D2_ADDR(&rect),.count=1};
    d2_blend blend={D2_ADDR(rgb),D2_ADDR(lookup),D2_ADDR(mask),255};
    rect.width=rect.height=144;
    for (int j=0;j<2;j++) {
        rect.x=44+88*j;
        rect.y=12+32*j;
        for (int i=0;i<4;i++) tex[i]=j?31:236;
        if (d2_raster_blend(&cmd,&blend)<0) return 2;
    }
    d2_input_mode(D2_INPUT_ESCAPE);
    d2_text_mode(1);
    d2_present_frame(320,200,D2_INDEX8,pixels,rgb);
    while (!d2_getkey()) d2_sleep_ms(30);
    return 0;
}
