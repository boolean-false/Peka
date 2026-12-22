/* Список горизонтальных отрезков в памяти уже имеет формат D2. Передаём одну поверхность за запрос */
#include "quakedef.h"
#include "d_local.h"
#include <d2_raster.h>
#include <stddef.h>

_Static_assert(sizeof(espan_t)==sizeof(d2_span) && offsetof(espan_t,u)==0 && offsetof(espan_t,v)==4 &&
               offsetof(espan_t,count)==8 && offsetof(espan_t,pnext)==12,"espan_t");
_Static_assert(sizeof(d2_raster)==96,"d2_raster");

static int enabled, reported;

void D2_RasterInit(void) {
    enabled=COM_CheckParm("-d2soft") ? 0 : d2_raster_caps();
}

int D2_RasterHas(int flag) { return enabled & flag; }

/* Узел BSP может содержать грани далеко от источника. Минимальное
   расстояние до всего прямоугольника не больше расстояния до любого
   узла сетки. Если света не хватает даже там, старый кэш остаётся верным */
int D2_Affects(const msurface_t *face) {
    if (!(enabled&D2_R_LIGHTMAP)) return 1;
    const mplane_t *plane=face->plane;
    unsigned bits=face->dlightbits;
    for (const dlight_t *light=cl_dlights;bits;bits>>=1,light++) {
        if (!(bits&1)) continue;
        float z=DotProduct(light->origin,plane->normal)-plane->dist;
        float limit=light->radius-(z<0?-z:z)-light->minlight;
        if (limit<=0) continue;
        vec3_t pos;
        for (int j=0;j<3;j++) pos[j]=light->origin[j]-plane->normal[j]*z;
        int d[2];
        for (int j=0;j<2;j++) {
            const float *axis=face->texinfo->vecs[j];
            float p=DotProduct(pos,axis)+axis[3]-face->texturemins[j];
            d[j]=p<0 ? (int)-p : p>face->extents[j] ? (int)(p-face->extents[j]) : 0;
        }
        int nearest=d[0]>d[1] ? d[0]+(d[1]>>1) : d[1]+(d[0]>>1);
        if (nearest<limit) return 1;
    }
    return 0;
}

int D2_Shade(byte *pixels,int tw,int th,int x,int y,unsigned *grid,int step) {
    if (!(enabled&D2_R_LIGHTMAP) || r_drawsurf.rowbytes!=r_drawsurf.surfwidth) return 0;
    d2_raster cmd={
        .op=D2_R_LIGHTMAP,.width=r_drawsurf.surfwidth,.height=r_drawsurf.surfheight,
        .color=D2_ADDR(r_drawsurf.surfdat),.texture=D2_ADDR(pixels),.tw=tw,.th=th,
        .list=D2_ADDR(grid),.count=step,.shades=D2_ADDR(vid.colormap),.adjust_u=x,.adjust_v=y
    };
    return d2_raster_submit(&cmd)==0;
}

/* Соседние поверхности часто используют одни и те же оси текстуры.
   Проекция осей общая для одного вида, начало фрагмента зависит от грани */
extern vec3_t transformed_modelorg;
typedef struct {
    const mtexinfo_t *texture;
    unsigned view;
    d2_plane u,v;
    int x,y;
} mapping;
static unsigned view;
static mapping maps[4][128];
static d2_raster spans;

void D2_StartView(void) {
    if (!(enabled&D2_R_SPANS)) return;
    if (!++view) { memset(maps,0,sizeof(maps)); view=1; }
    spans.op=D2_R_SPANS;
    spans.width=screenwidth;
    spans.height=vid.height;
    spans.color=D2_ADDR(d_viewbuffer);
    spans.depth=D2_ADDR(d_pzbuffer);
}

static int axis(const float *direction, float scale, d2_plane *plane) {
    float x=DotProduct(direction,vright);
    float y=DotProduct(direction,vup);
    float z=DotProduct(direction,vpn);
    float dx=x*(xscaleinv*scale),dy=-y*(yscaleinv*scale);
    *plane=(d2_plane){z*scale-xcenter*dx-ycenter*dy,dx,dy};
    float off=transformed_modelorg[0]*scale*x+transformed_modelorg[1]*scale*y+transformed_modelorg[2]*scale*z;
    return (int)(off*65536+.5);
}

int D2_RasterSpans(surf_t *s,msurface_t *face,int mip) {
    if (!(enabled&D2_R_SPANS) || d_drawspans!=D_DrawSpans8 || screenwidth!=(int)d_zwidth ||
        (unsigned)mip>3 || (face->extents[0]>>mip)!=cachewidth) return 0;
    const mtexinfo_t *tex=face->texinfo;
    mapping *m=&maps[mip][(D2_ADDR(tex)>>3)&127];
    if (m->view!=view || tex!=m->texture || s->insubmodel) {
        float scale=1.f/(1<<mip);
        m->view=s->insubmodel ? 0 : view;
        m->texture=tex;
        m->x=axis(tex->vecs[0],scale,&m->u);
        m->y=axis(tex->vecs[1],scale,&m->v);
    }
    int unit=65536>>mip;
    spans.texture=D2_ADDR(cacheblock);
    spans.tw=cachewidth;
    spans.th=face->extents[1]>>mip;
    spans.list=D2_ADDR(s->spans);
    spans.u=m->u;
    spans.v=m->v;
    spans.inverse_z=(d2_plane){s->d_ziorigin,s->d_zistepu,s->d_zistepv};
    spans.adjust_u=m->x-face->texturemins[0]*unit+tex->vecs[0][3]*unit;
    spans.adjust_v=m->y-face->texturemins[1]*unit+tex->vecs[1][3]*unit;
    int ok=d2_raster_submit(&spans)==0;
    if (ok && !reported) {
        reported=1;
        if (COM_CheckParm("-d2status")) Sys_Printf("[D2 raster]\n");
    }
    return ok;
}
