/* Closed namespace preflight. No host dlopen, no filesystem loading,
 * no constructors, no executable permission changes and no implicit unloading. */
#include "link_bridge.h"
#include <pthread.h>
#include <string.h>
#include <limits.h>
#include <stddef.h>
#define MODULES 128
#define SYMBOLS 16384
#define NAME 256
struct module {char name[NAME],soname[NAME];unsigned refs;};
struct symbol {unsigned id;char name[NAME],version[NAME];uintptr_t address;};
static struct module modules[MODULES+1];
static struct symbol symbols[SYMBOLS];
static unsigned count;
static int frozen;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static _Thread_local char error[192];
static _Thread_local char returned[192];
static void set_error(const char *s){size_t n=strlen(s);if(n>=sizeof(error))n=sizeof(error)-1;memcpy(error,s,n);error[n]=0;}
char *nvg_dlerror(void){if(!error[0])return NULL;memcpy(returned,error,sizeof(error));error[0]=0;return returned;}
static int valid(const char *s){return s&&*s&&strlen(s)<NAME;}
static int basename_ok(const char *s){return valid(s)&&!strchr(s,'/');}
int nvg_link_register(unsigned id,const char *name,const char *soname){
    if(!id||id>MODULES||!basename_ok(name)||!basename_ok(soname))return 22;
    pthread_mutex_lock(&lock);
    int rc=0;
    if(frozen||modules[id].name[0])rc=16;
    for(unsigned i=1;!rc&&i<=MODULES;i++)if(modules[i].name[0]&&
        (!strcmp(name,modules[i].name)||!strcmp(name,modules[i].soname)||
        !strcmp(soname,modules[i].name)||!strcmp(soname,modules[i].soname)))rc=17;
    if(!rc){strcpy(modules[id].name,name);strcpy(modules[id].soname,soname);}
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_link_export(unsigned id,const char *name,const char *version,uintptr_t address){
    if(!id||id>MODULES||!valid(name)||!version||strlen(version)>=NAME||!address)return 22;
    pthread_mutex_lock(&lock);int rc=0;
    if(frozen||!modules[id].name[0])rc=22;
    else if(count>=SYMBOLS)rc=12;
    for(unsigned i=0;!rc&&i<count;i++)
        if(symbols[i].id==id&&!strcmp(symbols[i].name,name)&&!strcmp(symbols[i].version,version))rc=17;
    if(!rc){struct symbol *s=&symbols[count++];s->id=id;s->address=address;strcpy(s->name,name);strcpy(s->version,version);}
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_link_freeze(void){pthread_mutex_lock(&lock);frozen=1;pthread_mutex_unlock(&lock);return 0;}
/* Host-only teardown: all users must be quiescent, no guest threads active. */
void nvg_link_reset(void){
    pthread_mutex_lock(&lock);memset(modules,0,sizeof(modules));memset(symbols,0,sizeof(symbols));
    count=0;frozen=0;pthread_mutex_unlock(&lock);error[0]=0;
}
static unsigned handle_id(void *handle){
    for(unsigned i=1;i<=MODULES;i++)if(handle==&modules[i]&&modules[i].refs)return i;
    return 0;
}
void *nvg_dlopen(const char *name,int flags){
    /* Linux RTLD_LAZY=1, NOW=2, NOLOAD=4, LOCAL=0, NODELETE=0x1000.
     * GLOBAL and DEEPBIND are intentionally not implemented. */
    if(!basename_ok(name)||(flags&~0x1007)||((flags&3)!=1&&(flags&3)!=2)){
        set_error("unsupported dlopen name or flags");return NULL;
    }
    pthread_mutex_lock(&lock);void *out=NULL;
    if(frozen)for(unsigned i=1;i<=MODULES;i++)if(modules[i].name[0]&&
        (!strcmp(name,modules[i].name)||!strcmp(name,modules[i].soname))){
        if(modules[i].refs<UINT_MAX){modules[i].refs++;out=&modules[i];}break;
    }
    pthread_mutex_unlock(&lock);if(!out)set_error("module not registered in ELF namespace");return out;
}
static void *lookup(void *h,const char *name,const char *version){
    if(!valid(name)){set_error("invalid symbol");return NULL;}
    pthread_mutex_lock(&lock);
    unsigned id=handle_id(h);uintptr_t out=0;
    if(frozen&&id)for(unsigned i=0;i<count;i++){
        struct symbol *s=&symbols[i];
        if(s->id==id&&!strcmp(s->name,name)&&!strcmp(s->version,version)){out=s->address;break;}
    }
    pthread_mutex_unlock(&lock);
    if(!out)set_error("symbol/version not registered in handle");
    return (void*)out;
}
void *nvg_dlsym(void *h,const char *name){return lookup(h,name,"");}
void *nvg_dlvsym(void *h,const char *name,const char *version){
    if(!valid(version)){set_error("invalid symbol version");return NULL;}
    return lookup(h,name,version);
}
int nvg_dlclose(void *h){
    pthread_mutex_lock(&lock);unsigned id=handle_id(h);
    if(id)modules[id].refs--;
    pthread_mutex_unlock(&lock);
    if(!id){set_error("invalid or closed module handle");return -1;}return 0;
}
/* Explicit guest destructor registry: independent from Darwin atexit.
 * Single-threaded or externally serialized finalization is required.
 * No automatic callback at host process exit. */
#define DTORS 16384
struct dtor {void (*fn)(void*);void *arg,*dso;};
static struct dtor dtors[DTORS];
static unsigned used;
static pthread_mutex_t dlock=PTHREAD_MUTEX_INITIALIZER;
int nvg___cxa_atexit(void (*fn)(void*),void *arg,void *dso){
    if(!fn)return -1;
    pthread_mutex_lock(&dlock);
    if(used==DTORS){pthread_mutex_unlock(&dlock);return -1;}
    dtors[used++]=(struct dtor){fn,arg,dso};
    pthread_mutex_unlock(&dlock);return 0;
}
void nvg___cxa_finalize(void *dso){
    for(;;){
        struct dtor next={0};
        pthread_mutex_lock(&dlock);
        for(unsigned i=used;i>0;i--){
            struct dtor *d=&dtors[i-1];
            if(d->fn&&(!dso||d->dso==dso)){next=*d;d->fn=NULL;break;}
        }
        pthread_mutex_unlock(&dlock);
        if(!next.fn)return;
        next.fn(next.arg);
    }
}
