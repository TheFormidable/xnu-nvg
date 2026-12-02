#ifndef NVG_LINK_BRIDGE_H
#define NVG_LINK_BRIDGE_H
#include <stdint.h>
int nvg_link_register(unsigned,const char*,const char*);
int nvg_link_export(unsigned,const char*,const char*,uintptr_t);
int nvg_link_freeze(void);
void nvg_link_reset(void);
void *nvg_dlopen(const char*,int);
void *nvg_dlsym(void*,const char*);
void *nvg_dlvsym(void*,const char*,const char*);
int nvg_dlclose(void*);
char *nvg_dlerror(void);
int nvg___cxa_atexit(void (*)(void*),void*,void*);
void nvg___cxa_finalize(void*);
#endif
