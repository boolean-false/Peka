#include <d2fs.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "d2.h"

#define CHECK(x) do { if (!(x)) return -__LINE__; } while (0)

int main(void) {
    unsigned k = d2_buttons();
    char buf[64], key[10];
    static const char raw[] = "name \"Test 2\"\nsize 0x7";
    struct stat info;
    CHECK(access("abc", F_OK) == -1 && errno == ENOENT);
    CHECK(!d2_mount("abc", raw, sizeof(raw) - 1));
    CHECK(d2_mount("abc", raw, 1) == -1 && errno == EEXIST);
    CHECK(open("abc", O_WRONLY) == -1 && errno == EACCES);
    CHECK(!access("./abc", R_OK) && access("abc", W_OK) == -1);
    int fd = open("abc", O_RDONLY);
    CHECK(fd >= 3 && !fstat(fd, &info) && info.st_size == sizeof(raw) - 1);
    CHECK(lseek(fd, -3, SEEK_END) == info.st_size - 3);
    CHECK(lseek(fd, INT_MAX, SEEK_CUR) == -1);
    CHECK(lseek(fd, INT_MIN, SEEK_END) == -1);
    CHECK(read(fd, buf, sizeof(buf)) == 3 && !memcmp(buf, "0x7", 3));
    CHECK(d2_unmount("abc") < 0 && errno == EBUSY);
    FILE *f = fopen("abc", "rb");
    CHECK(f && fscanf(f, "%9s %63[^\n]\n", key, buf) == 2);
    CHECK(!strcmp(key, "name") && !strcmp(buf, "\"Test 2\""));
    int value;
    CHECK(fscanf(f, "%9s %i", key, &value) == 2 && value == 7 && !strcmp(key, "size"));
    CHECK(fscanf(f, "%9s", key) == EOF && feof(f));
    rewind(f);
    CHECK(!feof(f) && ftell(f) == 0 && fgets(buf, 6, f) && !strcmp(buf, "name "));
    CHECK(fgetc(f) == '"');
    CHECK(fwrite(buf, SIZE_MAX, 2, f) == 0 && ferror(f) && errno == EOVERFLOW);
    CHECK(!fclose(f) && !close(fd) && !d2_unmount("abc"));
    CHECK(read(fd, buf, 1) == -1 && errno == EBADF);
    CHECK(!fopen("abc", "rb"));

    f = fopen("abc", "w+b");
    char io[BUFSIZ];
    CHECK(f);
    setbuf(f,io);
    CHECK(fprintf(f, "K%d", k) == 2 && ftell(f) == 2);
    CHECK(!fseek(f, 8, SEEK_SET) && fputc('!', f) == '!' && !fflush(f));
    FILE *other = fopen("abc", "ab");
    CHECK(other && !fseek(other, 0, SEEK_SET) && fputs("+", other) >= 0);
    CHECK(!fclose(other) && !stat("abc", &info) && info.st_size == 10);
    CHECK(!remove("abc") && access("abc", F_OK) < 0);
    rewind(f);
    CHECK(fread(buf, 3, 5, f) == 3 && feof(f));
    CHECK(buf[0] == 'K' && buf[1] == (char)('0' + k) && !buf[2] && !buf[7]);
    CHECK(buf[8] == '!' && buf[9] == '+' && !fclose(f));
    CHECK(getchar() == EOF && feof(stdin));
    static char output[BUFSIZ];
    setbuf(stderr,output);
    CHECK(fprintf(stderr, "D2/%d\n", k) == 5);
    return (int)k;
}
