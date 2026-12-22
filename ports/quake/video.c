/* Один индексный экран D2. Буфер и кэш поверхностей живут в памяти гостя */
#include "quakedef.h"
#include "d_local.h"
#include "d2.h"

void D2_RasterInit(void);
viddef_t vid;
unsigned short d_8to16table[256];
static byte screen[D2_WIDTH*D2_HEIGHT];
static short depth[D2_WIDTH*D2_HEIGHT];
static unsigned cache[512*1024/sizeof(unsigned)];
static byte old_palette[768];
static int have_palette;

void VID_SetPalette(byte *rgb) {
    if (!have_palette || memcmp(rgb,old_palette,sizeof(old_palette))) {
        d2_palette(rgb);
        memcpy(old_palette,rgb,sizeof(old_palette));
        have_palette=1;
    }
}

void VID_ShiftPalette(byte *rgb) { VID_SetPalette(rgb); }

void VID_Init(byte *rgb) {
    vid.width=vid.conwidth=vid.rowbytes=vid.conrowbytes=D2_WIDTH;
    vid.height=vid.conheight=D2_HEIGHT;
    vid.buffer=vid.conbuffer=screen;
    vid.maxwarpwidth=WARP_WIDTH;
    vid.maxwarpheight=WARP_HEIGHT;
    vid.aspect=1;
    vid.numpages=1;
    vid.colormap=host_colormap;
    vid.fullbright=256-LittleLong(((int *)vid.colormap)[2048]);
    d_pzbuffer=depth;
    D_InitCaches(cache,sizeof(cache));
    VID_SetPalette(rgb);
    D2_RasterInit();
    d2_input_mode(D2_INPUT_ESCAPE|D2_INPUT_RELATIVE);
}

static int report_turn;
static float last_yaw;

void D2_ReportVideo(void) {
    report_turn=1;
    last_yaw=cl.viewangles[YAW];
    Sys_Printf("[D2 buffers %u %u]\n",(unsigned)screen,(unsigned)depth);
}

void VID_Shutdown(void) { d2_input_mode(0); }
void VID_Update(vrect_t *dirty) {
    (void)dirty;
    /* Метка должна попасть в журнал до передачи кадра монитору */
    if (report_turn && cl.viewangles[YAW]!=last_yaw) {
        last_yaw=cl.viewangles[YAW];
        Sys_Printf("[D2 turn %d]\n",(int)(last_yaw*100));
    }
    d2_present8(screen);
}

/* Временная иконка чтения с диска в правом углу */
static byte icon[24*24];
static int drawn;
void D_BeginDirectRect(int x, int y, byte *src, int w, int h) {
    if (drawn || x<0 || y<0 || w<1 || w>24 || h<1 || h>24 || x>D2_WIDTH-w || y>D2_HEIGHT-h) return;
    for (int i=0;i<h;i++) {
        byte *line=screen+(y+i)*D2_WIDTH+x;
        memcpy(icon+i*w,line,w);
        memcpy(line,src+i*w,w);
    }
    drawn=1;
}
void D_EndDirectRect(int x, int y, int w, int h) {
    if (!drawn || x<0 || y<0 || w<1 || w>24 || h<1 || h>24 || x>D2_WIDTH-w || y>D2_HEIGHT-h) return;
    for (int i=0;i<h;i++) memcpy(screen+(y+i)*D2_WIDTH+x,icon+i*w,w);
    drawn=0;
}
