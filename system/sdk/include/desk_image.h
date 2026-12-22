#ifndef DESK_IMAGE_H
#define DESK_IMAGE_H

/* Несжатый Windows BMP. На диске BGR, в PekOS куб 6×6×5 в части палитры 64..243 */
#include <desk.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    int w,h,original_w,original_h;
    unsigned char data[DESK_PIXELS];
} desk_image;

static inline unsigned desk_rgb(unsigned r,unsigned g,unsigned b) {
    return 64+((r+25)/51)*30+((g+25)/51)*5+(b*4+127)/255;
}

static inline unsigned bmp_number(const unsigned char *p) {
    return p[0]+256u*p[1]+65536u*p[2]+16777216u*p[3];
}

static inline void bmp_set(unsigned char *p,unsigned n) {
    for (int i=0;i<4;i++,n>>=8) p[i]=n;
}

/* Координаты в исходнике, затем размер буфера и фактический размер уменьшенного рисунка */
typedef struct {
    int x,y,width,height,maxw,maxh;
    int original_w,original_h,w,h;
} desk_region;

static inline int desk_region_fit(desk_region *r) {
    int w=r->original_w,h=r->original_h;
    if (r->x<0 || r->x>=w || r->y<0 || r->y>=h || r->maxw<1 || r->maxw>4096 ||
        r->maxh<1 || r->maxh>4096) return -22;
    int sw=r->width?r->width:w,sh=r->height?r->height:h;
    if (sw<1 || sh<1 || sw>w-r->x || sh>h-r->y) return -22;
    r->w=sw;
    r->h=sh;
    if (sw>r->maxw || sh>r->maxh) {
        if (sw*r->maxh>=sh*r->maxw) { r->w=r->maxw; r->h=r->w*sh/sw; }
        else { r->h=r->maxh; r->w=r->h*sw/sh; }
        if (!r->w) r->w=1;
        if (!r->h) r->h=1;
    }
    return 0;
}

static inline int desk_bmp_read(desk_region *r,unsigned char *data,const char *name) {
    FILE *f=fopen(name,"rb");
    if (!f) return -2;
    unsigned char head[54],table[256],*row=NULL;
    int err=-22;
    if (fread(head,1,54,f)!=54 || head[0]!='B' || head[1]!='M' ||
        bmp_number(head+14)<40 || head[26]!=1 || head[27] || head[29] || bmp_number(head+30)) goto out;
    int w=bmp_number(head+18),h=bmp_number(head+22),depth=head[28];
    unsigned offset=bmp_number(head+10);
    if (offset<54 || offset>67108864 || w<=0 || w>4096 || h==0 || h>4096 || h< -4096 ||
        (depth!=24 && depth!=32 && depth!=8)) goto out;
    int up=h<0,bytes=depth/8;
    if (up) h=-h;
    int stride=(bytes*w+3)&~3;
    unsigned count=0;
    if (depth==8) {
        count=bmp_number(head+46);
        if (!count) count=256;
        unsigned length=bmp_number(head+14);
        if (count>256 || length>offset-14 || offset-14-length<4*count || fseek(f,14+length,SEEK_SET)) goto out;
        unsigned char rgb[256][4];
        if (fread(rgb,4,count,f)!=count) goto out;
        for (unsigned i=0;i<count;i++) table[i]=desk_rgb(rgb[i][2],rgb[i][1],rgb[i][0]);
    }
    if (fseek(f,0,SEEK_END) || ftell(f)<(long)(offset+h*stride)) goto out;
    r->original_w=w; r->original_h=h;
    if (!data) { err=0; goto out; }
    if (desk_region_fit(r)) goto out;
    int sw=r->width?r->width:w,sh=r->height?r->height:h;
    int dst_w=r->w,dst_h=r->h;
    row=malloc(stride);
    if (!row) { err=-12; goto out; }
    for (int j=0;j<dst_h;j++) {
        int y=r->y+j*sh/dst_h;
        if (fseek(f,offset+(up?y:h-1-y)*stride,SEEK_SET) || fread(row,1,stride,f)!=(unsigned)stride) goto out;
        for (int i=0;i<dst_w;i++) {
            unsigned char *p=row+(r->x+i*sw/dst_w)*bytes;
            if (depth==8 && p[0]>=count) goto out;
            data[j*dst_w+i]=depth==8?table[p[0]]:desk_rgb(p[2],p[1],p[0]);
        }
    }
    err=0;
out:
    free(row);
    fclose(f);
    return err;
}

static inline int desk_bmp_load(desk_image *img,const char *name) {
    desk_region r={.maxw=192,.maxh=128};
    int rc=desk_bmp_read(&r,img->data,name);
    if (!rc) {
        img->original_w=r.original_w; img->original_h=r.original_h;
        img->w=r.w; img->h=r.h;
    }
    return rc;
}

/* Кадр и палитра помещаются в один D2_SAVE, включая самые широкие строки */
static inline int desk_bmp_pack(const desk_image *img,unsigned char *out) {
    int w=img->w,h=img->h,stride=(w+3)&~3;
    if (w<1 || w>192 || h<1 || h>192 || w*h>DESK_PIXELS) return -22;
    int size=1078+stride*h;
    memset(out,0,size);
    out[0]='B'; out[1]='M';
    bmp_set(out+2,size); bmp_set(out+10,1078); bmp_set(out+14,40);
    bmp_set(out+18,w); bmp_set(out+22,h);
    out[26]=1; out[28]=8; bmp_set(out+34,stride*h);
    for (int i=0;i<180;i++) {
        unsigned char *c=out+54+(i+64)*4;
        c[0]=(i%5*255+2)/4; c[1]=(i/5%6)*51; c[2]=i/30*51;
    }
    for (int y=0;y<h;y++) memcpy(out+1078+(h-y-1)*stride,img->data+y*w,w);
    return size;
}
#endif
