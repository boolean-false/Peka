/* Гостевой генератор ресурсов PekOS. Точку в рисунке оставляем прозрачной */
#include "args.h"
#include <ctype.h>
#include "../os/pekfont.h"
#include "../desk/themes.h"

enum { COUNT=64 };
static const char digits[]=".123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz+-";
static unsigned char palette[256][3],icons[COUNT][1024],mini[COUNT][256],metrics[sizeof(font)/16];
static char names[COUNT][32];
static int count;
static Buffer out;

static void text(const char *s) { put(&out,s,strlen(s)); }
static void decimal(unsigned n) {
    if (n>=100) byte(&out,'0'+n/100);
    if (n>=10) byte(&out,'0'+n/10%10);
    byte(&out,'0'+n%10);
}
static void array(unsigned char *values,int n) {
    byte(&out,'{');
    for (int i=0;i<n;i++) {
        if (i) byte(&out,',');
        decimal(values[i]);
    }
    text("},\n");
}
/* Одна строка на значок вместо тысячи выражений в дереве компилятора */
static void bitmap(const unsigned char *values,int n) {
    byte(&out,'"');
    for (int i=0;i<n;i++) {
        unsigned b=values[i];
        byte(&out,'\\');
        byte(&out,'0'+(b>>6));
        byte(&out,'0'+(b>>3&7));
        byte(&out,'0'+(b&7));
    }
    text("\",\n");
}
static void read_palette(void) {
    for (int i=0;i<64;i++) {
        unsigned n=styles[0][i];
        palette[i][0]=n>>16;
        palette[i][1]=n>>8;
        palette[i][2]=n;
    }
    for (int j=0;j<180;j++) {
        palette[j+64][0]=j/30*51;
        palette[j+64][1]=j/5%6*51;
        palette[j+64][2]=(j%5*255+2)/4;
    }
}
static void read_icons(FILE *f) {
    char line[128];
    while (fgets(line,sizeof(line),f)) {
        if (line[0]=='\n' || line[0]=='\r' || line[0]=='#') continue;
        int n=0;
        while (line[n] && !isspace(line[n])) {
            if (!isalnum(line[n]) && line[n]!='_') fail("Имя значка   %s",line);
            n++;
        }
        line[n]=0;
        if (count==COUNT || n<1 || n>=32) fail("Проверьте список значков");
        strcpy(names[count],line);
        for (int y=0;y<32;y++) {
            int width=y<16?49:32;
            if (!fgets(line,sizeof(line),f) || strlen(line)<(unsigned)width ||
                (line[width] && !isspace(line[width])) || (y<16 && line[32]!=' '))
                fail("%s   строка %d",names[count],y+1);
            for (int x=0;x<width;x++) {
                if (x==32) continue;
                const char *p=strchr(digits,line[x]);
                if (!p) fail("%s   строка %d   столбец %d",names[count],y+1,x+1);
                if (x<32) icons[count][y*32+x]=p-digits;
                else mini[count][y*16+x-33]=p-digits;
            }
        }
        count++;
    }
}
int main(void) {
    char line[256],*args[2],buf[BUFSIZ];
    if (command_line(line,args,2)!=2 || same_file(args[1],args[0])) fail("ART рисунки.txt desk_art.h");
    FILE *f=fopen(args[0],"r");
    if (!f) fail("Не открыть %s",args[0]);
    setbuf(f,buf);
    read_palette();
    read_icons(f);
    if (!count || ferror(f) || fclose(f)) fail("Ошибка чтения %s",args[0]);
    text("enum { ");
    for (int i=0;i<count;i++) {
        if (i) text(", ");
        text("ICON_");
        text(names[i]);
    }
    text(" };\n#ifdef DESK_DRAW\nstatic unsigned char palette[256][3]={\n");
    for (int i=0;i<244;i++) array(palette[i],3);
    text("};\n#ifndef PEK_INSTALLER\nstatic const unsigned char icons[][1024]={\n");
    for (int i=0;i<count;i++) bitmap(icons[i],1024);
    text("};\nstatic const unsigned char mini[][256]={\n");
    for (int i=0;i<count;i++) bitmap(mini[i],256);
    text("};\n#endif\nstatic const unsigned char metrics[]=");
    for (unsigned i=0;i<sizeof(metrics);i++) {
        unsigned mask=0;
        for (int j=0;j<16;j++) mask|=font[i][j];
        int left=0,right=5;
        if (mask) {
            while (!(mask&(128>>left))) left++;
            right=0;
            while (!(mask&(1<<right))) right++;
        }
        metrics[i]=left*16+9-left-right;
    }
    array(metrics,sizeof(metrics));
    out.n-=2;
    text(";\n#endif\n");
    publish(args[1],out.p,out.n);
    return 0;
}
