/* Три пары граней на одной текстуре. Порядок треугольников произвольный,
   видимость каждого пикселя решает буфер глубины */
#include <d2_raster.h>
#include <math.h>
#include <string.h>

enum { W=320, H=200, SIDE=32 };
static unsigned char color[H][W], background[H][W], atlas[SIDE][SIDE*3];
static short depth[H][W];
static const unsigned char palette[256][3]={
    {13,21,32}, {22,34,47}, {29,44,58}, {37,54,69}, {7,13,22},
    {22,119,124}, {25,150,149}, {236,113,62}, {250,145,78},
    {106,171,182}, {152,209,211}, {248,240,201}, {26,49,60}
};

static void prepare(void) {
    for (int y=0;y<H;y++) for (int x=0;x<W;x++) {
        int u=x-W/2, v=y-166;
        int shade=y<124 ? y/52 : 2+((x%16==0 || y%8==4) ? 1 : 0);
        background[y][x]=u*u+v*v*18<3700 ? 4 : shade;
    }
    for (int face=0;face<3;face++) for (int y=0;y<SIDE;y++) for (int x=0;x<SIDE;x++) {
        int c=5+2*face+((x/8+y/8)&1);
        int stripe=x+y/2-13;
        if (y>=10 && y<22 && stripe>=0 && stripe<16 && stripe%6<4) c=11;
        if (!x || x==31 || !y || y==31) c=12;
        atlas[y][face*SIDE+x]=c;
    }
}

static void rotate(d2_triangle *triangles, double angle) {
    const unsigned char faces[6][4]={
        {0,1,3,2}, {5,4,6,7}, {4,0,2,6}, {1,5,7,3}, {4,5,1,0}, {2,3,7,6}
    };
    const int order[]={0,1,2,0,2,3};
    float s=sin(angle), c=cos(angle);
    d2_vertex points[8];
    for (int i=0;i<8;i++) {
        int x=(i&1)?1:-1, y=(i&2)?1:-1, z=(i&4)?1:-1;
        float t=c*z-s*x, inv=1.f/(5.f+.4f*y+.9165f*t);
        points[i]=(d2_vertex){
            W/2+210*(x*c+z*s)*inv, 86+210*(.9165f*y-.4f*t)*inv, 0,0,inv
        };
    }
    for (int i=0;i<6;i++) for (int j=0;j<6;j++) {
        int k=order[j];
        d2_vertex *v=&triangles[i*2+j/3].p[j%3];
        *v=points[faces[i][k]];
        v->u=SIDE*(i/2)+(k==1 || k==2 ? 31.99f : 0);
        v->v=k>=2 ? 31.99f : 0;
    }
}

int main(void) {
    if (!(d2_raster_caps()&D2_R_TRIANGLES)) return 1;
    prepare();
    d2_palette(palette);
    d2_triangle triangles[12];
    d2_raster cmd={
        .op=D2_R_TRIANGLES, .width=W, .height=H,
        .color=D2_ADDR(color), .depth=D2_ADDR(depth),
        .texture=D2_ADDR(atlas), .tw=3*SIDE, .th=SIDE,
        .list=D2_ADDR(triangles), .count=12
    };
    for (int frame=0;;frame=(frame+1)%240) {
        memcpy(color,background,sizeof(color));
        memset(depth,0,sizeof(depth));
        rotate(triangles,.58+frame*(6.28318530718/240));
        if (d2_raster_submit(&cmd)<0) return 2;
        if (d2_present8(color) || d2_keyboard()&D2_KEY_ENTER) return 0;
    }
}
