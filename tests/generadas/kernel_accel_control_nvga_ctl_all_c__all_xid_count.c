// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de all_xid_count (kernel/accel/control/nvga_ctl_all.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/control/nvga_ctl_all.c"

#include <dlfcn.h>
static const char *script; static int fail, pfail; static char start[64];
int pipe(int fd[2]){ if(pfail){errno=EMFILE;return -1;} int (*r)(int*)=dlsym(RTLD_NEXT,"pipe"); return r(fd); }
int posix_spawn(pid_t *p,const char *path,const posix_spawn_file_actions_t *fa,const posix_spawnattr_t *at,char *const av[],char *const ev[]){
 assert(!strcmp(path,"/usr/bin/log")); strcpy(start,av[5]);
 assert(!strcmp(av[0],"log")&&!strcmp(av[1],"show")&&!strcmp(av[2],"--style")&&!strcmp(av[3],"compact")&&!strcmp(av[4],"--start")&&!strcmp(av[6],"--predicate"));
 assert(!strcmp(av[7],"eventMessage CONTAINS \"NVRM: Xid\" AND process != \"log\"")); assert(!av[8]);
 if(fail) return ENOENT;
 int (*r)(pid_t*,const char*,const posix_spawn_file_actions_t*,const posix_spawnattr_t*,char*const*,char*const*)=dlsym(RTLD_NEXT,"posix_spawn");
 char *a[]={"sh","-c",(char*)script,NULL};
 return r(p,"/bin/sh",fa,at,a,ev); }
static int nfd(void){ int f=open("/dev/null",O_RDONLY); close(f); return f; }
int main(void){
 setenv("TZ","UTC",1); tzset(); int base=nfd();
 script="exit 0"; assert(all_xid_count(0)==0); assert(!strcmp(start,"1970-01-01 00:00:00"));
 script="echo 'a NVRM: Xid 1'; echo nada; echo 'NVRM: Xid 2'; echo 'Filtering the log data NVRM: Xid'; echo 'eventMessage CONTAINS NVRM: Xid'; echo NVRM: Xid >&2";
 assert(all_xid_count(0)==2);
 script="echo 'NVRM: Xid 1'; exit 3"; assert(all_xid_count(0)==-1);
 script="kill -9 $$"; assert(all_xid_count(0)==-1);
 fail=1; assert(all_xid_count(0)==-1); fail=0;
 assert(nfd()==base);
 pfail=1; assert(all_xid_count(0)==-1);
 return 0;}
