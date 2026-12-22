#ifndef PEK_PICTURE_H
#define PEK_PICTURE_H
#include <desk_image.h>

enum { PNG_FORMAT=-201, PNG_DAMAGED=-202, PNG_SIZE=-203 };

static inline int is_png(const char *file) {
    const char *ext=strrchr(file,'.');
    return ext && !strcasecmp(ext,".png");
}

int png_read(desk_region *r,unsigned char *data,const char *name);
const char *picture_error(int rc);

static inline int picture_read(desk_region *r,unsigned char *data,const char *name) {
    return is_png(name)?png_read(r,data,name):desk_bmp_read(r,data,name);
}
#endif
