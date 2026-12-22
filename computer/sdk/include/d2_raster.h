#ifndef PEKA_RASTER_H
#define PEKA_RASTER_H

#include <d2_video.h>

/* Индексный цвет, глубина из старших 16 бит знакового 1.31. Адрес 0 отключает буфер */
enum {
    D2_R_SPANS = 1, D2_R_TRIANGLES = 2, D2_R_SCALE = 4, D2_R_COVERAGE = 8, D2_R_PROJECT = 16, D2_R_AFFINE = 32,
    D2_R_TRANSFORM = 64, D2_R_LIGHTMAP = 128, D2_R_BLEND = 256,
    D2_POINTS_U8N = 1, D2_POINTS_XYZ = 2,
    D2_R_MAX_SPANS = 1024, D2_R_MAX_TRIANGLES = 128, D2_R_MAX_PIXELS = 65536
};
typedef struct { int x,y,length; unsigned next; } d2_span;
typedef struct { int x,y; float u,v,inverse_z; } d2_vertex;
typedef struct { d2_vertex p[3]; } d2_triangle;
/* Быстрые треугольники с аффинной интерполяцией. UV 16.16, свет 8.8, глубина 1.31 */
typedef struct { int x,y,u,v,light,inverse_z; } d2_fixed_vertex;
typedef struct { d2_fixed_vertex p[3]; } d2_affine;
typedef struct { int x,y; unsigned width,height; } d2_blit_rect;
typedef struct { float origin,dx,dy; } d2_plane;

/* Активные рёбра отсортированы по первой строке и x. Координаты x и dx в 12.20.
   Номер 0 пропускается, 1 отведён фону. Меньший priority ближе к камере */
typedef struct { int x,dx,first,last; unsigned short close,open; } d2_edge;
typedef struct { int priority; unsigned compare_depth; d2_plane inverse_z; unsigned head; } d2_layer;
typedef struct {
    unsigned edges,edge_count,layers,layer_count,spans,capacity;
    unsigned left,top,right,bottom;
} d2_coverage;

/* Вершины xyz, пары индексов u16, направленные рёбра i32. Знак меняет обход.
   Плоскость задаётся nx,ny,nz,d. Внутри скалярное произведение >= d */
typedef struct { unsigned indices,count,clip_mask,plane; } d2_polygon;
typedef struct { d2_plane inverse_z; float nearest; } d2_projection;
typedef struct {
    unsigned vertices,vertex_count,pairs,pair_count,stride;
    unsigned polygons,count,edges,capacity,results;
    unsigned left,top,right,bottom;
    float origin[3],right_axis[3],up_axis[3],forward[3];
    float cx,cy,sx,sy,near_z;
    float clip[4][4];
} d2_project;

/* Четыре байта x,y,z,индекс нормали или три float. Результат записывается
   в x,y,light,inverse_z массива d2_fixed_vertex с указанным шагом в байтах */
typedef struct {
    unsigned points,format,output,stride,normals,normal_count;
    float matrix[3][4],cx,cy,direction[3],diffuse;
    int ambient;
} d2_transform;

typedef struct {
    unsigned size,version,op,width,height;
    unsigned color,depth,texture,tw,th;
    unsigned list,count;
    d2_plane u,v,inverse_z;
    int adjust_u,adjust_v; /* Для LIGHTMAP смещение в текселях, count задаёт шаг сетки */
    unsigned shades; /* D2_R_AFFINE и D2_R_LIGHTMAP. 64 ряда по 256 индексов или 0 */
} d2_raster;

/* Палитра RGB888 и обратная таблица RGB555 -> индекс. Маска A8 может быть нулевой */
typedef struct { unsigned palette,lookup,mask,opacity; } d2_blend;

static inline unsigned d2_raster_caps(void) {
    int caps=d2_sys(D2_RASTER,-1);
    return caps<0?0:(unsigned)caps;
}

static inline int d2_raster_submit(d2_raster *cmd) {
    cmd->size=sizeof(*cmd);
    cmd->version=1;
    return d2_sys(D2_RASTER,D2_ADDR(cmd));
}

/* Сначала непрозрачная геометрия, затем полупрозрачная от дальней к ближней */
static inline int d2_raster_blend(const d2_raster *cmd,const d2_blend *blend) {
    d2_raster copy=*cmd;
    copy.op|=D2_R_BLEND;
    copy.adjust_u=(int)D2_ADDR(blend);
    return d2_raster_submit(&copy);
}

#endif
