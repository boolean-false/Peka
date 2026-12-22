/* Проверяем код исходных модулей на собственных числах, файлах и пикселях */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <d2fs.h>
#include "d2.h"
#include "doomdef.h"
#include "doomstat.h"
#include "d_main.h"
#include "i_system.h"
#include "i_sound.h"
#include "i_video.h"
#include "m_argv.h"
#include "m_misc.h"
#include "p_local.h"
#include "r_local.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"

void P_RunThinkers(void);

/* Проверки сборки не зависят от скорости хоста */
static int ticks;
void I_Init(void) {}
int I_GetTime(void) { return ticks; }
void I_WaitVBL(int count) { ticks += count; }
void I_StartFrame(void) { ++ticks; }
void I_StartTic(void) {}
void I_InitGraphics(void) {}

#define CHECK(expr) do { if (!(expr)) I_Error("D2 проверка %d", __LINE__); } while (0)

static void settings(void) {
    char config[] = "mouse_sensitivity 0x13\nsndserver \"D2\"\nmb_used 2\n";
    strcpy(basedefault, "d2.cfg");
    CHECK(M_WriteFile(basedefault, config, sizeof(config) - 1));
    M_LoadDefaults();
    CHECK(mouseSensitivity == 19 && strcmp(sndserver_filename, "D2") == 0);
    mouseSensitivity = 11;
    M_SaveDefaults();
    mouseSensitivity = 3;
    M_LoadDefaults();
    CHECK(mouseSensitivity == 11);
    CHECK(remove(basedefault) == 0);
}

static int counter;

static void tick(void *self) {
    if (++counter == 3) P_RemoveThinker(self);
}

static void zone(void) {
    Z_Init();
    int free_bytes = Z_FreeMemory();
    CHECK(free_bytes > 1024 * 1024);
    P_InitThinkers();
    thinker_t *item = Z_Malloc(sizeof(*item), PU_LEVEL, NULL);
    item->function.acp1 = tick;
    P_AddThinker(item);
    for (int i = 0; i < 6; ++i) P_RunThinkers();
    CHECK(counter == 3);
    Z_CheckHeap();
    CHECK(Z_FreeMemory() == free_bytes);
}

static void resource(void) {
    /* Каталог с двумя записями и восемью байтами собственных данных */
    static const byte wad[] = {
        'P','W','A','D', 2,0,0,0, 20,0,0,0,
        19,5,8,7, 42,31,255,1,
        12,0,0,0, 4,0,0,0, 'D','2','A',0,0,0,0,0,
        16,0,0,0, 4,0,0,0, 'D','2','B',0,0,0,0,0
    };
    char *files[] = {"check.wad", NULL};
    CHECK(d2_mount(files[0], wad, sizeof(wad)) == 0);
    W_InitMultipleFiles(files);
    CHECK(numlumps == 2 && W_CheckNumForName("missing") < 0);
    int lump = W_GetNumForName("d2b");
    CHECK(lump == 1 && W_LumpLength(lump) == 4);
    byte buf[4];
    W_ReadLump(0, buf);
    CHECK(memcmp(buf, wad + 12, 4) == 0);
    byte *ptr = W_CacheLumpName("D2B", PU_CACHE);
    CHECK(ptr == W_CacheLumpNum(lump, PU_CACHE) && memcmp(ptr, wad + 16, 4) == 0);
    Z_Free(ptr);
    CHECK(!lumpcache[lump]);
    byte *all = NULL;
    CHECK(M_ReadFile(files[0], &all) == sizeof(wad));
    CHECK(memcmp(all, wad, sizeof(wad)) == 0);
    Z_Free(all);
    Z_CheckHeap();
}

static void draw(void) {
    static byte tile[4096], map[256], rgb[768];
    V_Init();
    R_InitBuffer(SCREENWIDTH, SCREENHEIGHT);
    for (int i = 0; i < 4096; ++i) tile[i] = (byte)(i * 19 + (i / 128) * 11 + 5);
    for (int i = 0; i < 256; ++i) {
        map[i] = 255 - i;
        rgb[3*i] = i;
        rgb[3*i+1] = (byte)(7 * i + 11);
        rgb[3*i+2] = i ^ 85;
    }
    I_SetPalette(rgb);
    centery = SCREENHEIGHT / 2;
    dc_colormap = map;
    dc_iscale = FRACUNIT;
    dc_yl = 0;
    dc_yh = centery - 1;
    dc_texturemid = centery * FRACUNIT;
    for (dc_x = 0; dc_x < SCREENWIDTH; ++dc_x) {
        dc_source = tile + dc_x % 32 * 128;
        R_DrawColumn();
    }
    ds_colormap = map;
    ds_source = tile;
    ds_x1 = 0;
    ds_x2 = SCREENWIDTH - 1;
    ds_xfrac = 0;
    ds_xstep = FRACUNIT;
    ds_ystep = 0;
    for (ds_y = centery; ds_y < SCREENHEIGHT; ++ds_y) {
        ds_yfrac = ds_y * FRACUNIT;
        R_DrawSpan();
    }
    I_FinishUpdate();
}

int main(void) {
    static char *args[] = {"d2", NULL};
    myargc = 1;
    myargv = args;
    if (d2_buttons() & D2_ACTION) {
        /* Проверяем ранний путь запуска без игрового архива */
        D_DoomMain();
        return 2;
    }
    CHECK(FixedMul(98304, 147456) == 221184);
    CHECK(FixedDiv(-221184, 147456) == -98304);
    CHECK(FixedDiv(1, 0) == INT_MAX);
    settings();
    puts("D2 config");
    zone();
    puts("D2 zone");
    resource();
    puts("D2 resource");
    draw();
    puts("D2 screen");
    return 0;
}
