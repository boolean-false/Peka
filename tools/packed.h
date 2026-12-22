#include "../system/os/pack.h"

static int compress_image(const unsigned char *raw,unsigned bytes) {
    PackedIndex index={PK_MAGIC,bytes,{{0}}};
    unsigned char block[2*PK_BLOCK];
    unsigned header=packed_start(&index,0),pos=header;
    FILE *f=fopen("out.bin","wb");
    if (!f || fseek(f,header,SEEK_SET)) return FS_IO;
    for (unsigned i=0;i<packed_count(bytes);i++) {
        unsigned n=bytes-i*PK_BLOCK;
        if (n>PK_BLOCK) n=PK_BLOCK;
        unsigned len=packed_encode(raw,n,block);
        if (len>=n) len=n;
        if (fwrite(len==n?raw:block,1,len,f)!=len) return FS_IO;
        pos+=len;
        index.entry[i]=(PackedEntry){pos,packed_sum(raw,n)};
        raw+=n;
    }
    while (pos++%512) if (fputc(0,f)==EOF) return FS_IO;
    return fseek(f,0,SEEK_SET) || fwrite(&index,1,header,f)!=header || fclose(f)?FS_IO:0;
}

static int expand_image(FILE *f,unsigned *size) {
    PackedIndex index;
    if (fread(&index,1,8,f)!=8) return FS_IO;
    rewind(f);
    if (index.magic!=PK_MAGIC) return 0;
    if (index.bytes>PK_MAX || fread(&index,1,packed_start(&index,0),f)!=packed_start(&index,0) ||
        !packed_valid(&index,*size)) return FS_INVALID;
    FILE *out=fopen("out.bin","wb");
    if (!out) return FS_IO;
    unsigned char block[PK_BLOCK],data[PK_BLOCK];
    for (unsigned i=0;i<packed_count(index.bytes);i++) {
        unsigned n=index.bytes-i*PK_BLOCK,len=index.entry[i].end-packed_start(&index,i);
        if (n>PK_BLOCK) n=PK_BLOCK;
        if (fread(block,1,len,f)!=len || !packed_decode(data,n,block,len,index.entry[i].check)) return FS_INVALID;
        if (fwrite(data,1,n,out)!=n) return FS_IO;
    }
    *size=index.bytes;
    return fclose(out)?FS_IO:1;
}
