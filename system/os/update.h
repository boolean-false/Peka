#ifndef PEK_UPDATE_H
#define PEK_UPDATE_H

#include <d2_os.h>
#include "bundle.h"

enum { UP_CHECK=1, UP_ASK, UP_AVAILABLE, UP_DOWNLOAD, UP_VERIFY, UP_INSTALL,
       UP_DONE, UP_CURRENT, UP_FAILED, UP_ITEM, UP_LIST, UP_FILE, UP_SOURCE, UP_TRUST, UP_SAVED };
enum { UP_CANCEL=1, UP_ACCEPT, UP_ACK };
enum { UNCONFIRMED, CONFIRMED, OFFICIAL, COMMUNITY, PERSONAL };
enum { UP_STOP=-401, UP_SIGNATURE=-402, UP_DATA=-403, UP_MACHINE=-404,
       UP_IMAGE=-405, UP_DISK=-406, UP_CRYPTO=-407, UP_REBOOT=-408,
       UP_PUBLISHER=-409, UP_MINIMUM=-410, UP_OLDER=-411, UP_PACKAGE=-412,
       UP_CONFLICT=-413, UP_OFFLINE=-414, UP_ID=-415, UP_SOURCES=-416 };
typedef struct {
    int stage;
    unsigned done,size;
    char version[24],reason[160];
    int app,local,trust,installed;
    char title[48],folder[48],current[12],url[APP_URL],id[APP_ID],key[65];
    char author[64],minimum[12],notes[160],file[256],entry[48];
    char source[256],description[160],icon[16],fingerprint[40];
} UpdateInfo;

int update_status(int stage,unsigned done);
int update_cancelled(void);
int update_online(UpdateInfo *info,int check_only);
int update_field(char *dest,unsigned cap,const char *s);
int update_key(UpdateInfo *info,const unsigned char *key);
int fetch_catalog(UpdateInfo *info,char *buffer,unsigned limit);
int app_index(UpdateInfo *info);
int read_index(UpdateInfo *info,char *buffer,unsigned limit);
int index_data(UpdateInfo *info,char *buffer,int length);
int app_download(d2_drive *disk,int accepted);
int app_apply(int fd,d2_drive *disk,UpdateInfo *info);
int app_command(UpdateInfo *info,char *args);
int app_installed(UpdateInfo *info);
int app_online(UpdateInfo *info,int accept);
int catalog_command(UpdateInfo *info,char *args);
const char *update_error(int rc);
#endif
