#ifndef PEK_BUNDLE_H
#define PEK_BUNDLE_H

enum { APP_METADATA=1024, APP_ID=40, APP_URL=160 };
typedef struct {
    char entry[48],title[48],icon[48],id[APP_ID],version[12],author[64],minimum[12],url[APP_URL];
} Bundle;

int bundle_program(const char *entry,const char *head,int n);
int bundle_parse(Bundle *app,char *text);
int bundle_read(Bundle *app,const char *folder);
int bundle_url(const char *url);
int bundle_id(const char *id);
int bundle_version(const char *version);

/* Доверие хранится на этом ПК, отдельно от переносимых файлов программы */
typedef struct {
    char key[65],url[APP_URL],version[12];
} Publisher;

typedef struct {
    char name[48],id[APP_ID],entry[48];
    unsigned revision,replace;
    Publisher publisher;
} AppInstall;

#endif
