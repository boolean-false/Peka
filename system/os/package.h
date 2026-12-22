#ifndef PEKOS_PACKAGE_H
#define PEKOS_PACKAGE_H

#include <d2_batch.h>

int install_system(const d2_drive *source,const d2_drive *target,int mode);
int install_image(int fd,const d2_drive *target,const char *version);
int version_number(const char *s);
const char *installed_version(char *version);
int running_version_matches(const char *version);
int install_files(const d2_drive *source,const d2_drive *target,const char *folder,unsigned *bytes);
int begin_copy(const char *source,const char *target,int directory,int replace,unsigned src_gen,unsigned dst_gen);

#endif
