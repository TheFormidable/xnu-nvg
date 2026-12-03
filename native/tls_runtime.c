#define _POSIX_C_SOURCE 200809L
#include "tls_runtime.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#define N 128u
#define LIMIT (64u*1024u*1024u)
struct module { unsigned char *initial; size_t filesz, memsz, align; };
struct thread_blocks { void *block[N+1]; };
static struct module modules[N+1];
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_key_t key;
static int frozen;
static size_t total;
static void destroy(void *p) {
    struct thread_blocks *b=p;
    if (!b) return;
    for (unsigned i=1;i<=N;i++) free(b->block[i]);
    free(b);
}
static int add(unsigned id,const void *data,size_t filesz,size_t memsz,size_t align,int late) {
    if (!id || id>N || !memsz || memsz>LIMIT || filesz>memsz || (filesz && !data) || !align || (align&(align-1)) || align>LIMIT) return EINVAL;
    int rc=pthread_mutex_lock(&lock); if(rc) return rc;
    if(frozen!=late || modules[id].memsz) rc=EBUSY;
    else if(memsz>LIMIT-total) rc=ENOMEM;
    else {
        unsigned char *p=filesz?malloc(filesz):NULL;
        if(filesz&&!p) rc=ENOMEM;
        else {
            if(filesz) memcpy(p,data,filesz);
            modules[id]=(struct module){p,filesz,memsz,align<sizeof(void*)?sizeof(void*):align};
            total+=memsz;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_tls_register(unsigned id,const void *data,size_t filesz,size_t memsz,size_t align){return add(id,data,filesz,memsz,align,0);}
int nvg_tls_register_late(unsigned id,const void *data,size_t filesz,size_t memsz,size_t align){return add(id,data,filesz,memsz,align,1);}
int nvg_tls_freeze(void) {
    int rc=pthread_mutex_lock(&lock);if(rc)return rc;
    if(!frozen){rc=pthread_key_create(&key,destroy);if(!rc)frozen=1;}
    pthread_mutex_unlock(&lock);return rc;
}
void *nvg_tls_get_addr(const struct nvg_tls_index *index) {
    if(!index || !index->module || index->module>N)return NULL;
    if(pthread_mutex_lock(&lock))return NULL;
    unsigned id=(unsigned)index->module;
    if(!frozen || index->offset>=modules[id].memsz){pthread_mutex_unlock(&lock);return NULL;}
    struct module m=modules[id];
    pthread_mutex_unlock(&lock);
    struct thread_blocks *b=pthread_getspecific(key);
    if(!b){b=calloc(1,sizeof(*b));if(!b)return NULL;if(pthread_setspecific(key,b)){free(b);return NULL;}}
    if(!b->block[id]){
        void *p=NULL;
        if(posix_memalign(&p,m.align,m.memsz))return NULL;
        memset(p,0,m.memsz);if(m.filesz)memcpy(p,m.initial,m.filesz);
        b->block[id]=p;
    }
    return (unsigned char*)b->block[id]+index->offset;
}
