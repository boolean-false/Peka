/* Цифры в map задают индексы цветов значка */
#include <desk_image.h>
#include <fcntl.h>
#include <unistd.h>

static const char *map[]={
    "0000000000000000",
    "0000000003000000",
    "0000200033300000",
    "0000000333330000",
    "0000222411142222",
    "2222222411142222",
    "0000004444444000",
    "0000000333330000",
    "0000000114110000",
    "0000000114110000",
    "0000003333333000",
    "5555551111111555",
    "5555444444444445",
    "4455555555555555",
    "5544444555115555",
    "5555555555555544"
};
static desk_image image;
static unsigned char bmp[1078+32*32];

int main(void) {
    int colors[]={desk_rgb(51,102,128),desk_rgb(255,255,255),desk_rgb(255,204,64),
                  desk_rgb(204,51,0),desk_rgb(0,51,64),desk_rgb(0,153,128)};
    image.w=image.h=32;
    for (int y=0;y<32;y++)
        for (int x=0;x<32;x++)
            image.data[y*32+x]=colors[map[y/2][x/2]-'0'];

    int size=desk_bmp_pack(&image,bmp);
    if (size<0) return 1;
    int fd=open("mayak.bmp",O_WRONLY|O_CREAT|O_EXCL,0666);
    if (fd<0) { puts("Не удалось создать mayak.bmp. Проверьте имя и папку."); return 1; }
    int n=write(fd,bmp,size);
    if (close(fd) || n!=size) { unlink("mayak.bmp"); return 1; }
    puts("Готово   mayak.bmp");
    return 0;
}
