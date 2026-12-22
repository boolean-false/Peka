#include <d2fs.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include "d2.h"

#define CHECK(x) do { if (!(x)) return -__LINE__; } while (0)

int main(void) {
    unsigned id = d2_buttons();
    static unsigned char data[65542];
    struct stat info;
    CHECK(d2_mount_resource("missing", 8) == -1 && errno == ENOENT);
    CHECK(!d2_mount_resource("data", id));
    CHECK(d2_mount_resource("./data", id) == -1 && errno == EEXIST);
    CHECK(!stat("data", &info) && info.st_size == 65541 && info.st_mode == 0444);
    CHECK(!fopen("data", "wb") && errno == EACCES);
    CHECK(access("data", W_OK) == -1 && errno == EACCES);
    CHECK(remove("data") == -1 && errno == EACCES);
    int fd = open("data", O_RDONLY);
    FILE *f = fopen("./data", "rb");
    CHECK(fd >= 3 && f);
    CHECK(d2_unmount("data") == -1 && errno == EBUSY);
    CHECK(fread(data, 1, sizeof(data), f) == 65541 && feof(f) && !ferror(f));
    CHECK(data[0] == 0 && data[1] == 'A' && data[2] == 255 && data[65535] == 'z');
    CHECK(data[65536] == 0 && data[65539] == 'z' && data[65540] == 'B' && data[65541] == 0);
    CHECK(ftell(f) == 65541 && lseek(fd, 0, SEEK_CUR) == 0);
    CHECK(!fseek(f, -1, SEEK_END) && !feof(f) && fgetc(f) == 'B');
    rewind(f);
    int n = 0;
    CHECK(fscanf(f, "%d", &n) == EOF && ferror(f) && errno == ENOSYS);
    CHECK(!fclose(f));
    CHECK(lseek(fd, 65534, SEEK_SET) == 65534 && read(fd, data, 3) == 3);
    CHECK(data[0] == 255 && data[1] == 'z' && data[2] == 0);
    CHECK(!close(fd) && !d2_unmount("data"));
    CHECK(access("data", F_OK) == -1 && errno == ENOENT);
    return id;
}
