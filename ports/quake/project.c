/* Статическая геометрия идёт одним пакетом. При нехватке буферов исходный
   путь получает тот же порядок граней и ключи обхода мира */
#include "quakedef.h"
#include "r_local.h"
#include <d2_raster.h>

int D2_RasterHas(int flag);
static d2_polygon polygons[1022];
static d2_projection results[1022];
static d2_edge projected[NUMSTACKEDGES];
static msurface_t *faces[1022];
static int keys[1022], count, active, pending;
_Static_assert(sizeof(d2_project)==188 && sizeof(mvertex_t)==12, "d2_project");

void D2_BeginMesh(void) {
    count=pending=0;
    active=D2_RasterHas(D2_R_PROJECT) && !r_draworder.value && !r_drawpolys && !r_drawculledpolys &&
           r_numallocatededges<=NUMSTACKEDGES && surface_p==surfaces+2 && edge_p==r_edges;
}

static void fallback(void) {
    int key=r_currentkey;
    for (int i=0;i<count;i++) {
        r_currentkey=keys[i];
        R_RenderFace(faces[i],polygons[i].clip_mask);
    }
    active=0;
    r_currentkey=key;
}

void D2_Polygon(msurface_t *face,int mask) {
    if (active && (count>=1022 || surface_p+count>=surf_max)) fallback();
    if (!active) {
        R_RenderFace(face,mask);
        return;
    }
    faces[count]=face;
    keys[count]=r_currentkey++;
    polygons[count++]=(d2_polygon){
        D2_ADDR(currententity->model->surfedges+face->firstedge),
        face->numedges,mask,D2_ADDR(face->plane)
    };
}

void D2_EndMesh(void) {
    if (!active || !count) return;
    model_t *model=currententity->model;
    int capacity=edge_max-edge_p;
    d2_project mesh={
        .vertices=D2_ADDR(model->vertexes),.vertex_count=model->numvertexes,
        .pairs=D2_ADDR(model->edges),.pair_count=model->numedges,.stride=sizeof(medge_t),
        .polygons=D2_ADDR(polygons),.count=count,.results=D2_ADDR(results),
        .edges=D2_ADDR(projected),.capacity=capacity<2048?capacity:2048,
        .left=r_refdef.vrect.x,.top=r_refdef.vrect.y,.right=r_refdef.vrectright,.bottom=r_refdef.vrectbottom,
        .cx=xcenter,.cy=ycenter,.sx=xscale,.sy=yscale,.near_z=NEAR_CLIP
    };
    VectorCopy(modelorg,mesh.origin);
    VectorCopy(vright,mesh.right_axis);
    VectorCopy(vup,mesh.up_axis);
    VectorCopy(vpn,mesh.forward);
    for (int i=0;i<4;i++) {
        VectorCopy(view_clipplanes[i].normal,mesh.clip[i]);
        mesh.clip[i][3]=view_clipplanes[i].dist;
    }
    d2_raster cmd={.op=D2_R_PROJECT,.width=vid.width,.height=vid.height,.list=D2_ADDR(&mesh)};
    int n=d2_raster_submit(&cmd);
    if (n<0) { fallback(); return; }
    for (int i=0;i<count;i++) {
        surf_t *s=surface_p++;
        s->spans=NULL;
        s->key=keys[i];
        s->flags=faces[i]->flags;
        s->data=faces[i];
        s->entity=currententity;
        s->nearzi=results[i].nearest;
        s->insubmodel=0;
        s->spanstate=0;
        s->d_ziorigin=results[i].inverse_z.origin;
        s->d_zistepu=results[i].inverse_z.dx;
        s->d_zistepv=results[i].inverse_z.dy;
    }
    c_faceclip+=count;
    r_polycount+=count;
    /* Резервируем место на случай программного обхода. Только подвижные
       объекты дополнят списки между проекцией мира и развёрткой */
    pending=n;
    edge_p+=n;
}

/* К началу общей последовательности сдвигаем готовые участки между
   вставками. При совпадении x открывающее ребро идёт первым, закрывающее последним */
static void collect(int top, int bottom, int total) {
    static int last[NUMSTACKEDGES];
    if (pending==total) return;
    int pos=total-pending, out=0;
    if (pending) memmove(projected+pos,projected,pending*sizeof(*projected));
    for (int y=top;y<bottom;y++)
        for (edge_t *e=removeedges[y];e;e=e->nextremove)
            last[e-r_edges]=y;
    for (int y=top;y<bottom;y++) {
        for (edge_t *e=newedges[y];e;e=e->next) {
            int x=e->u+(e->surfs[0]!=0);
            int lo=pos, hi=total;
            while (lo<hi) {
                int mid=(lo+hi)/2;
                d2_edge *a=projected+mid;
                if (a->first<y || (a->first==y && a->x<x)) lo=mid+1;
                else hi=mid;
            }
            if (lo>pos) {
                memmove(projected+out,projected+pos,(lo-pos)*sizeof(*projected));
                out+=lo-pos;
                pos=lo;
            }
            projected[out++]=(d2_edge){e->u,e->u_step,y,last[e-r_edges],e->surfs[0],e->surfs[1]};
        }
    }
    /* После последней вставки out==pos. Остаток уже на месте */
}

static int unpack(int top,int bottom,int count) {
    if (!pending) return 0;
    pending=0;
    edge_p=r_edges;
    for (int y=top;y<bottom;y++) newedges[y]=removeedges[y]=NULL;
    for (int i=count-1;i>=0;i--) {
        d2_edge *a=projected+i;
        edge_t *e=edge_p++;
        e->owner=NULL;
        e->u=a->x;
        e->u_step=a->dx;
        e->surfs[0]=a->close;
        e->surfs[1]=a->open;
        e->next=newedges[a->first];
        newedges[a->first]=e;
        e->nextremove=removeedges[a->last];
        removeedges[a->last]=e;
    }
    return 0;
}

int D2_Coverage(void) {
    static d2_layer layers[1024];
    static d2_span spans[8192];
    int n=surface_p-surfaces, i=edge_p-r_edges;
    if (i>NUMSTACKEDGES || r_drawculledpolys || r_draworder.value) return 0;
    int top=r_refdef.vrect.y, bottom=r_refdef.vrectbottom;
    int enabled=D2_RasterHas(D2_R_COVERAGE) && n<=1024 && i<=2048;
    if (!enabled && !pending) return 0;
    collect(top,bottom,i);
    if (!enabled) return unpack(top,bottom,i);
    for (int j=2;j<n;j++) {
        surf_t *s=surfaces+j;
        layers[j]=(d2_layer){s->key,s->insubmodel,{s->d_ziorigin,s->d_zistepu,s->d_zistepv},0};
    }
    d2_coverage list={
        D2_ADDR(projected),i,D2_ADDR(layers),n,D2_ADDR(spans),8192,
        r_refdef.vrect.x,top,r_refdef.vrectright,bottom
    };
    d2_raster cmd={.op=D2_R_COVERAGE,.width=vid.width,.height=vid.height,.list=D2_ADDR(&list)};
    if (d2_raster_submit(&cmd)<0) return unpack(top,bottom,i);
    pending=0;
    for (int j=1;j<n;j++) surfaces[j].spans=(espan_t *)layers[j].head;
    D_DrawSurfaces();
    return 1;
}
