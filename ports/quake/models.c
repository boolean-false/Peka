/* Вершины уже содержат координаты текстуры, освещение и обратную глубину.
   Группируем только треугольники с одной текстурой и таблицей оттенков */
#include "quakedef.h"
#include "d_local.h"
#include <d2_raster.h>

int D2_RasterHas(int flag);
extern int r_anumverts,r_ambientlight;
extern float aliastransform[3][4],aliasxcenter,aliasycenter,r_shadelight,r_avertexnormals[][3];
extern vec3_t r_plightvec;
extern trivertx_t *r_apverts;

_Static_assert(sizeof(d2_transform)==100 && sizeof(trivertx_t)==4, "d2_transform");

int D2_Transform(finalvert_t *out,stvert_t *uv,int normals) {
    if (!D2_RasterHas(D2_R_TRANSFORM)) return 0;
    d2_transform t={
        .points=D2_ADDR(r_apverts),.format=D2_POINTS_U8N,.output=D2_ADDR(out),.stride=sizeof(*out),
        .normals=D2_ADDR(r_avertexnormals),.normal_count=normals,
        .cx=aliasxcenter,.cy=aliasycenter,.ambient=r_ambientlight,.diffuse=-r_shadelight
    };
    for (int i=0;i<3;i++) {
        t.direction[i]=-r_plightvec[i];
        /* Приводим матрицу с заранее масштабированной глубиной к обычному виду */
        for (int j=0;j<4;j++) t.matrix[i][j]=aliastransform[i][j]*2147483648.f;
    }
    d2_raster cmd={.op=D2_R_TRANSFORM,.width=vid.width,.height=vid.height,
        .list=D2_ADDR(&t),.count=r_anumverts};
    if (d2_raster_submit(&cmd)<0) return 0;
    for (int i=0;i<r_anumverts;i++) {
        out[i].v[2]=uv[i].s;
        out[i].v[3]=uv[i].t;
        out[i].flags=uv[i].onseam;
    }
    return 1;
}

int D2_Models(void) {
    if (!D2_RasterHas(D2_R_AFFINE) || screenwidth!=(int)d_zwidth) return 0;
    static d2_affine batch[D2_R_MAX_TRIANGLES];
    affinetridesc_t *model=&r_affinetridesc;
    d2_raster cmd={
        .op=D2_R_AFFINE,.width=screenwidth,.height=vid.height,
        .color=D2_ADDR(d_viewbuffer),.depth=D2_ADDR(d_pzbuffer),
        .texture=D2_ADDR(model->pskin),.tw=model->skinwidth,.th=model->skinheight,
        .shades=D2_ADDR(acolormap),.list=D2_ADDR(batch)
    };
    for (int i=0;i<model->numtriangles;i++) {
        mtriangle_t *tri=model->ptriangles+i;
        finalvert_t *base=model->pfinalverts;
        int *a=base[tri->vertindex[0]].v, *b=base[tri->vertindex[1]].v, *c=base[tri->vertindex[2]].v;
        if ((a[1]-b[1])*(a[0]-c[0])>=(a[0]-b[0])*(a[1]-c[1])) continue;
        d2_affine *out=batch+cmd.count++;
        for (int j=0;j<3;j++) {
            finalvert_t *p=base+tri->vertindex[j];
            int *v=p->v;
            int seam=!tri->facesfront && (p->flags&ALIAS_ONSEAM) ? model->seamfixupX16 : 0;
            out->p[j]=(d2_fixed_vertex){v[0],v[1],v[2]+seam,v[3],v[4],v[5]};
        }
        if (cmd.count==D2_R_MAX_TRIANGLES) {
            if (d2_raster_submit(&cmd)<0) return 0;
            cmd.count=0;
        }
    }
    return cmd.count==0 || d2_raster_submit(&cmd)==0;
}
